#!/usr/bin/env bash
set -euo pipefail
bin=$(realpath "${1:-build/clipq}")
root=$(mktemp -d)
trap 'rm -rf -- "$root"' EXIT
export HOME="$root" XDG_RUNTIME_DIR="$root" XDG_CONFIG_HOME="$root/config" XDG_DATA_HOME="$root/data" XDG_CACHE_HOME="$root/cache" XDG_STATE_HOME="$root/state"
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
export QT_QPA_PLATFORM=wayland
/usr/bin/dbus-run-session -- bash -eu -c '
kwin_wayland --virtual --no-lockscreen --no-global-shortcuts --socket clipq-test >"$HOME/kwin.log" 2>&1 &
kwin=$!
trap "kill $kwin 2>/dev/null || true" EXIT
export WAYLAND_DISPLAY=clipq-test
for i in {1..80}; do test ! -S "$HOME/clipq-test" || break; sleep .1; done
test -S "$HOME/clipq-test" || { tail "$HOME/kwin.log"; exit 1; }
if "$1" activate; then exit 1; fi
"$1" --background &
app=$!
sleep 1
kill -0 "$app"
"$1" status | grep -q "\"visible\":false"
"$1" status | grep -q "\"recording\":true"
"$1" status | grep -q "\"protectSecrets\":false"
"$1" --background
if "$1" latest-image >"$HOME/empty"; then exit 1; fi
"$1" activate
sleep .2
"$1" status | grep -q "\"visible\":true"
wl-copy --type text/plain "Example one"
sleep .3
wl-copy --type text/plain "password=example"
sleep .3
wl-copy --type text/plain "Example two"
sleep .3
"$1" review
wl-copy --type image/png < "$2"
sleep .5
"$1" latest-image > "$HOME/result.png"
cmp "$HOME/result.png" "$2"
kill "$app"
wait "$app" || true
' bash "$bin" "$(dirname "$0")/../docs/history.png"
python3 - "$root" <<'PY'
from pathlib import Path
import sqlite3,sys
file,=Path(sys.argv[1]).rglob("history.sqlite")
db=sqlite3.connect(file)
assert db.execute("select body from items where kind='Text' order by id").fetchall()==[("Example one",),("password=example",),("Example two",)]
print("Isolated Wayland capture passed")
PY
