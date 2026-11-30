# port/idiff — `tortoiseidiff` (cross-platform TortoiseIDiff)

A Qt 6 Widgets image diff tool, the replacement for Windows
`TortoiseIDiff.exe` in the cross-platform TortoiseGit port (phase 2, wave A).
It compares two images side-by-side, alpha-blended (with a slider) or in
blink mode, with synchronized zoom/pan and an image info panel.

- C++17, Qt 6 Widgets only, no other dependencies
- Image loading lives in the small headless `ImagePair` model; the widget
  logic is separated in `CompareView`/`MainWindow`
- Formats are whatever the Qt image plugins provide (png/jpg/bmp/webp as
  available on the system); transparency is shown on a checkerboard

## Layout

```
port/idiff/
  CMakeLists.txt              standalone CMake project (cmake -S port/idiff -B build)
  src/imagepair.{h,cpp}       headless model: load 2 images + info (dims/format/size/alpha)
  src/compareview.{h,cpp}     side-by-side / overlay widget: shared zoom+pan,
                              alpha blend slider, blink mode, checkerboard
  src/mainwindow.{h,cpp}      window: mode buttons, alpha slider, info dock
  src/main.cpp               CLI parsing, file-open mode, exit codes, --selftest hook
  tests/tst_imagepair.cpp     model tests with generated images (png/bmp, corrupt, missing)
  tests/tst_widget.cpp        offscreen widget construction + modes + zoom tests
  tests/tst_smoke.cpp         runs the real binary (selftest incl. generated pair, exit codes)
  scripts/wsl-build-and-test.sh   WSL Debian 13 build+test+smoke cycle
```

## Build

```bash
cmake -S port/idiff -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
# optional: run the tests right away
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

Requirements: CMake >= 3.16, a C++17 compiler, Qt 6 Widgets and dev tools
(`qt6-base-dev qt6-base-dev-tools` on Debian/Ubuntu).

Options:

- `TORTOISEIDIFF_BUILD_TESTS` (default `ON`) — build the Qt Test suite.
- `cmake --install build` installs the `tortoiseidiff` binary into `bin/`.

### WSL Debian 13 (the verified local environment)

```bash
MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_Agent8/port/idiff/scripts/wsl-build-and-test.sh
```

The script configures into `~/build/idiff` (override with
`TORTOISEIDIFF_BUILD_DIR`), builds with `-j6` (override with
`TORTOISEIDIFF_BUILD_JOBS`), runs the tests headless
(`QT_QPA_PLATFORM=offscreen`) and smoke-runs the real binary in selftest
mode with a generated PNG pair.

## Usage — launcher contract (ROADMAP-PHASE2.md section 5.3)

```
tortoiseidiff left.png right.png   compare the two images (relative/absolute ok)
tortoiseidiff                      no arguments: pick both images via dialogs
tortoiseidiff left.png             left fixed, right picked via a dialog
```

Bad input (unreadable/corrupt file) shows an error dialog and exits `1`.
User-cancelled pickers exit `0`; usage errors exit `2`.

Internal test hook (not part of the Wave-B launcher contract):
`--selftest [<left> <right>]` — with no files it generates a PNG pair via
QImage, loads them, renders the window offscreen (no event loop, no dialogs)
and prints an info summary (`size=… format=… alpha=… sameSize=…`).
With two files it loads those; one file is a usage error.

Keyboard/mouse: drag to pan, wheel to zoom, `F` fit to window, `B` toggle
blink, `Ctrl+Plus`/`Ctrl+Minus` zoom in/out.

## UI semantics

- **Side-by-side**: left and right image in two panes; zoom and pan are
  applied through one shared transform, so they stay synchronized.
- **Overlay**: both images drawn on top of each other; the alpha slider
  blends between left (100%) and right (0%).
- **Blink**: alternates left/right at full opacity every 400 ms; enabling
  blink switches to overlay (upstream shows blink in the overlapped view),
  switching back to side-by-side stops it.
- **Info panel** (bottom dock): per image path, pixel dimensions, format,
  file size and alpha-channel presence, plus a dimensions-match summary.

## Tests

Everything runs headless (`QT_QPA_PLATFORM=offscreen`), registered with
CTest; all test images are generated at runtime via `QImage` into temp dirs
(hermetic):

- `tst_imagepair` — model: png load with info fields, alpha flag, bmp
  round trip, corrupt file, missing file, loadPair semantics, samePixelSize,
  maxSize union.
- `tst_widget` — real `MainWindow`/`CompareView` offscreen: image loading,
  side-by-side/overlay modes, alpha clamping, blink↔overlay interaction,
  zoom/fit/pan state, info panel on mismatch + failed reload.
- `tst_smoke` — the real binary as a child process: `--selftest` with
  generated pair (exit 0), explicit files (exit 0), missing files (exit 1),
  one file (exit 2), usage errors (exit 2), `--help`/`--version` (exit 0).

## Notes & limitations

- Upstream extras not ported in wave A: fit-width/fit-height buttons,
  vertical layout toggle, image drag&drop of new files, tile mode.
- The comparison is visual only; no pixel-level difference computation yet.
