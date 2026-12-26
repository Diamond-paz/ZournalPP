/*
 * Zournal++ (Xournal++ fork)
 *
 * SyncTeX reverse search client (Ctrl+Left Click on PDF-backed pages -> .tex line).
 * Uses `synctex edit -o "<pageno>:<x_pt>:<y_pt>:<sourcePdfPath>"` and delivers the
 * result to the active IDE via loopback WebSocket (ws://127.0.0.1:41937), with a
 * fallback to `code -r -g "<file>:<line>"`.
 */

#pragma once

#include <cstddef>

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
};

}  // namespace zournal
