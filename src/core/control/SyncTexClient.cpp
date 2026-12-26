#include "SyncTexClient.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <locale>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <gio/gio.h>
#include <glib.h>

#include "control/Control.h"
#include "model/Document.h"
#include "util/Util.h"
#include "util/utf8_view.h"

namespace zournal {

namespace {

constexpr const char* kWsHost = "127.0.0.1";
constexpr guint16 kWsPort = 41937;

std::string toLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool endsWithIcase(const std::string& str, const std::string& suffix) {
    if (str.size() < suffix.size()) {
        return false;
    }
    return toLowerAscii(str.substr(str.size() - suffix.size())) == toLowerAscii(suffix);
}

std::string trimCrLf(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) {
        s.pop_back();
    }
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) {
        ++start;
    }
    return s.substr(start);
}

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c: s) {
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

struct SyncTexResult {
    std::string file;
    int line = 0;
    int column = 0;
    bool ok = false;
};

SyncTexResult parseSyncTexOutput(const std::string& output) {
    SyncTexResult res;
    std::istringstream iss(output);
    std::string lineStr;
    bool inBlock = false;
    bool gotInput = false;
    bool gotLine = false;
    bool gotCol = false;

    while (std::getline(iss, lineStr)) {
        const std::string t = trimCrLf(lineStr);
        if (t == "SyncTeX result begin") {
            inBlock = true;
            continue;
        }
        if (t == "SyncTeX result end") {
            if (gotInput && gotLine) {
                res.ok = true;
                return res;
            }
            inBlock = false;
            continue;
        }
        if (!inBlock) {
            continue;
        }
        if (!gotInput && t.rfind("Input:", 0) == 0) {
            res.file = trimCrLf(t.substr(6));
            gotInput = !res.file.empty();
        } else if (!gotLine && t.rfind("Line:", 0) == 0) {
            const int parsed = std::atoi(t.substr(5).c_str());
            if (parsed > 0) {
                res.line = parsed;
                gotLine = true;
            }
        } else if (!gotCol && t.rfind("Column:", 0) == 0) {
            const int parsed = std::atoi(t.substr(7).c_str());
            res.column = parsed > 0 ? parsed : 0;
            gotCol = true;
        }
    }
    return res;
}

bool sendAll(GOutputStream* out, const uint8_t* data, size_t len) {
    gsize written = 0;
    GError* err = nullptr;
    const gboolean ok = g_output_stream_write_all(out, data, len, &written, nullptr, &err);
    if (err) {
        g_error_free(err);
    }
    return ok && written == len;
}

bool sendSyncTexViaWebSocket(const std::string& file, int line, int column) {
    GSocketClient* client = g_socket_client_new();
    g_socket_client_set_timeout(client, 2);

    GError* err = nullptr;
    GSocketConnection* conn = g_socket_client_connect_to_host(client, kWsHost, kWsPort, nullptr, &err);
    g_object_unref(client);
    if (!conn) {
        if (err) {
            g_error_free(err);
        }
        return false;
    }

    auto closeConn = [&]() {
        g_io_stream_close(G_IO_STREAM(conn), nullptr, nullptr);
        g_object_unref(conn);
    };

    GInputStream* in = g_io_stream_get_input_stream(G_IO_STREAM(conn));
    GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(conn));

    // Standard RFC 6455 client handshake (valid random 16-byte nonce base64-encoded)
    std::array<uint8_t, 16> nonce{};
    for (size_t i = 0; i < nonce.size(); ++i) {
        nonce[i] = static_cast<uint8_t>(g_random_int_range(0, 256));
    }
    gchar* wsKeyB64 = g_base64_encode(nonce.data(), nonce.size());
    std::string req = "GET / HTTP/1.1\r\n"
                      "Host: 127.0.0.1:41937\r\n"
                      "Upgrade: websocket\r\n"
                      "Connection: Upgrade\r\n"
                      "Sec-WebSocket-Key: " +
                      std::string(wsKeyB64) +
                      "\r\n"
                      "Sec-WebSocket-Version: 13\r\n\r\n";
    g_free(wsKeyB64);

    if (!sendAll(out, reinterpret_cast<const uint8_t*>(req.data()), req.size())) {
        closeConn();
        return false;
    }

    // Read HTTP 101 response headers
    std::string hdr;
    char ch = 0;
    while (hdr.size() < 4096) {
        gssize n = g_input_stream_read(in, &ch, 1, nullptr, &err);
        if (err) {
            g_error_free(err);
            closeConn();
            return false;
        }
        if (n <= 0) {
            closeConn();
            return false;
        }
        hdr.push_back(ch);
        if (hdr.size() >= 4 && hdr.compare(hdr.size() - 4, 4, "\r\n\r\n") == 0) {
            break;
        }
    }
    if (hdr.find("101") == std::string::npos) {
        closeConn();
        return false;
    }

    // Build masked WebSocket text frame
    std::ostringstream js;
    js.imbue(std::locale::classic());
    js << "{\"type\":\"synctex_goto\",\"file\":\"" << jsonEscape(file) << "\",\"line\":" << line
       << ",\"column\":" << column << "}";
    const std::string payload = js.str();

    std::vector<uint8_t> frame;
    frame.reserve(payload.size() + 14);
    frame.push_back(0x81);  // FIN + text opcode
    const size_t len = payload.size();
    if (len < 126) {
        frame.push_back(static_cast<uint8_t>(0x80 | len));
    } else if (len <= 0xFFFF) {
        frame.push_back(static_cast<uint8_t>(0x80 | 126));
        frame.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
        frame.push_back(static_cast<uint8_t>(len & 0xFF));
    } else {
        frame.push_back(static_cast<uint8_t>(0x80 | 127));
        for (int s = 56; s >= 0; s -= 8) {
            frame.push_back(static_cast<uint8_t>((static_cast<uint64_t>(len) >> s) & 0xFF));
        }
    }
    std::array<uint8_t, 4> mask{};
    for (size_t i = 0; i < 4; ++i) {
        mask[i] = static_cast<uint8_t>(g_random_int_range(0, 256));
        frame.push_back(mask[i]);
    }
    for (size_t i = 0; i < len; ++i) {
        frame.push_back(static_cast<uint8_t>(static_cast<uint8_t>(payload[i]) ^ mask[i & 3]));
    }

    if (!sendAll(out, frame.data(), frame.size())) {
        closeConn();
        return false;
    }

    // Read server response frame briefly to confirm synctex_ok
    uint8_t respHdr[2]{};
    gsize got = 0;
    bool ok = false;
    if (g_input_stream_read_all(in, respHdr, 2, &got, nullptr, nullptr) && got == 2) {
        const size_t rLen = respHdr[1] & 0x7F;
        size_t actualLen = rLen;
        if (rLen == 126) {
            uint8_t ext[2]{};
            if (g_input_stream_read_all(in, ext, 2, &got, nullptr, nullptr) && got == 2) {
                actualLen = (static_cast<size_t>(ext[0]) << 8) | ext[1];
            } else {
                actualLen = 0;
            }
        }
        if (actualLen > 0 && actualLen < 8192) {
            std::string body(actualLen, '\0');
            if (g_input_stream_read_all(in, body.data(), actualLen, &got, nullptr, nullptr) && got == actualLen) {
                ok = body.find("\"synctex_ok\"") != std::string::npos;
            }
        }
    }

    // Send polite close frame
    const uint8_t closeFrame[6] = {0x88, 0x80, 0x11, 0x22, 0x33, 0x44};
    sendAll(out, closeFrame, sizeof(closeFrame));
    closeConn();
    return ok;
}

