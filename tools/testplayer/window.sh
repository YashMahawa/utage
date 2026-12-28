#!/bin/sh
# Opens the installed Linux build on a real Wayland desktop without a screen, and then ends that desktop.
# Needs sway and a software OpenGL driver. The desktop has to be a recent one: older ones never send the
# events that a build with an outdated xdg-shell cannot read.
u=${1:-$HOME/.local/bin/utage}
XDG_RUNTIME_DIR=$(mktemp -d); export XDG_RUNTIME_DIR; chmod 700 "$XDG_RUNTIME_DIR"
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK; log=$XDG_RUNTIME_DIR/log; pid=; desk=
fail() { echo "window test: $1"; for f in sway log; do echo "-- $f"; tail -n 15 "$XDG_RUNTIME_DIR/$f"; done; kill -9 $pid $desk 2>/dev/null; exit 1; }
until_true() { i=0; until eval "$1"; do i=$((i+1)); [ $i -lt 60 ] || return 1; sleep 0.25; done; }
says() { timeout 5 "$u" --status 2>/dev/null | grep -Eq "$1"; }
ended() { ! kill -0 "$pid" 2>/dev/null; }

printf 'output HEADLESS-1 mode 1280x800\nxwayland disable\n' > "$XDG_RUNTIME_DIR/config"
# Distributions let sway raise its own priority. A container does not allow that and refuses to start it, but a copy is an ordinary program.
cp "$(command -v sway)" "$XDG_RUNTIME_DIR/desktop"
WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 WLR_RENDERER=pixman LIBGL_ALWAYS_SOFTWARE=1 "$XDG_RUNTIME_DIR/desktop" -c "$XDG_RUNTIME_DIR/config" > "$XDG_RUNTIME_DIR/sway" 2>&1 & desk=$!
until_true 'ls "$XDG_RUNTIME_DIR"/wayland-? >/dev/null 2>&1' || fail "the desktop did not start"
WAYLAND_DISPLAY=$(basename "$(ls "$XDG_RUNTIME_DIR"/wayland-? | head -1)"); export WAYLAND_DISPLAY LIBGL_ALWAYS_SOFTWARE=1

"$u" > "$log" 2>&1 & pid=$!
until_true 'says "\"settings\":true"' || fail "the settings window did not open"
until_true 'says "\"draw_calls\":[1-9]"' || fail "nothing was drawn in the settings window"
sleep 1; ended && fail "it ended by itself"
timeout 5 "$u" --show >/dev/null; until_true 'says "\"showing\":true"' || fail "the player did not open"
timeout 5 "$u" --hide >/dev/null; until_true 'says "\"showing\":false"' || fail "the player did not close"
timeout 5 "$u" >/dev/null; sleep 1; says '"settings":true' || fail "it did not answer after being opened again"
timeout 5 "$u" --quit >/dev/null; until_true ended || fail "it did not quit"
wait $pid || fail "it quit with an error"

"$u" > "$log" 2>&1 & pid=$!
until_true 'says "\"settings\":true"' || fail "the settings window did not open a second time"
kill -9 $desk; until_true ended || fail "it kept running after the desktop was gone"
rm -rf "$XDG_RUNTIME_DIR"; echo "windows work"
