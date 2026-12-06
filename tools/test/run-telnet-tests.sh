#!/bin/sh
# The Telnet tests, each against its own disposable card copy and server.
#
#   tools/test/run-telnet-tests.sh [port-base]
#
# Needs server/build/tinybbs-server built (see AGENTS.md). Nothing here touches sd/ or a
# mounted card: every run gets a copy of the card in a temp folder, because the walk signs up
# accounts and fills the one-liner wall.
set -e
repo=$(dirname "$(dirname "$(cd "$(dirname "$0")" && pwd)")")
base=${1:-12400}
root=$(mktemp -d /tmp/tinybbs-telnet-XXXXXX)
logs="$root"

new_card() {                    # a card the way tools/prepare-sd.ps1 would leave it
  rm -rf "$root/BBS"
  cp -r "$repo/sd/BBS" "$root"
  mkdir -p "$root/BBS/FILES/001_TEST"
  printf 'TinyBBS walk test.\r\nA CP437 box row: \xdb\xdb\xdb and a UTF-8 one: \xe2\x94\x82\xe2\x94\x82\r\n' \
    > "$root/BBS/FILES/001_TEST/README.TXT"
  printf 'walk test file\r\n' > "$root/BBS/FILES/001_TEST/FILE_ID.DIZ"
}

run() {                         # run <name> <telnet-port> <command...>
  name=$1; port=$2; shift 2
  new_card
  "$repo/server/build/tinybbs-server" --root "$root" --web "$repo/shared/web" \
    --http "127.0.0.1:$((port + 1))" --telnet "127.0.0.1:$port" > "$logs/$name.log" 2>&1 &
  server=$!
  sleep 2
  echo "== $name =="
  "$@" || { echo "   (see $logs/$name.log)"; kill $server 2>/dev/null || true; exit 1; }
  kill $server 2>/dev/null || true
  sleep 1
  echo
}

trap 'kill $server 2>/dev/null || true' EXIT INT
cd "$repo"
run "terminal detection" "$base"      python3 tools/test/terminal_check.py 127.0.0.1 "$base"
run "late cursor report" "$((base + 2))" python3 tools/test/keys_check.py $((base + 2))
run "telnet walk, UTF-8 line" "$((base + 4))" python3 tools/test/telnet_walk.py 127.0.0.1 $((base + 4)) --terminal=utf8
run "telnet walk, CP437 line (SyncTERM's default)" "$((base + 6))" python3 tools/test/telnet_walk.py 127.0.0.1 $((base + 6)) --terminal=cp437
run "telnet walk, plain line" "$((base + 8))" python3 tools/test/telnet_walk.py 127.0.0.1 $((base + 8)) --terminal=plain
run "chat bar, 24-row ANSI-BBS screen" "$((base + 10))" python3 tools/test/chat_bar_check.py 127.0.0.1 $((base + 10)) --rows=24
run "chat bar, 25-row UTF-8 screen" "$((base + 12))" python3 tools/test/chat_bar_check.py 127.0.0.1 $((base + 12)) --rows=25 --page=utf8
echo "All Telnet checks passed. Logs: $logs"
