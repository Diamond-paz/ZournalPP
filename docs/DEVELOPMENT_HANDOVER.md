# Development Handover — Zournal++

State of 28 December 2026, branch `exp/claude-review`. This document is for the next developer or AI assistant who continues the work. It describes what was changed and why, how the changed parts work, how to build and test, how to undo a change, and what is still open.

The companion project **LaTeX-IDE-Workflow** (LaTeX Workshop PDF Reader) has its own `docs/DEVELOPMENT_HANDOVER.md`. Both programs share the same files, so read both before you change anything about saving.

**Contents:** [Rules](#1-rules-for-further-work) · [Overview](#2-overview-of-the-code) · [Changes](#3-what-was-changed) · [Tablets](#4-two-tablets-pen-pressure-per-tablet) · [Build and test](#5-build-package-test) · [Undo](#6-undoing-a-change) · [Open points](#7-open-points)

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
| Ctrl+Click from the PDF to the `.tex` source | `control/SyncTexClient.*`, `control/EditorLauncher.*` |
| Stylus buttons: actions, timings, profiles | `control/StylusHotkeyManager.*`, `gui/dialog/StylusHotkeysTab.*` |
| Pen and mouse input | `gui/inputdevices/InputContext.*`, `PenInputHandler.*`, `StylusInputHandler.*`, `MouseInputHandler.*` |
| Which tablet a pen belongs to, pressure curve | `gui/inputdevices/PenTablet.*` |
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
| `20ae13a` | With no editor running, Ctrl+Click started VS Code without settings, theme and extensions, because it inherited the `APPDATA` of the portable profile. | `EditorLauncher` starts the editor with the environment that Windows gives the user at logon. It uses the editor that is running (VS Code or Antigravity), else the one used last. A closed port is noticed after 0.3 s instead of 2 s. A running editor has 10 s to answer. |
| `e0f2d5b` | Switching or closing a tab froze the window and showed a white page. | PDF exports have their own thread, and leaving a tab only queues its edits. The visible pages are rendered first. Until they are ready, the last picture of the old tab stays on screen (`XournalView::holdFrame()`). Pages that are not rendered yet have the paper colour of the theme. |
| `c8d83c2` | Holding Button 2 and dragging did not always draw a lasso. A right click by the pen on a title bar opened the system menu. | One state machine for both input paths, `PenInputHandler::handleLassoButton()`. See below. |
| `1d221b5` | The program started slowly. | See the table of start times below. |
| `1712620` | The older of two tablets wrote very unevenly. | See [section 4](#4-two-tablets-pen-pressure-per-tablet). |
| `96c30a4` | On a busy computer the new page can need longer than the old picture was held (0.5 s), and an empty page was shown for a moment. | The limit is 2 s. A pen or mouse press on the page still ends it at once. |

**Button 2.** The Huion driver reports this button as the right button of a *mouse*, while the movement comes from the *pen*, and the order of the events varies. `InputContext::redirectToButtonHolder()` therefore sends all pen events to the device that reported the button for as long as it is held. The lasso starts with the button, or anew where the tip touches down. Lifting the tip or releasing the button finishes it. Releasing the button brings the previous tool back. A press that moves less than 20 pixels is a tap.

**System menu.** `Win32DarkTitlebar.cpp` has a window procedure (`menuGuardWndProc`) that sees every pen message before GTK does. It blocks the menus for 1.5 s after the last pen message.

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

## 4. Two tablets: pen pressure per tablet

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

If the owner still finds the Dial too thin, raise **Thickness** first. If light strokes are too strong, lower **Evenness**.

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

### Tests

The automatic tests for these changes are **not in the repository**. Adding them was proposed, but not decided. The owner has a copy (`claude-native-tests`), with a README. They link the built libraries, start the real program on a hidden Windows desktop with a profile of its own, and send events to it. Last results:

| Test | Subject | Result |
| :--- | :--- | ---: |
| `t` | Saving, conflicts, retries, copies | 29 of 29 |
| `sy` | The two threads for saving and exporting | 22 of 22 |
| `g` | Tabs, dialogs, reloading, closing | 43 of 43 |
| `view` | Zoom and position after a reload | 14 of 14 |
| `tabs` | Freeze and flash on tab switches, also with a 61 MB scan and under load | 12 of 12 |
| `b2` | Button 2, 58 checks; system menu, 6 checks | 64 of 64 |
| `pen` | Tablets, curve, settings, replay of the owner's handwriting | 35 of 35 |
| `au` | Sound is initialised when it is first used | 7 of 7 |

## 6. Undoing a change

Each line was tested in a separate clone: the commands run without conflicts and the result compiles. Rebuild and package afterwards. `git revert` adds a new commit and keeps the history.

| To undo | Command |
| :--- | :--- |
| Longer hold of the old picture | `git revert 96c30a4` |
| Pen pressure per tablet | `git revert 1712620` |
| Faster start | `git revert 1d221b5` |
| Button 2 and system menu | `git revert 1712620 c8d83c2` |
| Tabs without freeze and flash | `git revert 96c30a4 1712620 1d221b5 c8d83c2 e0f2d5b` |
| Editor from a PDF click | `git revert 20ae13a` |
| Position after F5 | `git revert ea65962` |
| Asterisk in the title | `git revert c7c7d49` |
| Lasso right after a tap | `git revert 1712620 c8d83c2 ad34c39` |
| Export of notes on missing pages | `git revert 3dd042f` |
| Layer of the reader | `git revert ece1e4b` |
| Atomic Ctrl+S | `git revert 96c30a4 1712620 1d221b5 c8d83c2 e0f2d5b ea65962 bf655f6` |
| Everything | `git revert c3597b7..HEAD` |

`cc96fc9`, `665f710`, `b7279af` and `bc8f375` build on each other: undo them after `bf655f6`, in this order. To take back only the curve and keep everything else, set **Evenness** to 0 % in the preferences. No code change is needed.

## 7. Open points

### Needs a check with the real device

The tests send events to the program, but they cannot replace the pen.

- How the Dial feels now, and whether the defaults for evenness and thickness are right.
- Button 1 and Button 2 of both pens, on the page and on title bars.
- Recording and playing sound. Only the initialisation was tested.
- The start after a reboot of Windows. Only a start from a folder that Windows had not seen before was measured.
- Ctrl+Click on a PDF while no editor is running. It was tested with real editors, but with throwaway profiles.

### Known, not fixed

- The first time a PDF is opened that Zournal++ has no remembered page for, the page requested by the reader's **Open in Zournal++** button is ignored (`Control::fileLoaded`).
- Closing a tab whose `.xopp` is locked by another program can block the window for up to about 1.3 s.
- After the last tab was closed, the new empty page is drawn twice. The grid lines change their sharpness slightly.

### Ideas

- If tilted strokes of the Dial are still missing, the limit is in the pen. Check whether the Huion driver has a newer version or a setting for the pressure at which contact begins.
- Decide whether the native tests should become part of the repository.
- See [TODO.md](../TODO.md) for the features that are planned.
