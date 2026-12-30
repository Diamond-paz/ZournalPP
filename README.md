<div align="center">
  <img src="ui/pixmaps/zournalpp-logo.png" alt="Zournal++ Logo" width="128" height="128" />
  <h1>Zournal++</h1>
  <p><strong>A fast, portable Windows fork of Xournal++ tailored for mathematical PDF annotation, stylus tablets, dynamic themes, multi-file tabs, and live LaTeX workflows.</strong></p>

  <p>
    <img src="https://img.shields.io/badge/Status-Primary%20%26%20Recommended-2ea043?style=flat-square" alt="Status: Primary & Recommended" />
    <img src="https://img.shields.io/badge/Base-Xournal%2B%2B%20v1.3.8-1f6feb?style=flat-square" alt="Base: Xournal++ v1.3.8" />
    <img src="https://img.shields.io/badge/Platform-Windows%20(Portable%20UCRT64)-0078D4?style=flat-square" alt="Platform: Windows Portable" />
    <img src="https://img.shields.io/badge/Themes-20%20Dynamic%20Palettes-8957e5?style=flat-square" alt="20 Dynamic Themes" />
    <img src="https://img.shields.io/badge/License-GPL--2.0--or--later-blue?style=flat-square" alt="License: GPL-2.0-or-later" />
  </p>

  <p>
    <a href="#visual-showcase">Visual Showcase</a> •
    <a href="#quick-start">Quick Start</a> •
    <a href="#essential-hotkeys--stylus-controls">Hotkeys &amp; Stylus</a> •
    <a href="#ecosystem-comparison">Ecosystem Comparison</a> •
    <a href="docs/WORKFLOW_TUTORIAL.md"><strong>End-to-End Walkthrough Tutorial</strong></a> •
    <a href="TODO.md">Roadmap &amp; TODO</a> •
    <a href="docs/DEVELOPMENT_HANDOVER.md">Development Handover</a> •
    <a href="#acknowledgements--built-with">Acknowledgements</a>
  </p>
</div>

<p align="center">
  <img src="docs/screenshots/zournal-theme-wave-comparison.jpg" alt="Zournal++ Dynamic PDF Theme Comparison: Original White, Dark, Sepia, and Sky Blue" width="100%" />
  <br />
  <em>One compiled LaTeX PDF viewed live across Original White, Dark, Sepia, and Sky Blue — always exporting cleanly to white paper.</em>
</p>

---

