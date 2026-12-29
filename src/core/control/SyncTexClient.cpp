#include "SyncTexClient.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <locale>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <gio/gio.h>
#include <glib.h>

#include "control/Control.h"
#include "control/EditorLauncher.h"
#include "control/TabManager.h"
#include "gui/MainWindow.h"
#include "gui/XournalView.h"
#include "gui/inputdevices/InputContext.h"
#include "gui/widgets/XournalWidget.h"
#include "model/Document.h"
#include "util/Util.h"
#include "util/utf8_view.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace zournal {

namespace {

constexpr const char* kWsHost = "127.0.0.1";
constexpr guint16 kWsPort = 41937;
constexpr gint64 kConnectTimeoutUs = 300 * 1000;
constexpr guint kReplyTimeoutSec = 10;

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

/// The place on a page of the PDF, in points from its top left corner
struct PdfPlace {
    size_t page = 0;  ///< Counts from 1
    double x = 0;
    double y = 0;
};

/// Reads the first result of `synctex view`
std::optional<PdfPlace> parseSyncTexView(const std::string& output) {
    std::istringstream lines(output);
    std::optional<double> page, x, y;
    bool inBlock = false;
    for (std::string line; std::getline(lines, line);) {
        const std::string t = trimCrLf(line);
        if (t == "SyncTeX result begin") {
            inBlock = true;
        } else if (t == "SyncTeX result end") {
            break;
        } else if (inBlock) {
            auto read = [&t](const char* key, std::optional<double>& value) {
                if (!value && t.rfind(key, 0) == 0) {
                    value = g_ascii_strtod(t.c_str() + std::strlen(key), nullptr);
                }
            };
            read("Page:", page);
            read("x:", x);
            read("y:", y);
        }
    }
    if (!page || *page < 1 || !x || !y) {
        return std::nullopt;
    }
    return PdfPlace{static_cast<size_t>(*page), *x, *y};
}

struct SyncTexRun {
    bool started = false;
    bool notFound = false;  ///< There is no program `synctex`
    std::string output;
};

SyncTexRun runSyncTex(std::vector<std::string> args, const fs::path& workingDirectory = {}) {
    args.insert(args.begin(), "synctex");
    std::vector<gchar*> argv;
    for (auto& arg: args) {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);

    // The TeX distribution looks for its configuration in the user's folders as well
    auto env = userEnvironment();
    std::vector<gchar*> envp;
    if (env) {
        for (auto& entry: *env) {
            envp.push_back(entry.data());
        }
        envp.push_back(nullptr);
    }

    const std::string directory(char_cast(workingDirectory.u8string()));
    gchar* out = nullptr;
    gchar* errors = nullptr;
    GError* err = nullptr;
    SyncTexRun run;
    run.started = g_spawn_sync(directory.empty() ? nullptr : directory.c_str(), argv.data(), env ? envp.data() : nullptr,
                               G_SPAWN_SEARCH_PATH, nullptr, nullptr, &out, &errors, nullptr, &err);
    run.notFound = err && g_error_matches(err, G_SPAWN_ERROR, G_SPAWN_ERROR_NOENT);
    run.output = out ? out : "";
    g_clear_error(&err);
    g_free(out);
    g_free(errors);
    return run;
}

/// True if the TeX distribution left the data for jumps next to the PDF
bool hasSyncTexData(const fs::path& sourcePdf) {
    std::error_code ec;
    return fs::exists(fs::path(sourcePdf).replace_extension(".synctex.gz"), ec) ||
           fs::exists(fs::path(sourcePdf).replace_extension(".synctex"), ec);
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

/**
 * Connects to the editor extension. On this computer a listening port accepts at once, even if the editor is busy. For a
 * closed one Windows keeps retrying for two seconds, so give up long before that.
 */
GSocketConnection* connectToEditor() {
    GSocket* socket = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_TCP, nullptr);
    if (!socket) {
        return nullptr;
    }
    GSocketAddress* address = g_inet_socket_address_new_from_string(kWsHost, kWsPort);
    g_socket_set_blocking(socket, false);
    GError* err = nullptr;
    bool connected = g_socket_connect(socket, address, nullptr, &err);
    if (!connected && g_error_matches(err, G_IO_ERROR, G_IO_ERROR_PENDING)) {
        connected = g_socket_condition_timed_wait(socket, G_IO_OUT, kConnectTimeoutUs, nullptr, nullptr) &&
                    g_socket_check_connect_result(socket, nullptr);
    }
    g_clear_error(&err);
    g_object_unref(address);

    GSocketConnection* conn = nullptr;
    if (connected) {
        g_socket_set_blocking(socket, true);
        g_socket_set_timeout(socket, kReplyTimeoutSec);
        conn = g_socket_connection_factory_create_connection(socket);
    }
    g_object_unref(socket);
    return conn;
}

/// Reads one unfragmented text frame from the editor. Empty if there is none.
std::string readTextFrame(GInputStream* in) {
    auto read = [in](void* buffer, size_t size) {
        gsize got = 0;
        return g_input_stream_read_all(in, buffer, size, &got, nullptr, nullptr) && got == size;
    };
    std::array<uint8_t, 2> header{};
    if (!read(header.data(), header.size()) || (header[0] & 0x0F) != 1) {
        return {};
    }
    size_t length = header[1] & 0x7F;
    if (length >= 126) {
        std::array<uint8_t, 8> extended{};
        const size_t bytes = length == 126 ? 2 : 8;
        if (!read(extended.data(), bytes)) {
            return {};
        }
        length = 0;
        for (size_t i = 0; i < bytes; ++i) {
            length = (length << 8) | extended[i];
        }
    }
    if (length > 65536) {
        return {};
    }
    std::string text(length, '\0');
    return read(text.data(), length) ? text : std::string();
}

enum class EditorReply {
    NOT_RUNNING,  ///< No editor with our extension is running
    REFUSED,      ///< It cannot open the file
    NO_ANSWER,    ///< It got the request but is busy. Starting another one would not help.
    DONE
};

EditorReply sendSyncTexViaWebSocket(const std::string& file, int line, int column) {
    GSocketConnection* conn = connectToEditor();
    if (!conn) {
        return EditorReply::NOT_RUNNING;
    }
    GError* err = nullptr;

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
        return EditorReply::NOT_RUNNING;
    }

