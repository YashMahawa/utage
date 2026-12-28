#!/bin/bash
# The ready-made Linux build: Utage-linux-<x64|arm64>.tar.gz, for glibc 2.35 and newer.
# Run in a plain ubuntu:22.04 container from the source folder: packaging/linux/build.sh
set -e
here=$(cd "$(dirname "$0")/../.." && pwd); work=${WORK:-/tmp/utage-linux}; pre=$work/prefix; out=$here/dist
mkdir -p "$work" "$out"
export DEBIAN_FRONTEND=noninteractive
apt-get -qq update
apt-get -qq install -y g++-12 make pkg-config python3-pip curl xz-utils bzip2 unzip nasm libfontconfig-dev libssl-dev libpulse-dev libsystemd-dev \
  libwayland-dev libwayland-bin wayland-protocols libxkbcommon-dev libegl-dev libgles-dev libgl-dev libdbus-1-dev \
  libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev libxss-dev libxtst-dev >/dev/null
pip3 -q install cmake==3.31.6 ninja 2>/dev/null
export CC=gcc-12 CXX=g++-12 CFLAGS="-O2 -fPIC -ffunction-sections -fdata-sections" CXXFLAGS="-O2 -fPIC -ffunction-sections -fdata-sections"
get() { curl -fsSL --retry 3 -o "$work/$2" "$1"; echo "$3  $work/$2" | sha256sum -c --quiet; }

# ICU with only the data Utage uses: spelling other scripts, and where words break.
if [ ! -f "$pre/lib/libicuuc.a" ]; then
  U=https://github.com/unicode-org/icu/releases/download/release-77-1
  get $U/icu4c-77_1-src.tgz icu.tgz 588e431f77327c39031ffbb8843c0e3bc122c211374485fa87dc5f3faff24061
  get $U/icu4c-77_1-data.zip icudata.zip 1e08bfafa442260ccabf9a872d4eab12de813d42b90769df056bab032b37e1d3
  cd "$work"; tar xzf icu.tgz; rm -rf icu/source/data; unzip -q icudata.zip -d icu/source
  cat > filter.json <<'J'
{ "strategy": "additive",
  "featureFilters": { "brkitr_rules": "include", "brkitr_tree": "include", "brkitr_dictionaries": "include", "translit": "include", "normalization": "include", "misc": "include", "confusables": "exclude", "unames": "include", "cnvalias": "include", "unicore": "include", "ulayout": "include", "uemoji": "include" } }
J
  mkdir -p icu/b; cd icu/b
  ICU_DATA_FILTER_FILE="$work/filter.json" ../source/configure --prefix="$pre" --enable-static --disable-shared --disable-tests --disable-samples --disable-extras --disable-icuio --with-data-packaging=static >/dev/null
  make -s -j"$(nproc)" >"$work/icu.log" 2>&1 || { tail -30 "$work/icu.log"; exit 1; }
  make -s install >/dev/null 2>&1
fi
# FFmpeg with nothing but what a cover clip needs.
if [ ! -f "$pre/lib/libavcodec.a" ]; then
  get https://ffmpeg.org/releases/ffmpeg-7.1.1.tar.xz ffmpeg.tar.xz 733984395e0dbbe5c046abda2dc49a5544e7e0e1e2366bba849222ae9e3a03b1
  cd "$work"; tar xJf ffmpeg.tar.xz; cd ffmpeg-7.1.1
  ./configure --prefix="$pre" --cc=$CC --enable-pic --enable-static --disable-shared --disable-programs --disable-doc --disable-autodetect --disable-everything \
    --disable-avdevice --disable-avfilter --disable-network --enable-decoder=h264,hevc --enable-parser=h264,hevc --enable-demuxer=mov --enable-protocol=file >/dev/null
  make -s -j"$(nproc)" >"$work/ff.log" 2>&1 || { tail -30 "$work/ff.log"; exit 1; }
  make -s install >/dev/null
fi
export PKG_CONFIG_PATH="$pre/lib/pkgconfig"
cmake -G Ninja -S "$here" -B "$work/build" -DCMAKE_BUILD_TYPE=Release -DUTAGE_PORTABLE=ON -DCMAKE_INSTALL_LIBDIR=lib ${UTAGE_FLAGS:-}
cmake --build "$work/build" --target utage utage-video romanisation-test
"$work/build/romanisation-test" | tail -1
rm -rf "$work/pack"; cmake --install "$work/build" --prefix "$work/pack/utage" >/dev/null
cp "$here/LICENSE" "$work/pack/utage/"
grep -q wm_capabilities "$work/pack/utage/bin/utage" || { echo "xdg-shell is older than SDL needs: no window would open"; exit 1; }
strip "$work/pack/utage/bin/utage" "$work/pack/utage/lib/utage/libutage-video.so"
echo "needs: $(objdump -p "$work/pack/utage/bin/utage" "$work/pack/utage/lib/utage/libutage-video.so" | awk '/NEEDED/{print $2}' | sort -u | tr '\n' ' ')"
echo "glibc: $(objdump -T "$work/pack/utage/bin/utage" "$work/pack/utage/lib/utage/libutage-video.so" | grep -o 'GLIBC_[0-9.]*' | sort -Vu | tail -1)"
case $(uname -m) in aarch64) a=arm64;; *) a=x64;; esac
tar -C "$work/pack" --owner=0 --group=0 -czf "$out/Utage-linux-$a.tar.gz" utage; ls -la "$out"
