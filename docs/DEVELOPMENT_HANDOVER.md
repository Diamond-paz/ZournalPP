# Development Handover — Zournal++

State of 29 December 2026, branch `exp/claude-review`. This document is for the next developer or AI assistant who continues the work. It describes what was changed and why, how the changed parts work, how to build and test, how to undo a change, and what is still open.

The companion project **LaTeX-IDE-Workflow** (LaTeX Workshop PDF Reader) has its own `docs/DEVELOPMENT_HANDOVER.md`. Both programs share the same files, so read both before you change anything about saving.

**Contents:** [Rules](#1-rules-for-further-work) · [Overview](#2-overview-of-the-code) · [Changes](#3-what-was-changed) · [Tablets](#4-tablets-pen-pressure-and-dial) · [Build and test](#5-build-package-test) · [Undo](#6-undoing-a-change) · [Open points](#7-open-points) · [Merging](#8-merging)

---

## 1. Rules for further work

The owner of the project has set these rules. They still apply.

- Work only on `exp/claude-review`. It starts at `c3597b7`, the tip of `feat/zournal-workflow`. Leave all `feat/` branches alone.
- One fix is one commit, so that each can be undone by itself. Use plain words in commit messages.
- Do not push, merge, force-push, rewrite history or change `git config` without being asked to.
- Do not overwrite or delete `portable-profile/`. It holds the owner's settings and is not tracked.
- Do not edit `docs/screenshots/`.
- Do not change the file association or icon of `.xopp` files. That decision is postponed.
- No personal paths, e-mail addresses or internal abbreviations in tracked files or commit messages. The tools are called **Zournal++**, **LaTeX Workshop PDF Reader** and **Zournal PDF Studio**.

## 2. Overview of the code

Zournal++ is a fork of Xournal++ 1.3.8: C++20, GTK 3, Cairo, Poppler and QPDF, built with MSYS2 (UCRT64) for Windows.

| Area | Files (below `src/core/`) |
| :--- | :--- |
| Tabs, opening, reloading, closing | `control/TabManager.*` |
| Saving `.xopp`, exporting `_annotated.pdf`, conflicts | `control/AnnotatedPdfSync.*`, `control/jobs/SaveJob.*`, `control/xojfile/SaveHandler.*` |
| Alt+Click from the PDF to the `.tex` source, Alt+Enter from the source to the PDF | `control/SyncTexClient.*`, `control/EditorLauncher.*` |
| Themes, their colours, the four ink colours and the user's own | `control/themes/PdfThemeRegistry.*`, `control/themes/InkSlots.*`, `control/themes/CustomInks.*`, `gui/toolbarMenubar/ThemeSwitcherItem.*`, `ColorToolItem.*` |
| Selection tools | `control/tools/Selector.*`, `view/overlays/SelectorView.*` |
| Stylus buttons: actions, timings, profiles | `control/StylusHotkeyManager.*`, `gui/dialog/StylusHotkeysTab.*` |
| Pen and mouse input | `gui/inputdevices/InputContext.*`, `PenInputHandler.*`, `StylusInputHandler.*`, `MouseInputHandler.*`, `HeldContact.*` |
| Which tablet a pen belongs to, pressure curve | `gui/inputdevices/PenTablet.*`, `gui/dialog/PressureCurveEditor.*` |
| Dial of a tablet | `gui/inputdevices/DialControl.*` |
| Cursors | `gui/XournalppCursor.*`; `gui/CanvasCursor.*` for those that are painted on the page |
| Brush size in the toolbar | `gui/toolbarMenubar/BrushSizeItem.*` |
| Full screen, Full View, presentation | `control/Control.cpp` (`setViewFullscreenMode`, `setFullViewMode`, `loadViewMode`) |
| Windows: dark title bar, system menu, pen messages | `gui/Win32DarkTitlebar.*` |
| Page display, keeping the old picture on a tab switch | `gui/XournalView.*`, `gui/PageView.*`, `gui/widgets/XournalWidget.*` |
| Rendering in the background | `control/jobs/Scheduler.*`, `control/jobs/XournalScheduler.*` |
| Start of the program and its timing | `src/exe/Xournalpp.cpp`, `control/XournalMain.cpp`, `src/util/StartupTrace.cpp` |

### How saving works

For `<name>.pdf`, Zournal++ keeps the ink in `<name>.xopp` and exports `<name>_annotated.pdf`. The LaTeX Workshop PDF Reader writes the same two files. These statements must stay true:

1. **Only a file that was loaded may be replaced.** `AnnotatedPdfSync` remembers size, time and content hash of each file it has read or written. If the file on disk is different, the state is `CONFLICT` and nothing is written. A file that Zournal++ never loaded counts as different.
2. **A file is replaced in one step.** Every save, including Ctrl+S, writes a temporary file first, checks the target again and then renames.
3. **Edits stay queued until they are on disk.** After a failed write it tries again after 1, 2, 5 and then every 10 seconds. The tab is marked as unsaved meanwhile.
4. **Nothing is dropped without a copy.** Before a reload or a close would lose edits, they are saved as `<name>.conflict-<date>-<time>.xopp`.
5. **`.xopp` first, PDF second.** There is one thread for `.xopp` files and one for PDF exports. Switching a tab waits for neither. Closing or reloading a tab waits for its `.xopp`. Quitting waits for everything.
6. **The layer named `PDF Reader` belongs to the reader.** Zournal++ does not select it by default.

## 3. What was changed

All commits are on `exp/claude-review`, oldest first. The commit messages contain more detail.

### First batch: no lost ink

| Commit | Problem | Solution |
| :--- | :--- | :--- |
| `ece1e4b` | New strokes ended up in the reader's layer, because the topmost layer was selected. | The topmost layer that does not belong to the reader is selected. |
| `bc8f375` | Saving a PDF document lost background names and the visibility of layers. Attached images were not found again. | The copies of the pages keep these values. Attached images are renamed together with the file. |
| `3dd042f` | After a recompile with fewer pages, notes on the missing pages made the whole PDF export fail. | Such notes are exported on a page without background, and the user is told how many there are. |
| `ad34c39` | A lasso drawn right after a tap was treated as a double tap. | The second press becomes a drag after 12 pixels, or a hold after twice the hold time. |
| `b7279af` | A `.xopp` that the reader had created meanwhile was replaced without a warning. | See statement 1 above. A tab whose file cannot be opened is closed. |
| `665f710` | If a `.xopp` was locked for a moment, the save was given up without a message. | See statement 3 above. |
| `cc96fc9` | F5 replaced changes that could not be saved. | See statement 4 above. |
| `bf655f6` | Ctrl+S renamed the old file first. If writing then failed, the document was missing. | See statement 2 above. If the file has changed, the user can keep both versions, overwrite or cancel. |
| `c7c7d49` | The title showed the asterisk for unsaved changes although everything was saved. | It only stays when saving failed. |

### Second batch: speed and stylus

| Commit | Problem | Solution |
| :--- | :--- | :--- |
| `ea65962` | F5 jumped to the start of the page. The page remembered from an earlier session was applied in an idle callback *after* the position had been restored. | A reload cancels that callback, stops a page that is still gliding, and restores zoom and scroll after the layout. A reload after a LaTeX compile uses the same code. |
| `20ae13a` | With no editor running, Ctrl+Click (now Alt+Click) started VS Code without settings, theme and extensions, because it inherited the `APPDATA` of the portable profile. | `EditorLauncher` starts the editor with the environment that Windows gives the user at logon. It uses the editor that is running (VS Code or Antigravity), else the one used last. A closed port is noticed after 0.3 s instead of 2 s. A running editor has 10 s to answer. |
| `e0f2d5b` | Switching or closing a tab froze the window and showed a white page. | PDF exports have their own thread, and leaving a tab only queues its edits. The visible pages are rendered first. Until they are ready, the last picture of the old tab stays on screen (`XournalView::holdFrame()`). Pages that are not rendered yet have the paper colour of the theme. |
| `c8d83c2` | Holding Button 2 and dragging did not always draw a lasso. A right click by the pen on a title bar opened the system menu. | One state machine for both input paths, `PenInputHandler::handleLassoButton()`. See below. |
| `1d221b5` | The program started slowly. | See the table of start times below. |
| `1712620` | The older of two tablets wrote very unevenly. | See [section 4](#4-tablets-pen-pressure-and-dial). |
| `96c30a4` | On a busy computer the new page can need longer than the old picture was held (0.5 s), and an empty page was shown for a moment. | The limit is 2 s. A pen or mouse press on the page still ends it at once. |

**Button 2** (the start of the lasso has changed since, see the fourth batch). The Huion driver reports this button as the right button of a *mouse*, while the movement comes from the *pen*, and the order of the events varies. `InputContext::redirectToButtonHolder()` therefore sends all pen events to the device that reported the button for as long as it is held. The lasso starts with the button, or anew where the tip touches down. Lifting the tip or releasing the button finishes it. Releasing the button brings the previous tool back. A press that moves less than 20 pixels is a tap.

**System menu.** `Win32DarkTitlebar.cpp` has a window procedure (`menuGuardWndProc`) that sees every pen message before GTK does. It blocks the menus for 1.5 s after the last pen message.

### Third batch: colours, tools, keys, SyncTeX and dial

| Commit | What it does |
| :--- | :--- |
| `6979d55`, `ebadeba` | New pages and blank documents are white graph paper. A saved default with the old cream colour is changed once. Pages that exist keep their colour. |
| `a6e6b59` | The program always starts with the theme in quick slot 2. The theme of the last session is not remembered. |
| `2b26712` | A dark editor opens files in the theme of quick slot 3. See "Dark editor" below. |
| `819b8fd` | Four ink colours that follow the theme. See "Ink colours" below. |
| `450c01e` | Selected strokes, texts being edited and partly erased highlights keep the colours of the theme. Before, they were drawn with the stored colour. |
| `494177f` | The cursor of pen and highlighter has the colour of the next stroke. |
| `1c28c46` | The eraser has a round cursor with its true size at every zoom level, and it erases exactly this area. The old square one is in the menu of the eraser and in Tools > Eraser Options. |
| `40c280c` | The colours of each theme can be edited (`›` in the theme menu) and restored. Original White cannot be changed. |
| `fcf8b8d` | New tool **Draw Select**, since `88db7a9` the outline of **Select Region**. The dotted line closes when it comes back to within 8 pixels of its start (after at least 30 pixels of distance and 120 of length), or when the pen is lifted. A tap selects the stroke below. |
| `e2d7c85` | A line drawn with Shift is as wide as handwriting with the same pressure. With the mouse, the highlighter and the line tool it has the full size of the brush. |
| `94a6687` | Held stylus buttons work with the contact of the tip. See "Stylus buttons" below. |
| `237fecd` | Alt+Click jumps to the source. It was Ctrl+Click. |
| `521fefc` | `B` goes to the next of the five sizes of the active tool. `X` shows the pages sidebar, like F12. Keys without modifier do nothing while something is being typed. |
| `4b13a52` | Esc leaves Full View, the presentation and the full screen, one per press. Anything else that is going on ends first. |
| `37e25da` | A hovering pen brings up the scrollbars only while the page can be moved: Hand, Magnifying Glass, or held Space or Z. |
| `5981ed3` | A pressure curve for each tablet, since `13c8c60` with three points. See [section 4](#4-tablets-pen-pressure-and-dial). |
| `26d984e` | Alt+Enter in the editor shows the line in the open PDF. See "From the editor to the PDF" below. |
| `f386b98`, `7964eca` | Smooth zoom and scrolling with the dial of a tablet. See [section 4](#4-tablets-pen-pressure-and-dial). |
| `10308f5` | The pages sidebar does not depend on the full screen. See "Pages sidebar" below. |

**Ink colours.** A document stores only real colours: black `#000000`, red `#FF0000`, blue `#3333CC`, yellow `#FFFF00`. `InkSlots` replaces them by the colours of the theme at the moment something is drawn on the screen. This is why old and new strokes always match, and why files and exports never contain a theme colour. Never write a replaced colour into the document. Reds, blues and yellows of older palettes and of the LaTeX Workshop PDF Reader count as the same four colours.

**Dark editor.** The editor passes `ZOURNAL_EDITOR_THEME=dark` or `light` when it starts Zournal++. Only an explicit open from the editor uses it, never a reload. If the file is already open and the user has chosen a theme since then, that theme stays. A light editor changes nothing.

**Stylus buttons.** The tool of a held button starts when the tip touches the page, at any pressure, and never while the pen hovers. A button pressed a moment after the tip takes over the stroke that has just begun.

| | Tap | Hold and touch |
| :--- | :--- | :--- |
| Button 1 | Eraser and back. From a selection tool: pen | Eraser. With the Hand tool or Space: Magnifying Glass |
| Button 2 | Selection tool that was used last, and back | Select Region. With Space: zoom |

**From the editor to the PDF.** The command `paz-local.synctexForward` of the editor extension writes one line to the named pipe `\\.\pipe\zournalpp-editor-<Windows user>`: `synctex-forward`, line, column and file, separated by tabs. `SyncTexClient::listenForEditor()` reads it in a thread. `synctex view` then runs for the open tabs whose PDF has SyncTeX data, the active tab first. The tab comes to the front, and the place is shown at 40 % of the height of the window. Zoom and keyboard focus stay. Nothing moves while the pen writes. If several requests come in, only the newest counts. The pipe takes a few milliseconds. Starting the program again to pass a request on took 0.2 to 2.6 seconds. Since `a951b7e` the pipe answers with `shown` or `not-open`, usually after about 0.4 seconds, the time that `synctex` needs. If the search takes longer than 2.5 seconds, it closes the connection without an answer. The editor uses the answer only for a message.

**Pages sidebar.** There is one stored state, `Settings::isSidebarVisible()`, for the window and the full screen (F11). Full View (Ctrl+Shift+F) hides the sidebar and brings the previous state back when it ends. `X` in Full View shows it only for the moment. The presentation has a setting of its own. Use `Control::setShowSidebar()` for what the user chooses and `showSidebarForNow()` for everything temporary. The attribute `showSidebar` of the full screen is still in the settings file, but is not used.

### Fourth batch: held buttons, cursors, own colours

| Commit | Problem | Solution |
| :--- | :--- | :--- |
| `363c29c`, `9f4672c` | Holding Button 2 started a selection at a random place, also while the pen was hovering. | The selection starts where the tip touches. See "Button 2" below. |
| `146ef4b` | With a held button, the eraser, the selection and the Magnifying Glass needed a firm touch. | The contact that the tablet itself reports counts, and short gaps are bridged. See "Light touch" below. |
| `88db7a9` | **Draw Select** and **Select Region** did the same. | Select Region has the dotted outline. Draw Select is gone. Toolbars and stylus buttons that still name it get Select Region. |
| `4ed33a0` | `S` always chose Select Region. | It chooses the selection tool that was used last, like a tap on Button 2. |
| `5eaac4f` | The cursor of a thin pen or highlighter was half a pixel wide. | It has a minimum size: 5 to 9 pixels for the pen, 10 to 18 for the highlighter, larger for each brush size. The lines themselves are as before. |
| `316498b` | The highlighter should have the box cursor of the LaTeX Workshop PDF Reader. | It is the default. The round one is in the menu of the highlighter and in Tools > Highlighter Options (`highlighterCursorStyle`). |
| `f6bddab` | The size buttons mark only three of the five brush sizes. | New toolbar item `BRUSH_SIZE` at the top of the left bar: a picture of the brush and its size in millimeters. It follows the tool and `B`. A click goes to the next size. |
| `f80e7c8` | An ink colour that the user had changed did not follow the theme. | See "Own ink colours" below. |
| `13c8c60` | The standard pressure curve ended two thirds up in the diagram. It had more points than needed. | See "Why the curve ended two thirds up" in [section 4](#4-tablets-pen-pressure-and-dial). |
| `a951b7e` | The editor could not know whether Zournal++ shows a document. | The pipe gives an answer. See "From the editor to the PDF" above. |

**Button 2.** The driver reports the button as a click of the *mouse*, at the place where the mouse was left, because the pen does not move the mouse. The click is now moved to the pen, and the selection waits for the tip. If the button was already held when the pen came near, the click arrives before the first event of the pen. Such a press belongs to nothing until either the pen is seen or the mouse has moved by 4 pixels. The right button of a real mouse draws at once, as before.

**Light touch.** Zournal++ has no pressure threshold. The limit is below it:

| Dial Q620M: five or six light lines each time | Raw reports of the tablet with the pen near and the button held | Contacts among them |
| :--- | ---: | :--- |
| Button 1 held | 1098 | 1, of 68 ms, pressure 180 to 539 of 8191 |
| Button 2 held | 558 | None |
| No button, for comparison | 925 | 5, of 64 to 416 ms, pressure up to 3292 |

The driver passes a contact on only above about 230 of 8191 levels. While a button is held, Zournal++ now reads the reports of the tablet, which show a contact earlier (only tablets with a dial, because only their reports are known), and ignores gaps of less than 60 ms (all tablets). It cannot do more: **while a button was held, the tablet itself reported these light strokes as hovering, with a pressure of 0.** Such a stroke looks like hovering to every program. The recording does not tell whether the pen needs more force with a pressed button or the strokes were lighter because of the grip. Firmer pressure is needed there, or a setting in the driver of the tablet. A pen that hovers must never erase, so this limit was not worked around.

**Own ink colours.** A document stores one colour for each colour that the user has chosen, and this never changes. `CustomInks` remembers for it the slot, the colour that was chosen and the theme it was chosen in (`zournalCustomInks` in `settings.xml`). In that theme it looks exactly as chosen. For other themes `carryInk()` keeps the hue (OKLCH) and takes lightness and strength from the inks of that theme, so that it stays readable. A colour chosen for black changes sides between light and dark pages, like black does. Print, export and Original White show the stored colour. Changing a slot does not recolour what is already on the page, and earlier colours keep following the theme. On another computer without these settings, such strokes have their stored colour in every theme.

### Measurements

Medians, measured on the owner's computer.

| Tab switch | Before | After |
| :--- | ---: | ---: |
| Window blocked, PDF with 200 pages | 375 ms | 50 ms |
| New page visible | 605 ms | 145 ms |
| Window blocked while a 61 MB scan is being exported | 2350 ms | 50 ms |
| White part of the picture during the switch | 96 % | 0 % |

| Start of the program | Before | After |
| :--- | ---: | ---: |
| Document visible, no file | 1.49 s | 0.74 s |
| Document visible, PDF with 200 pages | 1.74 s | 0.65 s |
| Window visible, first start of a new package | 3.58 s | 0.69 s |

Where the start time went (without a file, in ms):

| Phase | Before | After | Reason |
| :--- | ---: | ---: | :--- |
| Profile and console | 80 | 1 | The helper process for the hidden console is now started in a thread. |
| GTK and single instance check | 106 | 117 | |
| Settings, theme and tools | 309 | 8 | PortAudio queried every sound device. This now happens when sound is used for the first time, which then takes about 0.3 s. |
| Main window | 70 | 70 | |
| Actions, sidebar and search | 404 | 44 | GTK loaded 33 cursor files and then replaced 22 of them by Windows cursors. `package-portable.sh` no longer packages those 22. |
| Toolbars and menus | 59 | 62 | |
| Window shown | 221 | 215 | |
| Document opened, first pictures | 176 | 175 | |

`launch-zournal.ps1` adds about 170 ms for PowerShell itself. The Start Menu shortcut starts the program directly. The dark title bar and the font cache cost almost nothing.

### Changed behaviour the user may notice

- A right click on a title bar within 1.5 s after using the pen does nothing. The mouse works as before.
- Dragging an existing selection with Button 2 copies it, as in Xournal++.
- The first use of sound takes about 0.3 s.
- A failed or blocked save is now reported.
- `Ctrl+Click` on a PDF no longer jumps to the source; `Alt+Click` does.
- The colour bar has 4 colours instead of 11. The keys `5` to `0` have no function any more.
- The setting "Show Sidebar" for the full screen is gone.
- Draw Select is gone; Select Region does the same.
- Changing an ink colour changes it for the theme that is active, and the other themes get a fitting one.
- `Alt+Enter` in the editor does not open a viewer any more.
- Zoom steps of `Ctrl` with `+`/`-` on a keyboard and of the mouse wheel are as before. Only the dial is smooth.

## 4. Tablets: pen pressure and dial

The owner uses a **Huion Inspiroy Dial Q620M** (2019) and a newer **Huion Inspiroy Frego**. The Dial wrote too thinly and unevenly, was sensitive to tilt and seemed to miss strokes. The Frego had to stay exactly as it was.

### What the measurements showed

Both pens were recorded while the owner wrote with them. Pressure is given as a part of the full range.

| | Dial Q620M | Frego |
| :--- | ---: | ---: |
| Pressure levels | 8192 | 16384 |
| Reports per second | 250 | about 160 |
| Pressure while writing, 10 / 50 / 90 % of the reports | 0.08 / 0.29 / 0.53 | 0.15 / 0.35 / 0.44 |
| Mean pressure of a stroke, 10 / 50 / 90 % of the strokes | 0.13 / 0.27 / 0.43 | 0.26 / 0.32 / 0.36 |
| Strongest strokes compared with the weakest (90 % / 10 %) | 3.3 times | 1.35 times |
| Strokes that never exceed a pressure of 0.2 | 25 of 167 | 2 of 201 |
| Reports tilt | yes | no |

- **No points are lost** between the tablet and the program. GTK delivers every report.
- **The path of the line is not rougher** than the Frego's, so it is not smoothed.
- **Most "missing" strokes were there, but nearly invisible.** The width is pressure × pen width. At a pressure of 0.05 a 1.41 pt pen draws a line of 0.07 pt.
- **Tilt does not lower the pressure, but it ends the contact.** With growing tilt the Dial reports contact less and less often: 60 % of the time at 6–12°, 14 % at 18–20°, 5 % at 26–28°, never above 28°. During this time it reports a pressure of 0. **No software can restore such a stroke.**
- **Smoothing the pressure over time did not help.** It made the start of each stroke slower and thinner.

### How it works

1. The Huion driver passes both pens on under the same name, so GTK cannot tell them apart. Windows can: each pen has its own device. `menuGuardWndProc` notes the source device and time of each pen message (`recordPenTablet()`).
2. `InputContext::handle()` looks up the tablet by the time of the event (`getPenTabletAt()`), so it is right even if the other pen reports in between.
3. `identifyPenTablet()` derives a lasting id from the device path and the number of pressure levels: `huion-8192`, `huion-16384`, or `pen-<vendor>-<product>-<levels>` for others. The id is the same with and without the driver.
4. At the start of a stroke, `PenInputHandler` gets the settings of this tablet. `PenPressure::apply()` changes the pressure in `filterPressure()`, before the global minimum pressure and multiplier.
5. The curve (`EVEN_PRESSURE` in `PenTablet.cpp`) maps each pressure of the older pen to the one the newer pen reports equally often. It depends only on the current pressure, so there is no delay.

Only `huion-8192` uses the curve by default. For every other pen the pressure is passed through unchanged, bit for bit. The driver seems to have one device for each number of pressure levels, not for each model. Another Huion pen with 8192 levels would then get the curve too.

| Result for the recorded strokes | Dial before | Dial after | Frego |
| :--- | ---: | ---: | ---: |
| Strongest compared with weakest strokes | 3.3 times | 1.6 times | 1.35 times |
| Strokes that are barely visible | 25 | 1 | 2 |

### Settings

**Preferences → Stylus & Hotkeys → Pen Pressure of This Tablet** shows the tablet whose pen was used last. **Evenness** (0–100 %) mixes the raw pressure with the curve. **Thickness** (50–200 %) scales the result. Changes apply from the next stroke. They are stored in `zournal-stylus-profiles.ini` in the group `[Tablet:<id>]`, and only if they differ from the default.

**Mode** chooses between these two sliders (Simple) and a **Custom Curve**. Only the selected mode is applied, and the values of the other one are kept.

| Custom Curve | |
| :--- | :--- |
| Points | 3, each with a pen pressure and a line width |
| Default | (0, 0), (50, 50), (100, 100), in percent |
| First and last point | Pen pressure fixed at 0 and 100 %. Only the width can be changed. |
| The point between | Can be moved in both directions, at least 2 % from the others |
| Line width | 0 to 100 % of the brush. Up to 150 % with the switch **Allow lines thicker than the brush** |
| Curves with five points from earlier versions | The ends stay, and of the other three the point that changes the curve least |
| Between the points | Monotone cubic curve: it never overshoots a point |
| Keys in the file | `mode` and `curve` |

The points are moved with the pen, the mouse or the arrow keys. A marker shows the current pressure of the pen. **Reset This Tablet** resets the selected mode only.

**Why the curve ended two thirds up.** The result of the curve is a factor for the line width, and 100 % is the size of the brush. The diagram went up to 150 %, the largest factor that is allowed, but had no numbers. The standard curve ends at 100 %, which is 100 / 150 of the height. The space above was real: it was for lines up to 1.5 times as wide as the brush. Nothing was cut off, and full pressure gave the full size of the brush. The diagram now ends at 100 % and has numbers and titles on both axes. The space above only appears with the switch, or if the curve needs it.

If the owner still finds the Dial too thin, raise **Thickness** first. If light strokes are too strong, lower **Evenness**.

### The dial

The Dial Q620M (USB `256C:006D`) has a dial with a button in its middle. The driver turns each click into a key or a wheel step, and the button switches between its modes:

| Mode of the driver | What it sends for each click | Zournal++ |
| :--- | :--- | :--- |
| Zoom | `Ctrl` with `=` or `-` | Smooth zoom around the pointer, 5 % for each click. A full turn is about 3 times |
| Scroll | One step of the mouse wheel | Smooth scrolling, 6.5 % of the window for each click, up to 3 times as far when the dial is turned fast |
| Brush size | `]` or `[` | No function |
| Off | Nothing | — |

- **How the dial is recognised.** The tablet itself sends a report 1 to 10 ms before the driver does: usage page `FF00`, usage `01`, 12 bytes, `08 F1 01 01 00 01` for a click to the right and `…02` to the left. Zournal++ reads it through Raw Input. Only a key or wheel step that follows such a report within 40 ms is taken for the dial. A keyboard and a mouse work as before.
- **When it is active.** Reports are requested only while the window is in front and a Huion tablet with a dial (usage page `01`, usage `0E`) is connected.
- **How it moves.** `DialGlide` adds up the clicks and follows them with two low-pass filters of 55 ms each. Clicks arrive every 200 to 600 ms when turned slowly and every 30 to 60 ms when turned fast, and become one even movement.
- **When it does nothing.** While the pen writes and in the presentation.
- Direction, mode and sensitivity are settings of the Huion driver. They were read, but not changed.
- The numbers are constants at the top of `DialControl.cpp`: `GLIDE_SECONDS`, `ZOOM_PER_CLICK`, `WINDOWS_PER_CLICK` and `MAX_ACCELERATION`.

## 5. Build, package, test

```powershell
# In the repository. Close Zournal++ first, because the script replaces build/dist completely.
$env:MSYSTEM = 'UCRT64'; $env:CHERE_INVOKING = '1'
& "C:\msys64\usr\bin\bash.exe" -lc 'cmake build && cmake --build build -j && bash windows-setup/package-portable.sh build'
```

- `cmake build` is needed when source files were added or removed, because the file list is collected with a wildcard. It also updates the commit in the version number.
- **`package-portable.sh` deletes its target folder first.** The target is always `<build folder>/dist`. Do not change the target through a command line with quoted paths that contain spaces: PowerShell can drop the quotes, and the script then works on a different folder.
- The version can end in `-dirty` although nothing was changed, because the Git of MSYS2 and Git for Windows treat line endings differently.
- After an update, close and reopen Zournal++. A running instance keeps using the old program, and opening a file only hands it over to that instance.

### Measuring the start

```powershell
$env:ZOURNAL_STARTUP_TRACE = "$env:TEMP\start.txt"; .\launch-zournal.ps1; Get-Content $env:ZOURNAL_STARTUP_TRACE
```

Each phase adds one line with the time since the process was created and the time since the previous phase. Add phases with `zournal::startup::mark("…")`.

### Finding out what a tablet reports

Set the environment variable `ZOURNAL_PEN_TRACE` to the name of a file before starting Zournal++. Every event of pens and mice is then written to it, one line each: time, kind, device, position, pressure and buttons. This shows whether a contact was not reported or not used. The file contains everything that is drawn, so delete it afterwards.

### Tests

The automatic tests for these changes are **not in the repository**. Adding them was proposed, but not decided. The owner has a copy (`claude-native-tests`), with a README. They link the built libraries, start the real program on a hidden Windows desktop with a profile of its own, and send events to it. Last results:

| Test | Subject | Result |
| :--- | :--- | ---: |
| `t` | Saving, conflicts, retries, copies | 29 of 29 |
| `sy` | The two threads for saving and exporting | 22 of 22 |
| `g` | Tabs, dialogs, reloading, closing | 43 of 43 |
| `view` | Zoom and position after a reload | 14 of 14 |
| `tabs` | Freeze and flash on tab switches, also with a 61 MB scan and under load | 12 of 12 |
| `b2` | Button 2, 59 checks; system menu, 6 checks | 65 of 65 |
| `pen` | Tablets, curve, settings, replay of the owner's handwriting | 35 of 35 |
| `au` | Sound is initialised when it is first used | 7 of 7 |
| `ni` | Third and fourth batch, 25 sections, see below | 592 of 592 |

Sections of `ni`: start theme 2, paper 4, dark editor 4, ink colours 23, own ink colours 18, colours in a selection 8, pen cursor 4, highlighter box 15, eraser 16, brush size 6, theme colours 20, Select Region 17, buttons 40, Button 2 26, contact 41, light contact with a held button 34, keys 21, Shift lines 14, Esc 18, pages sidebar 140, Alt+Click 15, scrollbars 21, pressure curve 37, Alt+Enter 20, dial 28. Start them with `ni-all.sh`. The section for the dial measures time and needs a computer that is not busy.

## 6. Undoing a change

`git revert` adds a new commit and keeps the history. Several commits in one line belong together, because later ones build on the first. Rebuild and package afterwards. Each line was tested in a separate clone: the commands run without conflicts. All commands for the third and fourth batch and for the editor from a PDF click were also compiled without errors.

### Fourth batch

| To undo | Command |
| :--- | :--- |
| Answer to the editor | `git revert a951b7e` |
| Three points and the new pressure diagram | `git revert 13c8c60` |
| Own ink colours follow the theme | `git revert f80e7c8` |
| Brush size in the toolbar | `git revert f6bddab` |
| Box cursor of the highlighter | `git revert 316498b` |
| Larger cursors for thin lines | `git revert 316498b 5eaac4f` |
| `S` keeps the selection tool | `git revert 4ed33a0` |
| Draw Select merged into Select Region | `git revert f6bddab 88db7a9` |
| Light touch with a held button | `git revert 316498b 146ef4b` |
| Button 2 held before the pen comes near | `git revert 9f4672c` |
| Button 2 selects where the tip touches | `git revert 316498b 146ef4b 9f4672c 363c29c` |

### Third batch

| To undo | Command |
| :--- | :--- |
| Pages sidebar independent of the full screen | `git revert 10308f5` |
| Dial on a busy computer | `git revert 7964eca` |
| Dial | `git revert 316498b 146ef4b 9f4672c 363c29c 7964eca f386b98` |
| Alt+Enter from the editor | `git revert a951b7e 26d984e` |
| Pressure curve | `git revert 13c8c60 f6bddab 316498b 5981ed3` |
| Scrollbars while hovering | `git revert 37e25da` |
| Esc leaves the full screen | `git revert 4b13a52` |
| Keys `B` and `X` | `git revert f6bddab 37e25da 4b13a52 521fefc` |
| Alt+Click | `git revert 237fecd` |
| Held buttons with contact | `git revert a951b7e 13c8c60 f6bddab 316498b 4ed33a0 88db7a9 146ef4b 9f4672c 363c29c 7964eca f386b98 26d984e 37e25da 4b13a52 237fecd 94a6687` |
| Shift lines | `git revert e2d7c85` |
| Dotted outline of the selection | `git revert a951b7e 13c8c60 f6bddab 316498b 4ed33a0 88db7a9 146ef4b 9f4672c 363c29c 7964eca f386b98 26d984e 37e25da 4b13a52 237fecd 94a6687 fcf8b8d` |
| Editing theme colours | `git revert f80e7c8 f6bddab 88db7a9 37e25da 4b13a52 40c280c` |
| Round eraser cursor | `git revert a951b7e 13c8c60 f80e7c8 f6bddab 316498b 4ed33a0 88db7a9 146ef4b 9f4672c 363c29c 7964eca f386b98 26d984e 37e25da 4b13a52 237fecd 94a6687 1c28c46` |
| Cursor in the colour of the pen | `git revert a951b7e 13c8c60 f80e7c8 f6bddab 316498b 5eaac4f 4ed33a0 88db7a9 146ef4b 9f4672c 363c29c 7964eca f386b98 26d984e 37e25da 4b13a52 237fecd 94a6687 494177f` |
| Theme colours in a selection | `git revert 450c01e` |
| White paper | `git revert -X ours ebadeba 6979d55` |
| Four ink colours | `git revert a951b7e 13c8c60 f80e7c8 f6bddab 316498b 5eaac4f 4ed33a0 88db7a9 146ef4b 9f4672c 363c29c 7964eca f386b98 26d984e 37e25da 4b13a52 521fefc 237fecd 94a6687 fcf8b8d 40c280c 494177f 450c01e 819b8fd` |
| Dark editor | the same, followed by `2b26712` |
| Start in quick slot 2 | the same, followed by `2b26712 a6e6b59` |

For the white paper, `-X ours` keeps the newer wording of `README.md` and the tutorial, where the texts overlap; the code is taken back completely. Correct the two mentions of white paper there by hand.

Many of these need no code change: the round highlighter cursor, the square eraser cursor, the pressure curve (mode **Simple**), the toolbar and the actions of the stylus buttons are settings.

### First and second batch

| To undo | Command |
| :--- | :--- |
| Longer hold of the old picture | `git revert 96c30a4` |
| Editor from a PDF click | `git revert a951b7e 26d984e 20ae13a` |
| Position after F5 | `git revert ea65962` |
| Asterisk in the title | `git revert c7c7d49` |
| Export of notes on missing pages | `git revert 3dd042f` |
| Layer of the reader | `git revert ece1e4b` |
| Everything after the second batch | `git revert d318a68..exp/claude-review` |
| Everything | `git revert c3597b7..exp/claude-review` |

Later work builds on the other commits. To undo one of them, undo everything after the second batch first. After that, these commands run without conflicts:

| To undo | Command |
| :--- | :--- |
| Pen pressure per tablet | `git revert 1712620` |
| Faster start | `git revert 1d221b5` |
| Button 2 and system menu | `git revert 1712620 c8d83c2` |
| Tabs without freeze and flash | `git revert 96c30a4 1712620 1d221b5 c8d83c2 e0f2d5b` |
| Lasso right after a tap | `git revert 1712620 c8d83c2 ad34c39` |
| Atomic Ctrl+S | `git revert 96c30a4 1712620 1d221b5 c8d83c2 e0f2d5b ea65962 bf655f6` |

`cc96fc9`, `665f710`, `b7279af` and `bc8f375` build on each other: undo them after `bf655f6`, in this order. To take back only the pressure curve of the older pen, set **Evenness** to 0 % in the preferences.

## 7. Open points

### Needs a check with the real device

The tests send events to the program, but they cannot replace the pen.

- How the Dial feels now, and whether the defaults for evenness and thickness are right.
- Button 1 and Button 2 of both pens, on the page and on title bars.
- Recording and playing sound. Only the initialisation was tested.
- The start after a reboot of Windows. Only a start from a folder that Windows had not seen before was measured.
- The dial: zoom and scrolling in the two modes of the driver. The tests replay recorded reports, but they cannot turn the real dial.
- **Holding Button 1 and Button 2 with both tablets.** Dial: a light touch was tested with recorded reports. Frego: no recording with a held button exists, and its reports are not read, so only the bridging of gaps applies there.
- Button 2 held before the pen comes near, and the mouse left over a toolbar or another window.
- The box cursor and the larger cursors on the screens of the owner, and the feel of the pressure curve.
- Alt+Enter with the installed Zournal++. It was tested with both editors and with Zournal++, but not with all three together.
- Alt+Click on a PDF while no editor is running. It was tested with real editors, but with throwaway profiles.

### Known, not fixed

- The first time a PDF is opened that Zournal++ has no remembered page for, the page requested by the reader's **Open in Zournal++** button is ignored (`Control::fileLoaded`).
- Closing a tab whose `.xopp` is locked by another program can block the window for up to about 1.3 s.
- After the last tab was closed, the new empty page is drawn twice. The grid lines change their sharpness slightly.

### Ideas

- Held buttons could optionally also work while the pen hovers, for those who cannot press harder. This was not built, because the eraser would then also erase without contact.
- The brush size mode of the dial sends `]` and `[`. Zournal++ could use them for the brush size.
- If tilted strokes of the Dial are still missing, the limit is in the pen. Check whether the Huion driver has a newer version or a setting for the pressure at which contact begins.
- Decide whether the native tests should become part of the repository.
- See [TODO.md](../TODO.md) for the features that are planned.

## 8. Merging

State on the evening of 29 December 2026:

- Everything on `exp/claude-review` is tested and complete. Nothing in this folder is uncommitted.
- **This repository has no branch `main`.** The default branch on GitHub is `feat/zournal-workflow`. `exp/claude-review` starts at its tip `c3597b7`, so it can be fast-forwarded: `git switch feat/zournal-workflow`, then `git merge --ff-only exp/claude-review`. The branch `master` on GitHub belongs to the original Xournal++ and is not the target.
- `portable-profile/` and `build/` are ignored and must stay out of every commit.
- Merge the companion project as well, because the answer to Alt+Enter needs both sides. Older versions still work together, but without the message. Its handover has a section of its own about merging.
- No new package is needed after a fast-forward: `build/dist` was packaged from `a951b7e`, the last commit that changes code.
