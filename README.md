# clipq

A native clipboard history app for KDE Wayland. Search text, browse images and review possible secrets. History stays on this computer in a local SQLite database. The app runs independently of CopyQ, Kol and Desktop Mods.

![clipq showing synthetic clips and an image preview](docs/history.png)

## Install on Kubuntu 26.04 x86-64

Download the [Debian package](https://github.com/DovieW/clipq/releases/latest) and run these commands from the download folder.

```sh
sudo apt install ./clipq_0.1.4_amd64.deb
clipq
```

Opening clipq starts recording, including the current clipboard selection offered by KWin. Where a tray is available, closing the window keeps recording. Use **Pause** or **Quit clipq** in the tray. Installing alone leaves existing shortcuts, recorders and startup settings untouched. Assign a KDE shortcut to `clipq show` to bring back the window. Windows support is planned.

Use `clipq --background` to start recording without showing the picker. Run `clipq status` for recording and window state as JSON. The command fails when no instance is running. For local image tools, `clipq latest-image > image.bin` reads the newest stored image in its original format. This explicitly exports private data. Use a private destination.

## Find and reuse clips

- Press **Ctrl+F** to search. Indexed substring search covers the full stored text. One- and two-character queries scan the database. Results load 100 at a time.
- Filter by Text, Image, Link, Files or HTML. Sort by newest or largest. Drag **Row size** or the divider to adjust previews.
- Use the arrow keys, then **Enter** or double-click to copy. Paste in the destination with **Ctrl+V**. There is no editor or simulated keyboard input.
- Use **Ctrl+R** to refresh. Select multiple clips with Ctrl or Shift and confirm **Delete** to remove them permanently.

## Privacy and limits

**History is unencrypted and retained indefinitely** under the user's local app data directory (normally `~/.local/share/clipq/clipq/history.sqlite`). The app creates private files and enables SQLite secure deletion for rows and the search index. No age or item count cleanup runs. Keep an eye on disk usage.

The recorder skips recognized password-manager hints, transient markers, private keys, common credential and token patterns, and some code-like numbers before saving. This is heuristic. It can skip ordinary text and miss actual secrets. Images receive no OCR. Pause before copying sensitive material.

Ordinary history shows image thumbnails and text, including low-confidence review suggestions. Image dimensions are excluded from text checks. Stronger matches found during a rescan still require an explicit reveal.

**Review secrets** or `clipq review` shows possible matches behind a reveal button. **Rescan** checks stored text again. Search ordinary history for anything the rules missed. Deleting removes the selected clipq records. System clipboards, other recorders, backups, Kol and their retention rules are independent. CopyQ presentation mode does not protect clipq.

The Wayland recorder uses ext-data-control-v1. It saves one supported representation per copy, preferring an image, then URI references, then plain text, then HTML. Files are references. Adjacent identical copies are coalesced. Each transfer has a 256 MiB safety limit and 30-second timeout. Image decoding depends on Qt plugins and allocation limits. Text previews show up to 200,000 characters. There is no automatic import from other clipboard managers.

## Optional integrations

- **Dictations** appears when Kol is installed in the user's local bin directory or a standard system bin directory. Opening it runs `kol history list --json` in pages of 50. Search filters loaded previews locally. Selecting a row calls `kol history show ID --json`. Manage originals in Kol. Browsing does not import transcripts. Explicit copies use the system clipboard with a transient marker. Other managers may still record them.
- **Desktop Mods** can open the app with `mods clipboard history`. The local control socket accepts show, review and status requests. It returns no clipboard data.
- Publishers can include the MIME type `application/x-clipq-transient` alongside temporary data to skip capture.

## Build and verify

Requires a C++20 compiler, CMake, Qt 6 Widgets, Network, SQL with SQLite FTS5 and secure-delete support (SQLite 3.42+), Wayland development files and the ext-data-control-v1 protocol XML.

```sh
sudo apt install build-essential cmake pkg-config qt6-base-dev qt6-wayland libqt6sql6-sqlite libwayland-dev wayland-protocols
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
QT_QPA_PLATFORM=offscreen CLIPQ_STRESS_TEST=1 build/clipq --self-test
cmake --install build --prefix "$HOME/.local"
(cd build && cpack -G DEB)
```

Use `tests/wayland.sh` with KWin, wl-clipboard, Python 3 and dbus-run-session for an isolated compositor test. Configure with `-DCLIPQ_TEST_KOL=ON` for a local Kol test with a synthetic library. The recorder is in wayland.cpp, the history and detection rules in store.cpp, the optional Kol reader in dictations.h and the Qt Widgets interface in main.cpp.
