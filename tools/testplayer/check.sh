#!/bin/sh
# Runs Utage against the test player on a real desktop, checks what it sees and takes pictures.
set -e
mkdir -p shots; app=$PWD/dist/Utage.app
build-arm64/utage-testplayer > player.log 2>&1 < /dev/null &
trap 'kill $! 2>/dev/null; pkill -x Utage || true' EXIT
sleep 2
u() { echo "+ $*"; perl -e 'alarm 10; exec @ARGV' "$app/Contents/MacOS/Utage" "$@"; }
shot() { echo "+ picture $1"; perl -e 'alarm 15; exec @ARGV' screencapture -x "shots/$1.png" || echo "no picture"; }
open -g "$app" --args --background; sleep 6
ps -axo rss,command | grep -E "[M]acOS/Utage|[n]owplaying.pl" | cut -c1-90
perl -e 'alarm 10; exec @ARGV' footprint "$(pgrep -x Utage)" | grep phys_footprint: || true
shot desktop
u --show; sleep 1; shot opening; sleep 6; shot player
u --status | grep -v "^+" | tee status.json; echo
python3 - <<'P'
import json
s = json.load(open('status.json'))
assert s['title'] == 'Blinding Lights' and s['playing'] and s['showing'], 'Utage did not follow the player'
assert s['cover'], 'no cover'
P
u --play-pause; sleep 1; u --next; sleep 1; cat player.log
grep -q pause player.log && grep -q next player.log
u --hide; sleep 2; shot closed
u --settings; sleep 4; shot settings
u --quit; sleep 3; ! pgrep -x Utage; ! pgrep -f nowplaying.pl