    // Read HTTP 101 response headers
    std::string hdr;
    char ch = 0;
    while (hdr.size() < 4096) {
        gssize n = g_input_stream_read(in, &ch, 1, nullptr, &err);
        if (n <= 0) {
            const bool busy = g_error_matches(err, G_IO_ERROR, G_IO_ERROR_TIMED_OUT);
            g_clear_error(&err);
            closeConn();
            return busy ? EditorReply::NO_ANSWER : EditorReply::NOT_RUNNING;
        }
        hdr.push_back(ch);
        if (hdr.size() >= 4 && hdr.compare(hdr.size() - 4, 4, "\r\n\r\n") == 0) {
            break;
        }
    }
    if (hdr.find("101") == std::string::npos) {
        closeConn();
        return EditorReply::NOT_RUNNING;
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
        return EditorReply::NOT_RUNNING;
    }

    const std::string answer = readTextFrame(in);
    const EditorReply reply = answer.empty()                                       ? EditorReply::NO_ANSWER :
                              answer.find("\"synctex_ok\"") != std::string::npos ? EditorReply::DONE :
                                                                                   EditorReply::REFUSED;

    // Send polite close frame
    const uint8_t closeFrame[6] = {0x88, 0x80, 0x11, 0x22, 0x33, 0x44};
    sendAll(out, closeFrame, sizeof(closeFrame));
    closeConn();
    return reply;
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
    if (!hasSyncTexData(sourcePdf)) {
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
        const SyncTexRun run = runSyncTex({"edit", "-o", spec});
        if (!run.started) {
            notifyStatus(control,
                         run.notFound ? "SyncTeX: 'synctex' not found on PATH" : "SyncTeX: Failed to run 'synctex'",
                         3500);
            return;
        }

        const SyncTexResult res = parseSyncTexOutput(run.output);
        if (!res.ok) {
            notifyStatus(control, "SyncTeX: No matching source location at click point", 2800);
            return;
        }

        const fs::path sourceFile = fs::path(xoj::util::utf8(res.file));
        const std::string position =
                std::string(char_cast(sourceFile.filename().u8string())) + ":" + std::to_string(res.line);
        const EditorReply reply = sendSyncTexViaWebSocket(res.file, res.line, res.column);
        if (reply == EditorReply::DONE) {
            notifyStatus(control, "SyncTeX: Jumped to " + position, 2500);
        } else if (reply == EditorReply::NO_ANSWER) {
            notifyStatus(control, "SyncTeX: The editor is busy and may take a moment to show " + position, 3500);
        } else if (openInEditor(sourceFile, res.line, res.column)) {
            notifyStatus(control, "SyncTeX: Opening " + position + " in your editor", 3500);
        } else {
            notifyStatus(control, "SyncTeX: Could not start VS Code or Antigravity for " + position, 3500);
        }
    }).detach();
}

