# End-to-End Workflow Walkthrough Tutorial

Welcome! This hands-on tutorial walks you through the **entire LaTeX + Stylus PDF Annotation workflow from beginning to end** — from launching **Zournal++** and mastering its stylus/keyboard ergonomics to pairing it seamlessly with **VS Code (`LaTeX-IDE-Workflow`)** and the shared **`.xopp` + `_annotated.pdf`** annotation loop.

> **Time required:** ~15–20 minutes  
> **Prerequisites:** Portable **Zournal++** built or unpacked (Windows) + optional pen tablet (e.g., Huion / Wacom / XP-Pen) and **VS Code** with [LaTeX-IDE-Workflow](https://github.com/Diamond-paz/LaTeX-IDE-Workflow).

---

## Table of Contents

1. [Stage 1 — Launch Zournal++ & Verify Your Isolated Setup](#stage-1--launch-zournal--verify-your-isolated-setup)
2. [Stage 2 — Master the Canvas, Floating Toolbox & Keyboard Flow](#stage-2--master-the-canvas-floating-toolbox--keyboard-flow)
3. [Stage 3 — Navigation, Zoom & Stylus Ergonomics (Okular-Style)](#stage-3--navigation-zoom--stylus-ergonomics-okular-style)
4. [Stage 4 — Dynamic 20-Theme Engine, Drag-and-Drop Slots & PDF Grid](#stage-4--dynamic-20-theme-engine-drag-and-drop-slots--pdf-grid)
5. [Stage 5 — Multi-File Tabs, Drag-and-Drop & Duplicate-Tab Protection](#stage-5--multi-file-tabs-drag-and-drop--duplicate-tab-protection)
6. [Stage 6 — Practice the Shared `.xopp` + `_annotated.pdf` Workflow with VS Code](#stage-6--practice-the-shared-xopp--_annotatedpdf-workflow-with-vs-code)
7. [Stage 7 — Full View Mode & Embedded LaTeX Formulas](#stage-7--full-view-mode--embedded-latex-formulas)
8. [Final Graduation Checklist](#final-graduation-checklist)

---

## Stage 1 — Launch Zournal++ & Verify Your Isolated Setup

Zournal++ runs completely **portably** with its own isolated profile directory (`portable-profile/`), so it never overwrites or conflicts with a stock Xournal++ installation.

### Option A — Launch directly from the repository
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\launch-zournal.ps1
```

### Option B — Register in Windows Start Menu & "Open With" (no admin rights needed)
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\windows-setup\register-zournalpp.ps1
# Add -CreateDesktopShortcut if you also want a Desktop icon
# Run with -Uninstall at any time to remove shortcuts & HKCU registry entries
```

### What to verify on first launch
- **Window chrome:** Pure-black Windows title bar on the main window (and on every dialog like *Preferences* or *Insert LaTeX*).
- **Default layout:** **Floating Toolbox** layout with one button for every brush size **above** the four ink colors on the left sidebar. A dark rectangle marks the size and the color in use.
- **Default canvas:** White graph paper (`#FFFFFF`) ready for scratch math (independent of the Sepia PDF theme).
- **Default tool & ink:** **Hand** tool active on launch (so you never accidentally draw when panning), with **Pen** pre-configured to **adaptive black** (`#000000`) and **Highlighter** pre-configured to **yellow**.
- **Shortcut tooltips:** Hover over any toolbar icon (e.g., Pen, Eraser, Highlighter, Hand, Grid Overlay, Theme Switcher) and verify its tooltip shows both the **tool name and shortcut key**.

---

## Stage 2 — Master the Canvas, Floating Toolbox & Keyboard Flow

Practice this 2-minute drill on the blank graph page (note: blank unsaved notebooks create **zero** files on disk and do not auto-save until you choose to save them):

1. **Switch tools with single keys:**
   - Press **`P`** → selects **Pen** and shifts keyboard focus to the left sidebar.
   - Use **`Up` / `Down`** arrows to pick a brush size or an ink color, then press **`Enter`** (or tap the canvas with your pen) to jump straight back to drawing.
   - Press **`Esc`** at any time while in the left sidebar to return focus to the canvas without changing selections.
2. **Switch colors and sizes by key:** Press **`1`–`4`** for black, red, blue and yellow, or **`C`** for the next color. Press **`B`** for the next brush size, or click one on the left sidebar: it shows every size of the active tool, five dots for the pen, five rings for the eraser and three bars for the highlighter. Hover over one to see its size in millimeters. The large part of a color circle is the color itself, the corner is how the active theme shows it. Click the color that is already selected to change it; **Restore Default** in the picker brings the original back. A color of your own changes with the theme like the original ones.
3. **Highlight, draw shapes & sample colors cleanly:**
   - Press **`L`** → **Highlighter** (defaults to yellow; focuses left sidebar for quick width/color selection). Its three sizes are 2.5, 3 and 3.5 mm.
   - Press **`E`** (quick tap) → **Eraser** (tapping `E` again switches back to your previous drawing tool).
   - Press **`S`** → the selection tool you used last, at first **Select Region**: draw a loop around strokes with a dotted line. The selection closes when you come back to the start, or when you lift the pen. A tap selects the stroke below it. Then move the strokes with your pen or the arrow keys. Press **`S`** again to go back to your tool.
   - The highlighter shows a box as high as its line. For a round cursor, open the menu of the highlighter in the toolbar or **Tools → Highlighter Options**.
   - Hold **`Shift`** while drawing with the pen or highlighter → a straight line.
   - Draw a shape with **Draw Shape** (rectangle, circle, arrow, line, spline) — once finished, Zournal++ automatically reverts to your previous tool! Pressing **`P`** from Draw Shape also returns immediately to freehand Pen.
   - Click the active ink color again to change it: drag in the area for saturation and value, use the hue slider, or type **H / S / V** or a **hex** value. The preview shows the color in the document and in the theme. **Restore Default** brings back the original one.
   - The same dialog opens for every other color. Click **Eyedropper** in it to sample a color from **any monitor on your desktop**.
4. **Practice the Floating Toolbox:** Tap your configured floating-toolbox trigger or switch tools from the top bar — notice how the popup stays open cleanly on Windows without vanishing on cursor entry.

---

## Stage 3 — Navigation, Zoom & Stylus Ergonomics (Okular-Style)

Zournal++ brings smooth **Okular-inspired** navigation to native GTK3/Cairo rendering:

1. **Zero-delay panning, incremental scrolling & horizontal overscroll:**
   - Press **`H`** to lock **Hand** mode, OR while using Pen/Highlighter/Eraser, **hold `Spacebar`** for instant temporary Hand panning (releasing `Spacebar` snaps immediately back to your tool).
   - **Tap `Spacebar`** (`< 220 ms`) to scroll forward slightly like Okular; press **`Backspace`** (or `Shift+Space`) to scroll backward slightly from any tool!
   - Pan past the **left and right page edges** (`50%` horizontal overscroll) so page margins can be centered cleanly while writing.
   - Flick-drag with the Hand tool to experience **VSync kinetic inertial scrolling**.
2. **Smooth continuous drag-zoom:**
   - **Mouse:** Hold the **Middle Mouse Button** and drag up/down to zoom smoothly in/out; release to trigger a crisp full-resolution rerender.
   - **Hold `Z` Eyeglass Zoom:** Hold **`Z`** to activate Eyeglass Zoom (drag left-button/pen tip up/down to zoom) and release to return straight to your previous tool. Even if you hold `Spacebar` to pan while using Eyeglass Zoom, releasing `Spacebar` restores Eyeglass Zoom!
   - **Quick Fit Toggle:** Press **`W`** to toggle between **Fit Width** and **Fit Page**.
   - **Standard Zoom:** `Ctrl++` / `Ctrl+-` or `Ctrl+Mouse Wheel`.
3. **Pen Tablet / Stylus Buttons (e.g., Huion / Wacom — unified with VS Code):**
   - **Stylus Button 1:** Tap to toggle **Eraser** (from a selection tool: back to **Pen**); **hold** for temporary Eraser (supports both native stylus button events and Huion's default `'E'` hold mapping); releasing snaps right back to Pen/Highlighter.
   - **Stylus Button 2:** Tap to switch between the **selection tool you used last** and your tool, exactly like **`S`**; **hold + touch** for immediate **Select Region** with zero stray dot and zero right-click context menu. You can also hold the button before the pen comes near.
   - Both work while the mouse is on another monitor or another program is active: the mouse pointer comes to the page together with the pen.
   - A held button starts to work as soon as the tip touches the page, however lightly. Nothing happens while the pen only hovers.
   - **Zoom with the pen:** With **`Space`** or the **Hand** tool, hold **Button 1** → **Magnifying Glass**; touch the page and drag up/down. **`Space` + Button 2** zooms in the same way.
4. **Dial of a Huion tablet:** Turn it to zoom or scroll smoothly. The button in its middle switches between the modes of the Huion driver; zoom and scroll are the two that Zournal++ uses.
5. **Pen pressure:** **Preferences → Stylus & Hotkeys → Pen Pressure of This Tablet** has three modes. **Simple** has two sliders, thickness and evenness. **Custom Curve** has three points that you can drag. **Bézier Curve** also lets you decide how steep the curve is at each point: drag the handles, hold **`Alt`** to turn only one of them, double-click the curve to add a point, and right-click a point to remove it. Each tablet has its own settings, and each mode keeps its values while you try another one. 100 % is the size of the brush; the switch below the diagram allows lines up to 150 %.

---

## Stage 4 — Dynamic 20-Theme Engine, Drag-and-Drop Slots & PDF Grid

Open any PDF (or drag a sample `.pdf` onto the Zournal++ window) and try the live theme engine:

1. **Cycle your 6 quick themes:** Press **`T`** repeatedly — or click the 6 split-circle swatches on the top toolbar (the active theme displays a crisp blue highlight ring):
   - Slot 0 (Fixed): **Original White**
   - Slots 1–5 (Defaults, lightest → darkest): **Catppuccin Latte**, **Sepia** *(the program always starts with the theme in slot 2)*, **Dracula**, **Catppuccin Mocha**, **Pure B&W Inverted**
2. **Watch everything adapt dynamically:**
   - Notice the PDF page background, text contrast, surround color, and active page border change instantaneously (baked into cached page buffers with zero toolbar flicker).
   - The four ink colors on the left change with the theme, and so do the strokes that are already on the page. Files and exports keep the real colors.
   - Draw with **color 1 (black)** on **Original White**, then switch to **Dracula** or **Catppuccin Mocha** — your black ink automatically adapts to crisp light foreground ink on dark paper, while chromatic strokes remain vivid and highlighters switch to dark-friendly screen blending!
3. **Customize Quick Slots via Drag-and-Drop:**
   - Drag any quick-slot swatch (Slots 1–5) directly onto another slot on the toolbar to **reorder** them.
   - Click the **`▾` More Themes** button next to the swatches to browse all **20 built-in themes** (including **Sky Blue**, Nord, Gruvbox, Tokyo Night, Solarized, Everforest, Rosé Pine, Obsidian, and Warm Graph Cream).
   - Click themes repeatedly inside the menu to preview them live — **the menu stays open** with the active theme highlighted until you click outside! Drag any favorite onto Slots 1–5 to pin it.
   - The **`›`** button next to a theme opens its colors: page, the four inks, window, border and selection. **Restore Defaults** brings the original back.
4. **Toggle the PDF Graph Grid Overlay:**
   - Press **`G`** (or click the **Grid** icon next to the theme switcher) to overlay a crisp 5 mm graph grid directly on top of a PDF for clean alignment when writing math solutions.
   - Click the dropdown arrow beside the grid icon to adjust **PDF Grid Opacity (5%–100%)** live.

---

## Stage 5 — Multi-File Tabs, Drag-and-Drop & Duplicate-Tab Protection

1. **Open multiple documents in one window:**
   - Drag two different `.pdf` or `.xopp` files from Windows Explorer directly onto the Zournal++ window — each opens in its own tab.
   - Press **`Ctrl+T`** to open a fresh blank graph tab alongside your PDFs.
2. **Navigate and manage tabs:**
   - Click the enlarged **`+`** button (or press **`Ctrl+T`**) to open a fresh white graph tab instantly in RAM.
   - **`Ctrl+Tab`** / **`Ctrl+Shift+Tab`** — cycle forward/backward through open tabs.
   - **`Ctrl+W`** (or **Middle-Click** a tab) — close the active tab.
   - **`Ctrl+Shift+T`** — reopen the last closed tab.
   - Closing the whole window while multiple tabs are open prompts an **Okular-style `Confirm Close - Zournal++`** dialog (with a persistent *"Warn me when I attempt to close multiple tabs"* checkbox).
3. **Test Duplicate-Tab Focus:**
   - Drag a PDF that is **already open** in Tab 1 onto the window again (or click **Open in Zournal++** inside VS Code).
   - Instead of opening a conflicting duplicate copy, Zournal++ immediately **focuses the open tab and brings the window to the foreground**.

---

## Stage 6 — Practice the Shared `.xopp` + `_annotated.pdf` Workflow with VS Code

This is the core loop uniting **VS Code (`LaTeX-IDE-Workflow`)** and **Zournal++**:

1. **Compile a LaTeX PDF in VS Code:**
   - Open VS Code (with `LaTeX-IDE-Workflow` installed), press **`Ctrl+Alt+N`**, choose **`Homework(English)-Boxes`** (or open `practice/jacobian_exercise/jacobian_exercise.tex`), and save (`Ctrl+S`) to compile `sample.pdf`.
2. **Open `sample.pdf` directly from VS Code into Zournal++:**
   - In the VS Code **LaTeX Workshop PDF Reader** toolbar, click the **Open in Zournal++** button (or drag `sample.pdf` into Zournal++).
   - Check the folder before drawing: notice **no** `.xopp` or `_annotated.pdf` exists yet.
3. **Make your very first stroke (live hybrid sync):**
   - Switch to **Dracula** or **Sky Blue** so you can verify display-vs-export independence.
   - Press **`P`** and write a short note on Page 1.
   - Immediately check the document folder — **two files appear automatically**:
     - `sample.xopp` *(written immediately in `< 2 ms`; stores lossless editable vector ink shared with VS Code)*
     - `sample_annotated.pdf` *(clean white PDF updated atomically on a background thread after 500 ms idle or on tab switch/close/quit)*
   - Notice `sample.pdf` itself is **never overwritten and never locked** on Windows (PDFs are loaded into RAM), and if VS Code still has `sample.pdf` open, your new stroke appears live on its `<canvas>` overlay without flickering!
   - Conversely, if you draw a quick stroke in VS Code's **LaTeX Workshop PDF Reader**, Zournal++ detects the external `.xopp` update and shows a **`↻ Updated (F5)`** pill (and auto-reloads cleanly when focused and idle, or immediately on **`F5`**).
4. **Jump between the PDF and the `.tex` file:**
   - Put the cursor on a line in the editor and press **`Alt+Enter`**: the viewers that are open show the place, that is Zournal++, the PDF Reader, or both. None of them is opened for it.
   - Hold **`Alt`** and click on the PDF in Zournal++: the editor opens the line and outlines it for a moment.
5. **Verify clean white export:**
   - Open `sample_annotated.pdf` in your browser or VS Code. Even though you wrote while viewing in **Dracula** dark mode, `sample_annotated.pdf` renders with **clean white paper and crisp black/colored ink** — ready to print or submit!
6. **Verify smart re-opening (zero double-baking):**
   - Close the tab in Zournal++.
   - Now drag **`sample.pdf`**, **`sample.xopp`**, or **`sample_annotated.pdf`** back into Zournal++.
   - Zournal++ smart-routes straight to the live editable `sample.pdf` + `sample.xopp` pair so your earlier strokes remain **100% erasable and editable** — and it will never create `sample_annotated_annotated.pdf`!

---

## Stage 7 — Full View Mode & Embedded LaTeX Formulas

1. **Complete distraction-free Full View (`Ctrl+Shift+F`):**
   - Press **`Ctrl+Shift+F`** to fill the screen with the page only: the menu, the toolbars, the tabs and the pages sidebar disappear.
   - All single-key tools (`P`, `E`, `L`, `H`, `B`, `C`, `Space`, `Backspace`, `T`, `G`, `Z`, `1`–`4`) work in Full View. **`X`** shows the pages sidebar for the moment.
   - Press **`Ctrl+Shift+F`** again or **`Esc`** to bring everything back exactly as it was, with the pages sidebar open or closed as before.
   - **`F11`** is the normal full screen: it keeps the toolbar, and the pages sidebar stays open or closed as it was.
2. **Insert crisp LaTeX equations (`Ctrl+Shift+X`):**
   - Press **`Ctrl+Shift+X`** (or click the **`Σ`** toolbar button) to open the dark-themed **Insert LaTeX** dialog (`675 × 415 px` default size with `125 px` live preview).
   - Type `\int_0^\infty e^{-x^2}\,dx = \frac{\sqrt{\pi}}{2}` and click **OK** — it renders with adaptive ink color in dark themes and crisp black on white exports!

---

## Final Graduation Checklist

Once you can complete every item below smoothly, you have mastered the full workflow:

- [ ] Launch Zournal++ portably (`launch-zournal.ps1` or Start Menu) with isolated config and pure-black title bars.
- [ ] Switch `P` / `E` / `L` / `H` / `S` and pick sidebar widths/colors entirely from keyboard + `Enter`/`Esc`.
- [ ] Pan smoothly with **Hold `Spacebar`** and zoom smoothly with **Middle-Drag**, **`Z`**, or **`Space` + Stylus Button 2**.
- [ ] Erase effortlessly with **Stylus Button 1 Hold** and toggle themes with **`T`** + drag-and-drop quick slots.
- [ ] Overlay a PDF graph grid with **`G`** and adjust its opacity live.
- [ ] Open multiple PDFs in tabs, verify duplicate-tab focus, and recover a closed tab with **`Ctrl+Shift+T`**.
- [ ] Annotate a compiled LaTeX PDF and verify atomic **`<doc>.xopp` + clean white `<doc>_annotated.pdf`** generation.
- [ ] Enter and exit distraction-free OS Full View with **`Ctrl+Shift+F`**.
