#!/usr/bin/env bash
set -euo pipefail
kol=$(command -v kol)
root=$(mktemp -d)
trap 'rm -rf -- "$root"' EXIT
export HOME="$root" KOL_HOME="$root/kol" XDG_CONFIG_HOME="$root/config" XDG_DATA_HOME="$root/data" XDG_RUNTIME_DIR="$root" QT_QPA_PLATFORM=offscreen
mkdir -p "$KOL_HOME" "$HOME/.local/bin"
ln -s "$kol" "$HOME/.local/bin/kol"
python3 - <<'PY'
import sqlite3, os, time
db=sqlite3.connect(os.environ["KOL_HOME"]+"/dictations.sqlite3")
db.execute("CREATE TABLE dictations(id TEXT,created INTEGER,status TEXT,model TEXT,provider TEXT,bytes INTEGER,error TEXT,keepAudio INTEGER,keepText INTEGER,raw TEXT,cleaned TEXT,edited TEXT,request TEXT)")
db.execute("INSERT INTO dictations VALUES(?,?,'completed','demo','local',0,'',0,1,'Sample dictation about the spare key',NULL,NULL,'{}')",("abcdef1234567890abcdef1234567890",int(time.time()*1000)))
db.commit()
PY
"$kol" history list --limit 50 --offset 0 --json | python3 -c 'import json,sys; assert json.load(sys.stdin)["data"][0]["preview"]=="Sample dictation about the spare key"'
"$kol" history show abcdef1234567890abcdef1234567890 --json | python3 -c 'import json,sys; assert json.load(sys.stdin)["data"]["text"]=="Sample dictation about the spare key"'
"$1"