std::optional<SyncTexClient::SourcePosition> SyncTexClient::parseForwardRequest(const std::string& message) {
    std::istringstream fields(message.substr(0, message.find_first_of("\r\n")));
    std::string kind, line, column;
    SourcePosition pos;
    if (!std::getline(fields, kind, '\t') || kind != "synctex-forward" || !std::getline(fields, line, '\t') ||
        !std::getline(fields, column, '\t') || !std::getline(fields, pos.file)) {
        return std::nullopt;
    }
    pos.line = std::atoi(line.c_str());
    pos.column = std::max(0, std::atoi(column.c_str()));
    if (pos.line < 1 || !g_utf8_validate(pos.file.c_str(), static_cast<gssize>(pos.file.size()), nullptr) ||
        !fs::path(xoj::util::utf8(pos.file)).is_absolute()) {
        return std::nullopt;
    }
    return pos;
}

void SyncTexClient::forwardSearchAsync(Control* control, SourcePosition position, std::function<void(bool)> done) {
    if (!done) {
        done = [](bool) {};
    }
    std::vector<TabManager::PdfTab> tabs = control->getTabManager()->getPdfTabs();
    for (auto& tab: tabs) {
        tab.pdf = resolveSourcePdfPath(tab.pdf);
    }
    tabs.erase(std::remove_if(tabs.begin(), tabs.end(), [](const auto& tab) { return !hasSyncTexData(tab.pdf); }),
               tabs.end());
    if (tabs.empty()) {
        done(false);
        return;
    }

    // The searches run at the same time and may end in a different order. Only the newest one counts.
    static std::atomic<unsigned int> newestSearch = 0;
    const unsigned int search = ++newestSearch;

    std::thread([control, search, position = std::move(position), tabs = std::move(tabs), done = std::move(done)]() {
        const std::string source =
                std::to_string(position.line) + ":" + std::to_string(position.column) + ":" + position.file;
        for (const auto& tab: tabs) {
            const auto place = parseSyncTexView(
                    runSyncTex({"view", "-i", source, "-o", std::string(char_cast(tab.pdf.u8string()))},
                               tab.pdf.parent_path())
                            .output);
            if (!place) {
                continue;  // The PDF was not made from this file
            }
            const std::string name(char_cast(fs::path(xoj::util::utf8(position.file)).filename().u8string()));
            const std::string line = name + ":" + std::to_string(position.line);
            done(true);
            Util::execInUiThread([control, search, place = *place, id = tab.id, line]() {
                auto* win = control->getWindow();
                if (search != newestSearch || !win || !win->getXournal()) {
                    return;
                }
                XournalView* view = win->getXournal();
                if (const auto* input = GTK_XOURNAL(view->getWidget())->input; input && input->isBusy()) {
                    return;  // Do not pull the page away from under the pen
                }
                if (!control->getTabManager()->switchToTabWithId(id)) {
                    return;
                }
                Document* doc = control->getDocument();
                doc->lock_shared();
                const size_t page = doc->findPdfPage(place.page - 1);
                doc->unlock_shared();
                if (page == npos) {
                    control->showTransientStatusMessage("SyncTeX: The page with " + line + " is not in this document", 3500);
                    return;
                }
                control->cancelRememberedView();
                view->scrollToPlace(page, place.x, place.y);
                control->showTransientStatusMessage("SyncTeX: " + line, 2500);
            });
            return;
        }
        done(false);
    }).detach();
}

