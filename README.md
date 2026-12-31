# clipq

A native clipboard history app for KDE Wayland. Search text, browse images and review possible secrets. History stays on this computer in a local SQLite database. The app runs independently of CopyQ, Kol and Desktop Mods.

![clipq showing synthetic clips and an image preview](docs/history.png)

## Install on Kubuntu 26.04 x86-64

Download the [Debian package](https://github.com/DovieW/clipq/releases/latest) and run these commands from the download folder.

```sh
sudo apt install ./clipq_0.1.7_amd64.deb
clipq
```

Opening clipq starts recording, including the current clipboard selection offered by KWin. Where a tray is available, closing the window keeps recording. Use **Pause** or **Quit clipq** in the tray. Installing alone leaves existing shortcuts, recorders and startup settings untouched. Assign a KDE shortcut to `clipq show` to bring back the window. Windows support is planned.

Use `clipq --background` to start recording without showing the picker. Use `clipq activate` to open an already running picker without starting a new recorder. Run `clipq status` for recording and window state as JSON. The command fails when no instance is running. For local image tools, `clipq latest-image > image.bin` reads the newest stored image in its original format. This explicitly exports private data. Use a private destination.

## Find and reuse clips

- Switch between **Clipboard** and **Dictations** with the tabs or Ctrl+Tab. The window remembers its last normal size. On Wayland the compositor controls placement.
- Press **Ctrl+F** to search. Indexed substring search covers the full text stored by clipq, including unloaded results. Search includes manually imported clips. It does not query a live CopyQ archive. One- and two-character queries scan the database. Results load 100 at a time.
- Filter by Text, Image, Link, Files or HTML. Sort by newest or largest. Choose Compact, Standard, Two lines, Three lines or Large preview using the five view buttons. Each tab remembers its view. Drag the divider to adjust the preview width.
- Single-click or use **Up** and **Down** anywhere in the picker and press **Enter** to paste. Down loads the next page at the end of the list. The Copy icon copies without pasting. On Linux automatic paste uses the current session’s private ydotool socket to send Ctrl+V after the picker closes. If unavailable, paste manually.
- Right-click a clip for actions without pasting. Pin clips above other results or assign comma-separated tags. The pin and tag filters beside search combine with type and text filters. Pins and tags belong to clipq, independent of Kol.
- Use **Ctrl+R** to refresh. Select multiple clips with Ctrl or Shift and confirm **Delete** to remove them permanently.

## Privacy and limits

**History is unencrypted and retained indefinitely** under the user's local app data directory (normally `~/.local/share/clipq/clipq/history.sqlite`). The app creates private files and enables SQLite secure deletion for rows and the search index. No age or item count cleanup runs. Keep an eye on disk usage.

**Secret protection is off by default, including on upgrade.** Supported copies can include passwords, codes and tokens, even when marked sensitive. Clips and Kol previews are visible without revealing them. Pause recording before copying sensitive material.

Enable **Protect secrets** in the tray menu to skip recognized sensitive hints and common credential patterns, scan stored text, and mask stronger matches. Detection can miss secrets or flag ordinary text. Images receive no OCR. clipq always ignores its own origin and transient markers.

**Review secrets** or `clipq review` scans saved text on demand. **Rescan** checks again. Search ordinary history for anything the rules missed. Deleting removes the selected clipq records. System clipboards, other recorders, backups, Kol and their retention rules are independent. CopyQ presentation mode does not protect clipq.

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
