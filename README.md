<div align="center">
  <img src="ui/pixmaps/zournalpp-logo.png" alt="Zournal++ Logo" width="128" height="128" />
  <h1>Zournal++</h1>
  <p><strong>A fast, portable Windows fork of Xournal++ tailored for mathematical PDF annotation, stylus tablets, dynamic themes, multi-file tabs, and seamless LaTeX workflows.</strong></p>

  <p>
    <img src="https://img.shields.io/badge/Status-Primary%20%26%20Recommended-2ea043?style=flat-square" alt="Status: Primary & Recommended" />
    <img src="https://img.shields.io/badge/Base-Xournal%2B%2B%20v1.3.8-1f6feb?style=flat-square" alt="Base: Xournal++ v1.3.8" />
    <img src="https://img.shields.io/badge/Platform-Windows%20(Portable%20UCRT64)-0078D4?style=flat-square" alt="Platform: Windows Portable" />
    <img src="https://img.shields.io/badge/Themes-19%20Dynamic%20Palettes-8957e5?style=flat-square" alt="19 Dynamic Themes" />
    <img src="https://img.shields.io/badge/License-GPL--2.0--or--later-blue?style=flat-square" alt="License: GPL-2.0-or-later" />
  </p>

  <p>
    <a href="#quick-start">Quick Start</a> •
    <a href="#visual-showcase">Visual Showcase</a> •
    <a href="#ecosystem-comparison">Ecosystem Comparison</a> •
    <a href="docs/WORKFLOW_TUTORIAL.md">End-to-End Walkthrough Tutorial</a> •
    <a href="#roadmap">Roadmap</a> •
    <a href="#acknowledgements--built-with">Acknowledgements</a>
  </p>
</div>

---