#ifdef _WIN32
void SyncTexClient::listenForEditor(Control* control, std::wstring pipeName) {
    std::thread([control, pipeName = std::move(pipeName)]() {
        constexpr size_t kMaxMessage = 65536;
        constexpr ULONGLONG kMessageTimeoutMs = 1000;
        constexpr ULONGLONG kSearchTimeoutMs = 2500;
        constexpr ULONGLONG kAnswerTimeoutMs = 500;

        HANDLE pipe = INVALID_HANDLE_VALUE;
        // It fails while another Zournal++ listens. Take over once that one is closed.
        while ((pipe = CreateNamedPipeW(pipeName.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1,
                                        4096, 4096, 0, nullptr)) == INVALID_HANDLE_VALUE) {
            Sleep(5000);
        }
        while (true) {
            if (!ConnectNamedPipe(pipe, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED &&
                GetLastError() != ERROR_NO_DATA) {
                Sleep(1000);
                continue;
            }
            std::string message;
            const ULONGLONG deadline = GetTickCount64() + kMessageTimeoutMs;
            while (message.size() < kMaxMessage && message.find('\n') == std::string::npos) {
                DWORD available = 0;
                if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) {
                    break;  // The editor closed its side
                }
                if (available == 0) {
                    if (GetTickCount64() > deadline) {
                        break;
                    }
                    Sleep(5);
                    continue;
                }
                std::array<char, 4096> buffer{};
                DWORD got = 0;
                if (!ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &got, nullptr)) {
                    break;
                }
                message.append(buffer.data(), got);
            }
            auto position = message.find('\n') == std::string::npos ? std::nullopt : parseForwardRequest(message);
            if (position) {
                // The search may still run when nobody waits for it any more
                auto answered = std::make_shared<std::atomic<const char*>>(nullptr);
                Util::execInUiThread([control, position = std::move(*position), answered]() {
                    forwardSearchAsync(control, position,
                                       [answered](bool found) { *answered = found ? "shown\n" : "not-open\n"; });
                });
                const ULONGLONG searchEnd = GetTickCount64() + kSearchTimeoutMs;
                while (!*answered && GetTickCount64() < searchEnd) {
                    Sleep(5);
                }
                if (const char* text = *answered) {
                    const std::string answer = text;
                    DWORD written = 0;
                    WriteFile(pipe, answer.data(), static_cast<DWORD>(answer.size()), &written, nullptr);
                    // Disconnecting discards what the editor has not read yet. It closes its side after that.
                    const ULONGLONG end = GetTickCount64() + kAnswerTimeoutMs;
                    while (PeekNamedPipe(pipe, nullptr, 0, nullptr, nullptr, nullptr) && GetTickCount64() < end) {
                        Sleep(5);
                    }
                }
            }
            DisconnectNamedPipe(pipe);
        }
    }).detach();
}
#endif

void SyncTexClient::listenForEditor([[maybe_unused]] Control* control) {
#ifdef _WIN32
    // The extension uses the same name (editorPipeName in extension.js)
    std::array<wchar_t, 257> user{};
    auto size = static_cast<DWORD>(user.size());
    if (GetUserNameW(user.data(), &size)) {
        listenForEditor(control, std::wstring(L"\\\\.\\pipe\\zournalpp-editor-") + user.data());
    }
#endif
}

}  // namespace zournal
