#!/bin/bash
# Installs dist/Utage-linux-<arch>.tar.gz with the public script on plain distributions, runs it and removes it.
set -e
a=${1:-x64}; here=$(cd "$(dirname "$0")/../.." && pwd); cd "$here/dist"; { echo "Utage test"; sha256sum "Utage-linux-$a.tar.gz"; } > SHA256SUMS.txt
one() {
  w=; [ "$1" != fedora:latest ] || w=1 # one recent desktop is enough: the build is the same everywhere
  docker run --rm -e "WINDOW=$w" -v "$here:/src:ro" "$1" sh -ec '
    need() {
    if command -v apt-get >/dev/null; then apt-get -qq update && DEBIAN_FRONTEND=noninteractive apt-get -qq install -y curl libfontconfig1 libegl1 libpulse0 libwayland-client0 libsystemd0 >/dev/null
    elif command -v dnf >/dev/null; then dnf -qy install fontconfig libglvnd-egl pulseaudio-libs libwayland-client systemd-libs tar gzip gawk >/dev/null
    elif command -v zypper >/dev/null; then zypper -qn install curl fontconfig Mesa-libEGL1 libpulse0 libwayland-client0 libsystemd0 libopenssl3 tar gzip gawk >/dev/null
    else pacman -Syq --noconfirm fontconfig libglvnd libpulse wayland >/dev/null; fi
    }
    # The mirror of a distribution can be out of step for a minute. That says nothing about Utage.
    n=0; until need; do n=$((n+1)); [ $n -lt 5 ] || { echo "packages could not be downloaded"; exit 1; }; sleep 20; done
    export UTAGE_FROM=file:///src/dist
    sh /src/website/install.sh
    ~/.local/bin/utage --version
    test "$(~/.local/bin/utage --spell "여보세요")" = "yeoboseyo"
    ~/.local/bin/utage --background & sleep 3; ~/.local/bin/utage --status; ~/.local/bin/utage --quit; wait
    if [ -n "$WINDOW" ]; then dnf -qy install sway mesa-dri-drivers mesa-libEGL procps-ng >/dev/null; sh /src/tools/testplayer/window.sh; fi
    sh /src/website/install.sh --uninstall; test ! -e ~/.local/bin/utage' > "/tmp/utage-${1//[:\/]/-}.log" 2>&1 && echo "$1 works" || { echo "$1 FAILED"; tail -n 45 "/tmp/utage-${1//[:\/]/-}.log"; return 1; }
}
images="ubuntu:22.04 ubuntu:26.04 debian:12 fedora:latest opensuse/tumbleweed"
[ "$a" = arm64 ] || images="$images archlinux:latest"
pids=; for i in $images; do one "$i" & pids="$pids $!"; done
bad=0; for p in $pids; do wait $p || bad=1; done
rm -f SHA256SUMS.txt; exit $bad