bool fallbackLaunchCodeCli(const std::string& file, int line) {
    const std::string arg = file + ":" + std::to_string(line);
#ifdef _WIN32
    const char* candidates[] = {"code.cmd", "code"};
#else
    const char* candidates[] = {"code"};
#endif
    for (const char* cmd: candidates) {
        gchar* argv[] = {const_cast<gchar*>(cmd), const_cast<gchar*>("-r"), const_cast<gchar*>("-g"),
                         const_cast<gchar*>(arg.c_str()), nullptr};
        GError* err = nullptr;
        const gboolean ok = g_spawn_async(nullptr, argv, nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr, nullptr, &err);
        if (ok) {
            return true;
        }
        if (err) {
            g_error_free(err);
        }
    }
    return false;
}

void notifyStatus(Control* control, const std::string& msg, unsigned int durationMs = 3000) {
    Util::execInUiThread([control, msg, durationMs]() {
        if (control) {
            control->showTransientStatusMessage(msg, durationMs);
        }
    });
}

}  // namespace

fs::path SyncTexClient::resolveSourcePdfPath(const fs::path& pdfPath) {
    if (pdfPath.empty()) {
        return {};
    }
    std::error_code ec;
    fs::path absPath = fs::absolute(pdfPath, ec);
    if (ec) {
        absPath = pdfPath;
    }

    const std::string stem(char_cast(absPath.stem().u8string()));
    constexpr const char* kSuffix = "_annotated";
    if (endsWithIcase(stem, kSuffix) && stem.size() > std::strlen(kSuffix)) {
        const std::string baseStem = stem.substr(0, stem.size() - std::strlen(kSuffix));
        const fs::path siblingPdf = absPath.parent_path() / fs::path(xoj::util::utf8(baseStem + ".pdf"));
        if (fs::exists(siblingPdf, ec) && !ec) {
            return siblingPdf;
        }
    }
    return absPath;
}

