#!/bin/sh
# Runs Utage against the test player on a real desktop, checks what it sees and takes pictures.
set -e
[ -n "$CI" ] || { echo "This replaces Utage's settings, so it only runs on a build machine (CI=1)"; exit 1; }
mkdir -p shots; app=$PWD/dist/Utage.app
build-arm64/utage-testplayer > player.log 2>&1 < /dev/null &
trap 'kill $! 2>/dev/null; pkill -x Utage || true' EXIT
sleep 2
u() { echo "+ $*"; perl -e 'alarm 60; exec @ARGV' "$app/Contents/MacOS/Utage" "$@"; }
shot() { echo "+ picture $1"; perl -e 'alarm 60; exec @ARGV' screencapture -x "shots/$1.png" || echo "no picture"; }
mkdir -p ~/Library/Application\ Support/Utage; echo '{"keep_ready":5}' > ~/Library/Application\ Support/Utage/settings.json
mem() { echo "$1: $(perl -e 'alarm 10; exec @ARGV' footprint "$(pgrep -x Utage)" 2>/dev/null | grep phys_footprint:)"; }
open -g "$app" --args --background; sleep 6
ps -axo rss,command | grep -E "[M]acOS/Utage|[n]owplaying.pl" | cut -c1-90
mem waiting
shot desktop
u --show; sleep 1; shot opening; sleep 20; shot player
u --status | grep -v "^+" | tee status.json; echo
python3 - <<'P'
import json
s = json.load(open('status.json'))
assert s['title'] == 'Blinding Lights' and s['playing'] and s['showing'], 'Utage did not follow the player'
assert s['cover'], 'no cover'
P
u --play-pause; sleep 1; u --next; sleep 8; cat player.log
grep -q pause player.log && grep -q next player.log
u --hide; sleep 15; shot closed; mem "just closed"; sleep 15; mem released; u --status | grep -q "Blinding Lights"
u --settings; sleep 20; shot settings
u --show; sleep 2; shot over-1; sleep 5; shot over-2; sleep 18; shot over-3; u --hide; sleep 12
u --quit; sleep 12; ! pgrep -x Utage; ! pgrep -f nowplaying.pl
