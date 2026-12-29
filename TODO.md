# Roadmap & Deferred Improvements — Zournal++

This document tracks upcoming polish and deferred enhancements for **Zournal++** (`feat/zournal-workflow`).

---

## Deferred Zournal++ Feature Backlog

- [ ] **`.xopp` file-association icon:** Decide whether `.xopp` files on Windows should display the new **Zournal++** icon or keep the classic Xournal++ icon.
- [ ] **Dynamically sized Eraser tool:** Add live dynamic eraser sizing (e.g., pressure-adaptive or drag-resizable eraser radius).
- [ ] **PDF content selection & copy tool:** Copy a region of the PDF itself (formulas, figures, text) and paste it onto an inserted page. This is separate from selecting strokes. Copying plain text works already with the **Select PDF Text** tools; what is missing is the region as an image or vector graphic.
- [ ] **Expandable color sidebar with full theme remapping:** Let the sidebar expand to more colors than the four core slots (black, red, blue, yellow) and remap all of them, and the strokes drawn with them, with the active theme. The four core slots follow the theme already.

---

## Companion VS Code Integration Roadmap

- [x] **One-click "Open in Zournal++" & shared `.xopp` live sync:** Companion [LaTeX-IDE-Workflow](https://github.com/Diamond-paz/LaTeX-IDE-Workflow) now opens the active PDF directly inside Zournal++ (focusing existing tabs), shares `<doc>.xopp` + clean white `<doc>_annotated.pdf`, and syncs external edits via live `<canvas>` updates + `F5` / idle focus-in reload.
- [ ] **Native auto-open / auto-reload on LaTeX compile:** Optional LaTeX Workshop workflow to launch and reload compiled PDFs directly in **Zournal++** after every build while preserving `.xopp` annotations.