void SyncTexClient::reverseSearchAsync(Control* control, size_t pdfPageNo1Based, double xPt, double yPt) {
    if (!control || pdfPageNo1Based == 0) {
        return;
    }

    Document* doc = control->getDocument();
    if (!doc) {
        return;
    }
    doc->lock_shared();
    const fs::path pdfPath = doc->getPdfFilepath();
    doc->unlock_shared();

    if (pdfPath.empty()) {
        return;
    }

    const fs::path sourcePdf = resolveSourcePdfPath(pdfPath);
    const std::string stem(char_cast(sourcePdf.stem().u8string()));
    const fs::path syncGz = sourcePdf.parent_path() / fs::path(xoj::util::utf8(stem + ".synctex.gz"));
    const fs::path syncRaw = sourcePdf.parent_path() / fs::path(xoj::util::utf8(stem + ".synctex"));

    std::error_code ec1, ec2;
    const bool hasSyncFile = (fs::exists(syncGz, ec1) && !ec1) || (fs::exists(syncRaw, ec2) && !ec2);
    if (!hasSyncFile) {
        const std::string fname(char_cast(sourcePdf.filename().u8string()));
        control->showTransientStatusMessage("SyncTeX: No .synctex.gz found next to " + fname, 3200);
        return;
    }

    const std::string sourcePdfUtf8(char_cast(sourcePdf.u8string()));
    std::ostringstream coord;
    coord.imbue(std::locale::classic());
    coord.setf(std::ios::fixed);
    coord.precision(2);
    coord << pdfPageNo1Based << ":" << xPt << ":" << yPt << ":" << sourcePdfUtf8;
    const std::string spec = coord.str();

    std::thread([control, spec]() {
        gchar* argv[] = {const_cast<gchar*>("synctex"), const_cast<gchar*>("edit"), const_cast<gchar*>("-o"),
                         const_cast<gchar*>(spec.c_str()), nullptr};
        gchar* stdoutBuf = nullptr;
        gchar* stderrBuf = nullptr;
        gint exitStatus = 0;
        GError* err = nullptr;

        const gboolean spawned = g_spawn_sync(nullptr, argv, nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr,
                                              &stdoutBuf, &stderrBuf, &exitStatus, &err);
        if (!spawned) {
            const bool noEnt = err && g_error_matches(err, G_SPAWN_ERROR, G_SPAWN_ERROR_NOENT);
            if (err) {
                g_error_free(err);
            }
            if (stdoutBuf) {
                g_free(stdoutBuf);
            }
            if (stderrBuf) {
                g_free(stderrBuf);
            }
            notifyStatus(control,
                         noEnt ? "SyncTeX: 'synctex' not found on PATH" : "SyncTeX: Failed to run 'synctex'",
                         3500);
            return;
        }

        const std::string output = stdoutBuf ? std::string(stdoutBuf) : std::string();
        if (stdoutBuf) {
            g_free(stdoutBuf);
        }
        if (stderrBuf) {
            g_free(stderrBuf);
        }

        const SyncTexResult res = parseSyncTexOutput(output);
        if (!res.ok) {
            notifyStatus(control, "SyncTeX: No matching source location at click point", 2800);
            return;
        }

        bool delivered = sendSyncTexViaWebSocket(res.file, res.line, res.column);
        if (!delivered) {
            delivered = fallbackLaunchCodeCli(res.file, res.line);
        }

        const std::string baseName(char_cast(fs::path(xoj::util::utf8(res.file)).filename().u8string()));
        if (delivered) {
            notifyStatus(control, "SyncTeX: Jumped to " + baseName + ":" + std::to_string(res.line), 2500);
        } else {
            notifyStatus(control, "SyncTeX: Could not focus IDE for " + baseName + ":" + std::to_string(res.line),
                         3500);
        }
    }).detach();
}

}  // namespace zournal
