# Visual Showcase Screenshots — Capture Guide

This folder holds real desktop screenshots and GIFs displayed on the GitHub README.
The README currently renders crisp built-in vector visuals (`docs/assets/*.svg`) and the official `Zournal++` logo so there are **zero broken image links**. Follow the checklist below whenever you want to add live desktop captures.

> **Privacy Check Before Capturing:** Close or hide any personal folders, file paths, or course documents containing your name or private info. Use a generic sample document (for example, a fresh blank graph pad or a generic template PDF) and launch Zournal++ with its isolated portable profile.

---

## Recommended Captures (4 Shots)

| Target Filename | Recommended Size | What to Capture |
| :--- | :--- | :--- |
| `zournal-floating-toolbox.png` | `1600 × 960` | Zournal++ in default **Floating Toolbox** layout showing pure-black Windows title bar, `#fee7c4` graph canvas, `Fine/Medium/Thick` above dynamic colors on the left sidebar, top toolbar with theme swatches + grid overlay, and a short handwritten equation + LaTeX box (`Ctrl+Shift+X`). |
| `zournal-themes-side-by-side.png` | `1600 × 900` | The **More Themes** drag-and-drop popover open alongside a side-by-side composite (or short GIF `zournal-theme-switch.gif`) cycling **Original White → Sepia → Dracula** on the same annotated PDF. |
| `shared-pdf-export-white.png` | `1600 × 900` | Split-screen view showing Zournal++ displaying an annotated PDF in a **dark theme** (e.g., Dracula or Catppuccin Mocha) on the left and the auto-exported **`<doc>_annotated.pdf`** open in a standard viewer on the right showing **clean white paper with crisp black ink**. |
| `vscode-pdf-reader-ink.png` | `1600 × 960` | VS Code with a sample `.tex` file on the left and the **LaTeX Workshop PDF Reader** on the right showing the 6-theme switcher, page counter, and adaptive black stylus ink markup. |

---

## Quick Capture Tips (Windows)

- **Static PNGs:** Press **`Win+Shift+S`** (Snipping Tool → Window mode) and save into this `docs/screenshots/` folder using the exact filenames above.
- **Short GIFs (optional):** Use [ScreenToGif](https://www.screentogif.com/) at `15–20 FPS`, `1280 px` width, keeping each GIF under `5 MB` for fast GitHub page loads.
- **Activating in `README.md`:** Once the files are saved here, uncomment the screenshot gallery block in the root `README.md` and commit both `docs/screenshots/*.png` and `README.md`.