> **Zournal++ is the primary, actively developed tool in this workflow ecosystem** — recommended for daily stylus note-taking, deep PDF annotation, and mathematical study alongside [LaTeX-IDE-Workflow](https://github.com/Diamond-paz/LaTeX-IDE-Workflow).  
> It ships as a **self-contained portable Windows build** with isolated config/cache folders so any existing stock Xournal++ installation remains completely untouched.

---

## Why Zournal++?

Zournal++ builds directly on the battle-tested native C++ / GTK3 / Cairo ink engine of **Xournal++ `v1.3.8`**, adding the daily ergonomics math students and pen-tablet users miss most:

- **Zero-Friction Start Layout:** Launches in dark **Floating Toolbox** mode on a warm `#fee7c4` graph canvas with **Hand** active, **adaptive black** pen ready, pure-black Windows DWM title bars across the main window and every dialog, `Fine / Medium / Thick` right above colors on the left sidebar, and shortcut keys shown in every toolbar tooltip.
- **Dynamic 19-Theme PDF & Stroke Engine:** Switch between **Original White**, **Sepia**, **Nord**, **Dracula**, **Catppuccin (Latte / Frappé / Macchiato / Mocha)**, **Gruvbox**, **Tokyo Night**, **Solarized**, **Everforest**, **Rosé Pine**, **Obsidian**, and **Warm Graph Cream** with 6 toolbar quick slots (drag-and-drop reorderable + `T` to cycle). Adaptive black ink, dark-mode highlighters, and left-sidebar `.gpl` palettes all update dynamically — **while exported PDFs always stay clean white with crisp ink**.
- **Multi-File Tabs & Conflict-Free Auto-Save:** Open multiple PDFs and notebooks in one window (`Ctrl+Tab`, `Ctrl+T`, `Ctrl+W`, `Ctrl+Shift+T`, drag-and-drop). Re-opening an already-open file focuses its existing tab. On your **first stroke** on a PDF, Zournal++ atomically creates and updates both `<doc>.xopp` (editable ink) and `<doc>_annotated.pdf` (clean white export) on a background thread without locking open PDFs on Windows. Blank notebooks create zero auto-save files.
- **Okular-Inspired Navigation & Stylus Controls:** VSync kinetic Hand drag, zero-delay **Hold `Spacebar`** temporary Hand, smooth continuous **Middle-Drag** / **`Z` Eyeglass** / **Stylus Button 2** drag-to-zoom, **Stylus Button 1 Hold** temporary Eraser, **`G`** toggleable 5 mm PDF graph grid overlay with opacity slider, keyboard-focusable left sidebar (`P` / `E` / `L`), and complete OS fullscreen **Full View (`Ctrl+Shift+F`)**.

---

## Visual Showcase

### 1. Theme Switcher & Side-by-Side Comparison (Original White · Sepia · Dracula)

<p align="center">
  <img src="docs/assets/theme-switcher-comparison.svg" alt="Zournal++ Dynamic Theme Switcher and Light vs Sepia vs Dracula Comparison" width="100%" />
</p>

### 2. Shared PDF Annotation Workflow (`.xopp` + Clean White `_annotated.pdf`)

<p align="center">
  <img src="docs/assets/shared-pdf-workflow.svg" alt="Shared PDF Annotation Workflow between VS Code LaTeX and Zournal++" width="100%" />
</p>

<details>
<summary><strong>Desktop Screenshots & GIFs (Capture Slots — Click to Expand)</strong></summary>

Live desktop screenshots can be dropped into [`docs/screenshots/`](docs/screenshots/README.md) using these exact paths (see [docs/screenshots/README.md](docs/screenshots/README.md) for privacy-safe capture sizes and instructions):

- `docs/screenshots/zournal-floating-toolbox.png` — Floating toolbox, pure-black Win32 title bars, `#fee7c4` graph canvas & LaTeX dialog (`675 × 415`)
- `docs/screenshots/zournal-themes-side-by-side.png` — Theme switcher drag-and-drop popover & live Light / Sepia / Dark pages
- `docs/screenshots/shared-pdf-export-white.png` — Dark-themed Zournal++ session alongside its clean white `_annotated.pdf` export
- `docs/screenshots/vscode-pdf-reader-ink.png` — Companion VS Code LaTeX Workshop PDF Reader with adaptive black ink and page counter

</details>

---

## Ecosystem Comparison

This project spans two repositories and three complementary components that share the same `_annotated.pdf` convention:

| Feature | **Zournal++** *(This Repo)* | **LaTeX Workshop PDF Reader** *(in `LaTeX-IDE-Workflow`)* | **Zournal PDF Studio** *(in `LaTeX-IDE-Workflow`)* |
| :--- | :--- | :--- | :--- |
| **Stability & Role** | **Primary & Recommended** — daily driver for stylus notes & PDF markup | **Stable** — best for instant side-by-side LaTeX compilation & SyncTeX | **Experimental (Not Yet Stable)** — webview prototype, low priority |
| **Runtime** | Native C++20 / GTK3 / Cairo / Poppler / QPDF desktop app | Patched PDF.js viewer inside VS Code / Antigravity IDE | Standalone VS Code Custom Editor webview (`pdfjs-dist` + `pdf-lib`) |
| **Stylus Feel & Latency** | Native WinInk / GDK pressure-sensitive ink, layers, shapes, LaTeX (`Σ`) | Low-latency GPU `<canvas>` pen, 3-size highlighter, stroke eraser | Mass-spring canvas ink + pressure taper inside Chromium webview |
| **Theme Engine** | **19 dynamic themes** + 6 drag-and-drop quick slots + dynamic `.gpl` palettes | **6 GPU-baked themes** auto-synced with IDE Light/Dark (`Ctrl+Alt+T`) | 19 themes + drag-and-drop slots (mirrors Zournal++) |
| **PDF Grid Overlay** | Built-in (`G` + 5%–100% opacity slider) | — | Built-in (`G` + opacity slider) |
| **Multi-Tab & Dedup Focus** | Native multi-file tab strip + single-instance duplicate-tab focus | Managed by VS Code editor tabs | Managed by VS Code tabs + canonical duplicate-tab focus |
| **Output Files** | `<doc>.xopp` (editable) + `<doc>_annotated.pdf` (clean white) | `<doc>.ink.json` + `<doc>_annotated.pdf` (clean white) | `<doc>.xopp` + `<doc>_annotated.pdf` (clean white) |
| **SyncTeX with `.tex`** | Planned via native VS Code ↔ Zournal++ integration | Native bidirectional SyncTeX (`Alt+Enter` / `Ctrl+Click`) | Not built-in |

---

## Quick Start

> **New here?** Follow the step-by-step **[End-to-End Workflow Walkthrough Tutorial](docs/WORKFLOW_TUTORIAL.md)** to practice every tool, shortcut, theme, tab feature, and the VS Code LaTeX handoff in 15 minutes.

### 1. Launch Portable Zournal++ (Windows)

From the cloned repository root (after building/unpacking `build/dist/`):

```powershell
# Launch with an isolated portable profile (never touches stock Xournal++)
powershell -NoProfile -ExecutionPolicy Bypass -File .\launch-zournal.ps1

# Optional: pass one or more PDF / .xopp files directly into tabs
powershell -NoProfile -ExecutionPolicy Bypass -File .\launch-zournal.ps1 path\to\lecture.pdf
```

### 2. Optional Start Menu & "Open With" Registration (No Admin Required)

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\windows-setup\register-zournalpp.ps1
# Add -CreateDesktopShortcut for a Desktop icon; pass -Uninstall to remove cleanly
```

### 3. Build from Source (Windows MSYS2 UCRT64)

Prerequisites: [MSYS2](https://www.msys2.org/) with the `UCRT64` toolchain (`mingw-w64-ucrt-x86_64-cmake`, `ninja`, `gcc`, `gtk3`, `poppler`, `qpdf`, `gtksourceview4`, `librsvg`, `libxml2`, `libzip`, `lua`, `portaudio`, `libsndfile`, `imagemagick`, `pkgconf`). See [readme/WindowsBuild.md](readme/WindowsBuild.md) for the full upstream build details.

```bash
# Inside MSYS2 UCRT64 shell at the repository root:
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
bash windows-setup/package-portable.sh build
```

This creates a self-contained portable folder at `build/dist/` (`Zournal++.exe`, DLLs, GTK/Poppler/QPDF/Fontconfig assets, and all 19 `.gpl` palettes).

---

## Essential Hotkeys & Stylus Controls

| Input | Action |
| :--- | :--- |
| **`P`** / **`L`** | Select **Pen** / **Highlighter** & focus left sidebar (use `↑`/`↓` + `Enter` to pick thickness/color, `Esc` to return) |
| **`E`** | Tap: toggle **Eraser** ↔ previous tool · Hold (≥ 240 ms / while erasing): temporary Eraser |
| **`H`** / **Hold `Space`** | **Hand** tool / Zero-delay temporary Hand panning with smooth VSync kinetic scroll |
| **`S`** | **Region / Lasso Select** tool |
| **`1`–`9`**, **`0`** | Select dynamic palette colors 1–10 (adapts automatically when switching themes) |
| **`T`** | Cycle through the 6 quick-toggle PDF themes (drag swatches to reorder or pin from `▾ More Themes`) |
| **`G`** | Toggle 5 mm **PDF Graph Grid Overlay** (click chevron for live 5%–100% opacity slider) |
| **`W`** | Toggle **Fit Width** ↔ **Fit Page** |
| **`Z`** / **Middle-Drag** | **Eyeglass Zoom** toggle (`Esc` exits) / Hold middle mouse button & drag up/down to zoom smoothly |
| **`Ctrl+Shift+F`** | **Full View** — complete OS fullscreen hiding menubar, toolbars, sidebar, and tab bar |
| **`Ctrl+Shift+X`** | Open **Insert LaTeX** dialog (`675 × 415` default size, dark title bar) |
| **`Ctrl+T`** / **`Ctrl+W`** / **`Ctrl+Shift+T`** | New blank graph tab / Close active tab / Reopen last closed tab |
| **`Ctrl+Tab`** / **`Ctrl+Shift+Tab`** | Switch to next / previous tab |
| **Stylus Button 1 (Hold)** | Temporary **Eraser** (supports native stylus button and Huion default `'E'` hold) |
| **Stylus Button 2** *(or `Space` + Btn 1/2)* | Hold + drag up/down for smooth continuous **zoom in/out** |

---

## Roadmap

- **Primary Focus — Zournal++ Stability & Polish:** Continue refining stylus responsiveness, drag-zoom feel, edge-case UI polish, and deferred quality-of-life upgrades directly in Zournal++.
- **Native VS Code ↔ Zournal++ Integration:** Enable VS Code / LaTeX Workshop to open compiled PDFs directly inside **Zournal++** and automatically refresh/reload the open PDF inside Zournal++ every time LaTeX finishes compiling — reusing the existing tab and preserving all active `.xopp` annotations seamlessly.
- **Zournal PDF Studio (Low Priority / Experimental):** Kept on a separate experimental branch inside `LaTeX-IDE-Workflow`; active feature investment is prioritized on Zournal++ and native VS Code ↔ Zournal++ integration.

---

## Acknowledgements & Built With

Zournal++ stands on the shoulders of an extraordinary open-source community. Thank you to every project and maintainer below:

### Upstream Applications & Workflow Inspiration
| Project | Role | License |
| :--- | :--- | :--- |
| **[Xournal++](https://github.com/xournalpp/xournalpp)** (`v1.3.8`) | Upstream C++/GTK3 note-taking engine this fork is built upon (originally descended from [Xournal](https://sourceforge.net/projects/xournal/)) | GPL-2.0-or-later |
| **[KDE Okular](https://invent.kde.org/graphics/okular)** ([okular.kde.org](https://okular.kde.org/)) | Open-source architectural reference for smooth kinetic Hand panning and deferred-raster drag-to-zoom ergonomics | GPL-2.0-or-later |
| **[LaTeX Workshop](https://github.com/James-Yu/LaTeX-Workshop)** | Companion VS Code LaTeX compilation, SyncTeX, and PDF preview environment | MIT |
| **[doq](https://github.com/shivaprsd/doq)** & **[doqment](https://github.com/shivaprsd/doqment)** *(Shiva Prasad)* | Inspiration for non-destructive reader-mode PDF color-remapping themes across the companion VS Code workflow | MIT |

### Theme Palettes & Color Schemes
| Theme / Source | Upstream Link | License / Notes |
| :--- | :--- | :--- |
| **Dracula for Xournal++** | [draculatheme.com/xournalpp](https://draculatheme.com/xournalpp) · [dracula/xournalpp](https://github.com/dracula/xournalpp) | MIT |
| **Catppuccin** *(Latte, Frappé, Macchiato, Mocha)* | [catppuccin/catppuccin](https://github.com/catppuccin/catppuccin) (Xournal++ integration inspired by [myNicole98/Xournalpp-Catppuccin](https://github.com/myNicole98/Xournalpp-Catppuccin)) | MIT *(palettes authored from official Catppuccin spec)* |
| **Nord** *(Nord Light & Nord Dark)* | [nordtheme/nord](https://github.com/nordtheme/nord) | MIT |
| **Firefox Reader View Sepia** | [Mozilla Firefox](https://www.mozilla.org/firefox/) Reader View sepia palette | MPL-2.0 |
| **Gruvbox** *(Dark & Light)* | [morhetz/gruvbox](https://github.com/morhetz/gruvbox) | MIT |
| **Tokyo Night** | [enkia/tokyo-night-vscode-theme](https://github.com/enkia/tokyo-night-vscode-theme) · [folke/tokyonight.nvim](https://github.com/folke/tokyonight.nvim) | MIT / Apache-2.0 |
| **Solarized** *(Light & Dark)* | [altercation/solarized](https://github.com/altercation/solarized) | MIT |
| **Everforest** *(Dark)* | [sainnhe/everforest](https://github.com/sainnhe/everforest) | MIT |
| **Rosé Pine** | [rose-pine/rose-pine-theme](https://github.com/rose-pine/rose-pine-theme) | MIT |
| **Obsidian Dark, Pure B&W Inverted & Warm Graph Cream** | Custom palettes tuned for this project | GPL-2.0-or-later |

### Core Native Libraries, APIs & Build Toolchain
| Library / Tool | Role | License |
| :--- | :--- | :--- |
| **[GTK 3](https://www.gtk.org/)** & **[GLib](https://gitlab.gnome.org/GNOME/glib)** | Cross-platform desktop UI toolkit, input events, and frame-clock animation | LGPL-2.1-or-later |
| **[Cairo](https://www.cairographics.org/)** | Hardware/2D vector graphics rendering for strokes, grids, and PDF overlays | LGPL-2.1 / MPL-1.1 |
| **[Poppler](https://poppler.freedesktop.org/)** (`poppler-glib`) | Fast RAM-backed PDF parsing and page rasterization | GPL-2.0 / GPL-3.0 |
| **[QPDF](https://github.com/qpdf/qpdf)** | Structural PDF manipulation for clean background `_annotated.pdf` export | Apache-2.0 |
| **[GtkSourceView 4](https://gitlab.gnome.org/GNOME/gtksourceview)** | Syntax-highlighted embedded LaTeX formula editor | LGPL-2.1-or-later |
| **[Fontconfig](https://gitlab.freedesktop.org/fontconfig/fontconfig)** | Font discovery and configuration bundled for portable Windows builds | MIT / HPND |
| **[librsvg](https://gitlab.gnome.org/GNOME/librsvg)**, **[libxml2](https://gitlab.gnome.org/GNOME/libxml2)**, **[libzip](https://libzip.org/)**, **[zlib](https://www.zlib.net/)** | SVG icons, `.xopp` XML/gzip serialization, and archive handling | LGPL-2.1 / MIT / BSD-3 / zlib |
| **[Lua](https://www.lua.org/)**, **[PortAudio](http://www.portaudio.com/)**, **[libsndfile](https://libsndfile.github.io/libsndfile/)**, **[cpptrace](https://github.com/jeremy-rifkin/cpptrace)** | Plugin scripting, optional audio notes, and diagnostic stack traces | MIT / LGPL-2.1 |
| **[CMake](https://gitlab.kitware.com/cmake/cmake)**, **[Ninja](https://github.com/ninja-build/ninja)**, **[MSYS2 UCRT64](https://github.com/msys2)**, **[ImageMagick](https://imagemagick.org/)** | Build system, fast incremental compilation, Windows UCRT64 runtime, and `.ico` generation | BSD-3 / Apache-2.0 / ImageMagick |
| **[Win32 DWM API (`dwmapi`)](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/nf-dwmapi-dwmsetwindowattribute)** | `DwmSetWindowAttribute` (`DWMWA_USE_IMMERSIVE_DARK_MODE`, `DWMWA_CAPTION_COLOR`) for pure-black Windows title bars | Microsoft Win32 SDK |

---

## License

Zournal++ is a derivative fork of **Xournal++** and is distributed under the **[GNU General Public License v2.0 or later (GPL-2.0-or-later)](LICENSE)**, in full compliance with upstream Xournal++ licensing obligations. All upstream copyright notices ([`LICENSE`](LICENSE), [`AUTHORS`](AUTHORS), [`copyright.txt`](copyright.txt)) are preserved verbatim.
