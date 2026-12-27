#!/bin/sh
# Builds Utage and installs it for this user only: ./install.sh [prefix]
set -e
here=$(cd "$(dirname "$0")" && pwd)
prefix=${1:-$HOME/.local}
build=${UTAGE_BUILD:-${XDG_CACHE_HOME:-$HOME/.cache}/utage-build}
cmake -S "$here" -B "$build" -DCMAKE_INSTALL_PREFIX="$prefix" >/dev/null
cmake --build "$build" -j"${JOBS:-4}"
cmake --install "$build" >/dev/null
echo "Installed $prefix/bin/utage. Bind a key to: utage --toggle"
