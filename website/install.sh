#!/bin/sh
# Installs Utage on Linux and macOS:   curl -fsSL https://utage.vexlor.dev/install.sh | sh
# Removes it again:                    curl -fsSL https://utage.vexlor.dev/install.sh | sh -s -- --uninstall
# For your user only, without a password. Source: https://github.com/YashMahawa/utage
set -eu
from=${UTAGE_FROM:-https://github.com/YashMahawa/utage/releases/latest/download}
say() { printf '%s\n' "$*"; }
die() { printf 'Utage: %s\n' "$*" >&2; exit 1; }
main() {
  tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
  case "$(uname -s)" in
    Linux) linux "$@" ;;
    Darwin) mac "$@" ;;
    *) die "this installer is for Linux and macOS. For Windows see https://utage.vexlor.dev" ;;
  esac
}
# Downloads $1 and compares it with the published checksum.
fetch() {
  curl -fsSL --retry 3 -o "$tmp/sums" "$from/SHA256SUMS.txt" || die "could not reach GitHub"
  say "Downloading Utage"
  curl -fL --progress-bar --retry 3 -o "$tmp/$1" "$from/$1" || die "the download did not finish"
  want=$(awk -v f="$1" '$2 == f { print $1 }' "$tmp/sums")
  have=$( (sha256sum "$tmp/$1" 2>/dev/null || shasum -a 256 "$tmp/$1") | cut -d' ' -f1)
  [ -n "$want" ] && [ "$want" = "$have" ] || die "the download is damaged, please try again"
}
stop() { [ ! -x "$1" ] || "$1" --quit >/dev/null 2>&1 || true; }

linux() {
  data=${XDG_DATA_HOME:-$HOME/.local/share}; root=$HOME/.local/opt/utage; bin=$HOME/.local/bin
  if [ "${1:-}" = --uninstall ]; then
    stop "$root/bin/utage"
    rm -rf "$root"; rm -f "$bin/utage" "$data/applications/dev.agichaos.utage.desktop" "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/utage.desktop"
    rm -f "$data"/icons/hicolor/*/apps/dev.agichaos.utage.png
    say "Utage is removed. Your settings are still in ${XDG_CONFIG_HOME:-$HOME/.config}/utage"; return
  fi
  case "$(uname -m)" in x86_64|amd64) a=x64 ;; aarch64|arm64) a=arm64 ;; *) die "there is no ready-made build for $(uname -m). Build it from source instead" ;; esac
  libc=$(getconf GNU_LIBC_VERSION 2>/dev/null | cut -d' ' -f2)
  [ -n "$libc" ] && [ "$(printf '%s\n2.35\n' "$libc" | sort -V | head -1)" = 2.35 ] || die "this needs a distribution from 2022 or later (glibc 2.35). Build it from source instead"
  fetch "Utage-linux-$a.tar.gz"
  mkdir -p "$HOME/.local/opt" "$bin" "$data/applications"
  tar -xzf "$tmp/Utage-linux-$a.tar.gz" -C "$tmp"
  if ! "$tmp/utage/bin/utage" --version >/dev/null 2>&1; then
    missing=$(ldd "$tmp/utage/bin/utage" 2>/dev/null | awk '/not found/ { print $1 }' | sort -u | tr '\n' ' ')
    die "it cannot run here${missing:+. Missing: $missing}"
  fi
  stop "$root/bin/utage"
  rm -rf "$root"; mv "$tmp/utage" "$root"; : > "$root/installed"
  if [ -e "$bin/utage" ] && [ ! -L "$bin/utage" ]; then stop "$bin/utage"; mv "$bin/utage" "$bin/utage.before"; say "An older copy is kept as $bin/utage.before"; fi
  ln -sfn "$root/bin/utage" "$bin/utage"
  sed "s|^Exec=[^ ]*|Exec=$root/bin/utage|" "$root/share/applications/dev.agichaos.utage.desktop" > "$data/applications/dev.agichaos.utage.desktop"
  mkdir -p "$data/icons"; cp -R "$root/share/icons/hicolor" "$data/icons/"
  command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database -q "$data/applications" 2>/dev/null || true
  say "" "Installed. Open Utage from your launcher."
  say "Then give the player a shortcut: bind a key to"
  say "    $root/bin/utage --toggle"
  if [ -n "${HYPRLAND_INSTANCE_SIGNATURE:-}" ]; then say "In hyprland.conf:" "    bind = ALT, K, exec, $root/bin/utage --toggle"; fi
}
mac() {
  dir=/Applications; [ -w "$dir" ] || { dir=$HOME/Applications; mkdir -p "$dir"; }
  if [ "${1:-}" = --uninstall ]; then
    for d in /Applications "$HOME/Applications"; do if [ -d "$d/Utage.app" ]; then stop "$d/Utage.app/Contents/MacOS/Utage"; rm -rf "$d/Utage.app"; fi; done
    rm -f "$HOME/Library/LaunchAgents/dev.agichaos.utage.plist"
    say "Utage is removed. Your settings are still in ~/Library/Application Support/Utage"; return
  fi
  [ "$(sw_vers -productVersion | cut -d. -f1)" -ge 13 ] || die "this needs macOS 13 or later"
  fetch Utage-macos.zip
  ditto -x -k "$tmp/Utage-macos.zip" "$tmp"
  codesign --verify --deep --strict "$tmp/Utage.app" || die "the download is damaged, please try again"
  if [ -d "$dir/Utage.app" ]; then stop "$dir/Utage.app/Contents/MacOS/Utage"; sleep 1; rm -rf "$dir/Utage.app"; fi
  ditto "$tmp/Utage.app" "$dir/Utage.app"
  say "Installed in $dir. Play a song and press Option+K."
  [ -n "${UTAGE_FROM:-}" ] || open "$dir/Utage.app"
}
main "$@"
