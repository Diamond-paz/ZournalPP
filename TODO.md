# Roadmap & Deferred Improvements — Zournal++

This document tracks upcoming polish and deferred enhancements for **Zournal++** (`feat/zournal-workflow`).

---

## Deferred Zournal++ Feature Backlog

- [ ] **`.xopp` file-association icon:** Decide whether `.xopp` files on Windows should display the new **Zournal++** icon or keep the classic Xournal++ icon.
- [ ] **Dynamically sized Eraser tool:** Add live dynamic eraser sizing (e.g., pressure-adaptive or drag-resizable eraser radius).
- [ ] **PDF content selection & copy tool:** Add a dedicated PDF text/region selection & copy tool (distinct from stroke Lasso Select) so underlying PDF formulas or figures can be copied and pasted onto inserted blank/graph pages.
- [ ] **Full dynamic color remapping across themes:** Dynamically remap every stroke and palette color (beyond adaptive black/white ink) to harmonize cleanly with the active PDF theme.

---

## Companion VS Code Integration Roadmap

- [x] **One-click "Open in Zournal++" & shared `.xopp` live sync:** Companion [LaTeX-IDE-Workflow](https://github.com/Diamond-paz/LaTeX-IDE-Workflow) now opens the active PDF directly inside Zournal++ (focusing existing tabs), shares `<doc>.xopp` + clean white `<doc>_annotated.pdf`, and syncs external edits via live `<canvas>` updates + `F5` / idle focus-in reload.
- [ ] **Native auto-open / auto-reload on LaTeX compile:** Optional LaTeX Workshop workflow to launch and reload compiled PDFs directly in **Zournal++** after every build while preserving `.xopp` annotations.
