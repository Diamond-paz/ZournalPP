/*
 * Zournal++ (Xournal++ fork)
 *
 * SyncTeX reverse search client (Alt+Left Click on PDF-backed pages -> .tex line).
 * Uses `synctex edit -o "<pageno>:<x_pt>:<y_pt>:<sourcePdfPath>"` and delivers the
 * result to the active IDE via loopback WebSocket (ws://127.0.0.1:41937), with a
 * fallback to `code -r -g "<file>:<line>"`.
 *
 * Forward search (Alt+Enter in the IDE -> the place in the open PDF). The IDE extension
 * writes one line to a named pipe of the user:
 *   synctex-forward<TAB><line, from 1><TAB><column, from 1><TAB><path of the .tex file><LF>
 * and gets one back: shown<LF>, or not-open<LF> if no open tab has a PDF made from that file.
 */

#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>

#include "filesystem.h"

class Control;

namespace zournal {

class SyncTexClient {
public:
    /**
     * Resolve the canonical source PDF path for SyncTeX lookup (never `_annotated.pdf`
     * when the sibling `<doc>.pdf` exists).
     */
    static fs::path resolveSourcePdfPath(const fs::path& pdfPath);

    /**
     * Launch an asynchronous SyncTeX reverse search on a background thread.
     *
     * @param control Active Control instance (used to resolve PDF path and show transient status).
     * @param pdfPageNo1Based Real 1-based PDF page number (from page->getPdfPageNr() + 1).
     * @param xPt Click X coordinate in PDF big points (72 pt/in, top-left origin).
     * @param yPt Click Y coordinate in PDF big points (72 pt/in, top-left origin).
     */
    static void reverseSearchAsync(Control* control, size_t pdfPageNo1Based, double xPt, double yPt);

    /// A place in a source file, as the editor sends it. Line and column count from 1.
    struct SourcePosition {
        int line = 0;
        int column = 0;
        std::string file;  ///< UTF-8
    };

    /// @return nothing if the message is not a valid request for a forward search
    static std::optional<SourcePosition> parseForwardRequest(const std::string& message);

    /**
     * Show the place that belongs to a position in the source, in the open tab whose PDF was made from it (the active tab
     * first). Does nothing if there is no such tab. The window is neither raised nor focused: the user goes on typing in
     * the editor.
     *
     * @param done Gets false if there is no such tab. Called once, from any thread.
     */
    static void forwardSearchAsync(Control* control, SourcePosition position, std::function<void(bool)> done = {});

    /// Listen for requests of the editor until the program ends. Only on Windows.
    static void listenForEditor(Control* control);
#ifdef _WIN32
    static void listenForEditor(Control* control, std::wstring pipeName);
#endif
};

}  // namespace zournal