> **Zournal++ is the primary, actively developed tool in this workflow ecosystem** — recommended for daily stylus note-taking, deep PDF annotation, and mathematical study alongside [LaTeX-IDE-Workflow](https://github.com/Diamond-paz/LaTeX-IDE-Workflow).  
> It ships as a **self-contained portable Windows build** with isolated config/cache folders so any existing stock Xournal++ installation remains completely untouched.

---

## Why Zournal++?

Zournal++ builds directly on the battle-tested native C++ / GTK3 / Cairo ink engine of **Xournal++ `v1.3.8`**, adding the daily ergonomics math students and pen-tablet users miss most:

- **Zero-Friction Start Layout:** Launches in dark **Floating Toolbox** mode on white graph paper with **Hand** active, **adaptive black** pen and **yellow** highlighter ready, pure-black Windows DWM title bars across the main window and every dialog, **one button for every brush size** of the active tool (five for pen and eraser, three for the highlighter) above four **split-circle ink colors** on the left sidebar, each with a dark rectangle behind the active one, **one color dialog for everything** with hue, saturation, value, hex, a split-circle preview and a screen-wide multi-monitor **Eyedropper**, and shortcut keys shown in every toolbar tooltip.
- **Dynamic 20-Theme PDF & Stroke Engine:** Switch effortlessly between **Original White**, **Sky Blue**, **Sepia**, **Nord**, **Dracula**, **Catppuccin (Latte / Frappé / Macchiato / Mocha)**, **Gruvbox**, **Tokyo Night**, **Solarized**, **Everforest**, **Rosé Pine**, **Obsidian**, and **Warm Graph Cream** with 6 toolbar quick slots (drag-and-drop reorderable + active highlight ring + `T` to cycle). Clicking themes in **`▾ More Themes`** keeps the menu open for instant comparisons, while adaptive black ink, dark-mode highlighters, and left-sidebar `.gpl` palettes update in place with zero toolbar flicker — **and exported PDFs always stay clean white with crisp ink**.
- **Multi-File Tabs, Live Lossless `.xopp` Sync & Conflict-Free Auto-Save:** Open multiple PDFs and notebooks in one window (`Ctrl+Tab`, `Ctrl+T`, enlarged `+` button, `Ctrl+W`, `Ctrl+Shift+T`, drag-and-drop) with an **Okular-style multi-tab close confirmation dialog**. Closing the last PDF tab cleanly resets the document and cache to a blank graph page. Re-opening an already-open file focuses and raises its existing tab. On your **first stroke** on a PDF, Zournal++ writes `<doc>.xopp` strictly *after* the stroke commits to the layer (with monotonic sequence + content-hash conflict detection so external edits are never silently overwritten) and debounces background QPDF `<doc>_annotated.pdf` export (`500 ms` idle, in the background; only quitting waits for it) without locking open PDFs on Windows. External edits from VS Code show a **`↻ Updated (F5)`** pill and auto-reload safely when idle. Blank notebooks create zero auto-save files.
- **Okular-Inspired Navigation, Unified Stylus State Machine & Custom Hotkey Profiles:** VSync kinetic Hand drag, `50%` left/right **horizontal overscroll** so page edges can be centered while writing, **Hold `Spacebar`** zero-delay temporary Hand vs. **Tap `Spacebar` / `Backspace`** incremental scroll, **Hold `Z`** Eyeglass Zoom (preserving eyeglass across `Space` pan), **Middle-Drag** & **`Space` + Stylus Button** continuous drag-to-zoom, deterministic **Stylus Button 1** (tap: strict `Pen ↔ Eraser`, double-tap: `Undo`, hold: temp Eraser) & **Stylus Button 2** (tap: `Selection ↔ Previous`, exactly like the key **`S`**, double-tap: `Redo`, hold/drag: temp Lasso restoring previous tool on release; zero stray dot, zero context/Win32 system menu; also while the mouse is on another monitor or Zournal++ is in the background), **Preferences → Stylus & Hotkeys** (also via the **`Stylus`** tab-bar button) with live device/tool readout, raw button capture, **pen pressure per tablet** (each tablet is recognised automatically and keeps its own settings in three modes: **Simple** sliders, a three-point **Custom Curve** and an editable **Bézier Curve** with draggable handles), and customizable profiles persisted in `portable-profile/`, **Draw Shape** auto-revert + `P` return to Pen, **`G`** toggleable 5 mm PDF graph grid overlay with opacity slider, keyboard-focusable left sidebar (`P` / `E` / `L`), and complete OS fullscreen **Full View (`Ctrl+Shift+F`)** that preserves your pages sidebar state.

---

## Visual Showcase

### 1. Workspace Layout, Multi-File Tabs & Floating Toolbox

<p align="center">
  <img src="docs/screenshots/zournal-floating-toolbox.png" alt="Zournal++ Workspace with Dark Titlebar, Floating Toolbox, Multi-File Tabs, and Sepia PDF Markup" width="100%" />
</p>

### 2. 20 Dynamic PDF Themes & Drag-and-Drop Quick Slots

<table>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/zournal-theme-white.png" alt="Original White PDF Theme" width="100%" />
      <br /><strong>Original White</strong>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/zournal-theme-sepia.png" alt="Sepia PDF Theme" width="100%" />
      <br /><strong>Sepia</strong>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/zournal-theme-nord-light.png" alt="Nord Light PDF Theme" width="100%" />
      <br /><strong>Nord Light</strong>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/zournal-theme-dark.png" alt="Dark PDF Theme (Dracula / Tokyo Night)" width="100%" />
      <br /><strong>Dark Mode (Adaptive Text &amp; Diagrams)</strong>
    </td>
  </tr>
</table>

<details>
<summary><strong>Theme Switcher Menu &amp; Dynamic Adaptive Ink (Light vs. OLED Dark) — Click to Expand</strong></summary>

<br />

<table>
  <tr>
    <td width="34%" align="center">
      <img src="docs/screenshots/zournal-theme-menu.png" alt="Zournal++ Drag-and-Drop Theme Menu Popover" width="100%" />
      <br /><em>Drag any of the 20 themes onto Quick Slots 1–5; click repeatedly with menu open to compare live.</em>
    </td>
    <td width="33%" align="center">
      <img src="docs/screenshots/zournal-dynamic-ink-light.png" alt="Dynamic Black Ink on Light Graph Paper" width="100%" />
      <br /><em>Adaptive Black ink + palette strokes on light paper.</em>
    </td>
    <td width="33%" align="center">
      <img src="docs/screenshots/zournal-dynamic-ink-dark.png" alt="Dynamic Adaptive White Ink on OLED Black Theme" width="100%" />
      <br /><em>Same strokes automatically inverted for dark themes (exports stay crisp black on white!).</em>
    </td>
  </tr>
</table>

</details>

### 3. Shared Live `.xopp` + Clean White `_annotated.pdf` Architecture

<p align="center">
  <img src="docs/assets/shared-pdf-workflow.svg" alt="Shared PDF Annotation Workflow between VS Code LaTeX and Zournal++" width="100%" />
</p>

---

## Ecosystem Comparison

This project spans two repositories and three complementary tools that share the exact same `<doc>.xopp` + `<doc>_annotated.pdf` workflow:

| Feature | **Zournal++** *(This Repo)* | **LaTeX Workshop PDF Reader** *(in `LaTeX-IDE-Workflow`)* | **Zournal PDF Studio** *(in `LaTeX-IDE-Workflow`)* |
| :--- | :--- | :--- | :--- |
| **Stability & Role** | **Primary & Recommended** — daily driver for stylus notes & PDF markup | **Stable** — instant side-by-side LaTeX compilation, SyncTeX & one-click **Open in Zournal++** | **Experimental / Deprecated for Now** — webview prototype, low priority |
| **Runtime** | Native C++20 / GTK3 / Cairo / Poppler / QPDF desktop app | Patched PDF.js viewer inside VS Code / Antigravity IDE | Standalone VS Code Custom Editor webview (`pdfjs-dist` + `pdf-lib`) |
| **Stylus Feel & Latency** | Native WinInk / GDK pressure-sensitive ink, layers, shapes, LaTeX (`Σ`), screen-wide eyedropper | Native single-image tool cursors, smooth stylus Hand drag, independent Pen/Eraser/Highlighter sizes | Mass-spring canvas ink + pressure taper inside Chromium webview |
| **Theme Engine** | **20 dynamic themes** (incl. **Sky Blue**) + 6 drag-and-drop quick slots + dynamic `.gpl` palettes | **6 GPU-baked themes** auto-synced with IDE Light/Dark (`Ctrl+Alt+T`) | 19 themes + drag-and-drop slots |
| **PDF Grid Overlay** | Built-in (`G` + 5%–100% opacity slider) | — | Built-in (`G` + opacity slider) |
| **Multi-Tab & Dedup Focus** | Native multi-file tab strip + Okular close prompt + duplicate-tab focus & raise | Managed by VS Code editor tabs + **Open in Zournal++** handoff | Managed by VS Code tabs + canonical duplicate-tab focus |
| **Shared Files & Live Sync** | `<doc>.xopp` + clean white `<doc>_annotated.pdf` (immediate `.xopp`, debounced QPDF, `F5`/focus-in sync) | `<doc>.xopp` + clean white `<doc>_annotated.pdf` (live `.xopp` watcher → zero-flicker canvas sync) | `<doc>.xopp` + `<doc>_annotated.pdf` |
| **SyncTeX with `.tex`** | `Alt+Click` jumps to the source line in VS Code or Antigravity; `Alt+Enter` in the editor shows the line in the open PDF, without opening a second viewer | Native bidirectional SyncTeX (`Alt+Enter` / `Alt+Click`) | Not built-in |

---

## Quick Start

> **New here?** Follow the step-by-step **[End-to-End Workflow Walkthrough Tutorial](docs/WORKFLOW_TUTORIAL.md)** to practice every tool, shortcut, theme, tab feature, and the live VS Code ↔ Zournal++ handoff in 15 minutes.

### 1. Launch Portable Zournal++ (Windows)

From the cloned repository root (after building/unpacking `build/dist/`):

```powershell
# Launch with an isolated portable profile (never touches stock Xournal++)
powershell -NoProfile -ExecutionPolicy Bypass -File .\launch-zournal.ps1

# Optional: pass one or more PDF / .xopp files directly into tabs
powershell -NoProfile -ExecutionPolicy Bypass -File .\launch-zournal.ps1 path\to\lecture.pdf
```

### 2. Optional Start Menu & "Open With" Registration (No Admin Required)

Registering also writes an HKCU `App Paths` entry so the **Open in Zournal++** button inside VS Code finds `Zournal++.exe` automatically:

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

This creates a self-contained portable folder at `build/dist/` (`Zournal++.exe`, DLLs, GTK/Poppler/QPDF/Fontconfig assets, and all 20 `.gpl` palettes).

---

## Essential Hotkeys & Stylus Controls

| Input | Action |
| :--- | :--- |
| **`P`** / **`L`** | Select **Pen** (exits Draw Shape → freehand Pen) / **Highlighter** (defaults to yellow) & focus left sidebar (`↑`/`↓` + `Enter` to pick thickness/color, `Esc` to return) |
| **`E`** | Tap: toggle **Eraser** ↔ previous tool · Hold (≥ 240 ms / while erasing): temporary Eraser |
| **`H`** / **`S`** | **Hand** tool (kinetic drag + 50% horizontal overscroll) / toggle the **selection tool** used last (at first **Select Region**) ↔ previous tool |
| **`B`** / **`X`** | Next **brush size** of the current tool, the same ones as on the left sidebar (highlighter: 2.5, 3 and 3.5 mm) / show or hide the **pages sidebar** |
| **Hold `Space`** / **Tap `Space`** / **`Backspace`** | **Hold:** zero-delay temporary Hand · **Tap (`< 220 ms`):** scroll forward slightly · **`Backspace`** (or `Shift+Space`): scroll backward slightly across all tools |
| **Hold `Z`** / **Middle-Drag** | **Hold `Z`:** temporary **Eyeglass Zoom** (returns to prior tool on release; `Space` pan inside eyeglass restores eyeglass!) · **Middle-Drag:** smooth continuous zoom |
| **`1`–`4`** / **`C`** | Select one of the four ink colors (black, red, blue, yellow) / next color. The strokes on the page follow the active theme, also in a color of your own. The large part of each circle is the color itself, the corner is how the active theme shows it. Click the selected color to change it, right-click for a menu |
| **`Shift` while drawing** | Straight line at the width of the brush |
| **`Alt+Click`** | Jump from the PDF to the line in the `.tex` file |
| **`T`** / **`G`** / **`W`** | Cycle 6 quick PDF themes / Toggle 5 mm **PDF Graph Grid Overlay** / Toggle **Fit Width** ↔ **Fit Page** |
| **`F5`** | Reload external `.xopp` / PDF edits from VS Code (also auto-reloads cleanly on window focus when idle) |
| **`F11`** | Full screen. The pages sidebar stays open or closed as it was |
| **`Ctrl+Shift+F`** | **Full View** — full screen with the page only: no menu, toolbars, tabs or pages sidebar. Leaving it brings everything back as it was |
| **`Esc`** | Leaves Full View, the presentation or the full screen, one step at a time |
| **`Ctrl+Shift+X`** | Open **Insert LaTeX** dialog (`675 × 415` default size, dark title bar) |
| **`Ctrl+T`** / **`Ctrl+W`** / **`Ctrl+Shift+T`** / **`Ctrl+Tab`** | New blank white graph tab / Close tab / Reopen closed tab / Switch tab (closing window with multiple tabs shows Okular-style confirmation) |
| **Stylus Button 1** | Tap: **`Pen ↔ Eraser`**, from a selection tool back to **Pen** · Double-Tap: **`Undo (Ctrl+Z)`** · Hold: temporary **Eraser** *(customizable in **Stylus & Hotkeys**)* |
| **Stylus Button 2** | Tap: **last used selection tool ↔ previous tool**, the same as **`S`** · Double-Tap: **`Redo (Ctrl+Y)`** · Hold + touch: temporary **Select Region**, a loop drawn with a dotted line *(restores prior tool on release; zero stray dot, zero context/system menu)* |
| **`Space`** or **Hand** + held **Button 1** | **Magnifying Glass**: touch the page and drag up/down to zoom |
| **`Space` + Stylus Button 2** | Touch the page and drag up/down for smooth continuous **zoom in/out** *(overrides tap/hold/double-tap)* |
| **Dial of a Huion tablet** | Smooth zoom or scrolling, depending on the mode chosen in the Huion driver |

---

## Roadmap

See [TODO.md](TODO.md) for the tracked backlog:

- **Primary Focus — Zournal++ Stability & Polish:** Continue refining stylus responsiveness, `.xopp` icon branding, and copying a region of a PDF as text or picture.
- **Native VS Code ↔ Zournal++ Auto-Compile Reload:** Build on the live `.xopp` sync + **Open in Zournal++** button so LaTeX Workshop can optionally open and refresh compiled PDFs straight inside Zournal++ on every compile.
- **Zournal PDF Studio (Experimental / Deprecated for Now):** Kept on a separate experimental branch inside `LaTeX-IDE-Workflow`; active feature work focuses on **Zournal++** and **LaTeX Workshop PDF Reader**.

---

## Acknowledgements & Built With

Zournal++ stands on the shoulders of an extraordinary open-source community. Thank you to every project and maintainer below:

### Upstream Applications & Workflow Inspiration
| Project | Role | License |
| :--- | :--- | :--- |
| **[Xournal++](https://github.com/xournalpp/xournalpp)** (`v1.3.8`) | Upstream C++/GTK3 note-taking engine this fork is built upon (originally descended from [Xournal](https://sourceforge.net/projects/xournal/)) | GPL-2.0-or-later |
| **[KDE Okular](https://invent.kde.org/graphics/okular)** ([okular.kde.org](https://okular.kde.org/)) | Open-source architectural reference for smooth kinetic Hand panning, deferred-raster drag-to-zoom, and multi-tab close confirmation UX | GPL-2.0-or-later |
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
| **Sky Blue, Obsidian Dark, Pure B&W Inverted & Warm Graph Cream** | Custom palettes tuned for this project | GPL-2.0-or-later |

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
| **[Win32 DWM API (`dwmapi`)](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/nf-dwmapi-dwmsetwindowattribute)** & **Win32 GDI** | `DwmSetWindowAttribute` (`DWMWA_USE_IMMERSIVE_DARK_MODE`, `DWMWA_CAPTION_COLOR`) for pure-black title bars and multi-monitor virtual-screen eyedropper sampling | Microsoft Win32 SDK |

---

## License

Zournal++ is a derivative fork of **Xournal++** and is distributed under the **[GNU General Public License v2.0 or later (GPL-2.0-or-later)](LICENSE)**, in full compliance with upstream Xournal++ licensing obligations. All upstream copyright notices ([`LICENSE`](LICENSE), [`AUTHORS`](AUTHORS), [`copyright.txt`](copyright.txt)) are preserved verbatim.
