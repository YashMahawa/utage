#!/bin/sh
# Runs Utage against the test player on a real desktop, checks what it sees and takes pictures.
set -e
mkdir -p shots; app=$PWD/dist/Utage.app; u=$app/Contents/MacOS/Utage
build-arm64/utage-testplayer > player.log & sleep 2
open -g "$app" --args --background; sleep 6
ps -axo rss,command | grep -E "[M]acOS/Utage|[n]owplaying.pl" | cut -c1-90
footprint "$(pgrep -x Utage)" | grep phys_footprint: || true
screencapture -x shots/desktop.png
"$u" --show; sleep 1; screencapture -x shots/opening.png; sleep 6; screencapture -x shots/player.png
"$u" --status | tee status.json; echo
python3 - <<'P'
import json
s = json.load(open('status.json'))
assert s['title'] == 'Blinding Lights' and s['playing'] and s['showing'], 'Utage did not follow the player'
assert s['cover'], 'no cover'
P
"$u" --play-pause; sleep 1; "$u" --next; sleep 1; cat player.log
grep -q pause player.log && grep -q next player.log
"$u" --hide; sleep 2; screencapture -x shots/closed.png
"$u" --settings; sleep 4; screencapture -x shots/settings.png
"$u" --quit; sleep 3; ! pgrep -x Utage; ! pgrep -f nowplaying.pl
