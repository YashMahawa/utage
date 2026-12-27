#!/bin/sh
# Builds Utage.app for both kinds of Mac and zips it: packaging/mac/package.sh <version>
set -e
here=$(cd "$(dirname "$0")/../.." && pwd); v=${1:-dev}; out="$here/dist"; mkdir -p "$out"
gen=""; command -v ninja >/dev/null && gen="-G Ninja"
for a in arm64 x86_64; do
  cmake $gen -S "$here" -B "$here/build-$a" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=$a >/dev/null
  cmake --build "$here/build-$a" --target utage -j"$(sysctl -n hw.ncpu)"
done
app="$out/Utage.app"; rm -rf "$app"
cmake --install "$here/build-arm64" --prefix "$out" >/dev/null
lipo -create "$here/build-arm64/Utage.app/Contents/MacOS/Utage" "$here/build-x86_64/Utage.app/Contents/MacOS/Utage" -output "$app/Contents/MacOS/Utage"
strip -x "$app/Contents/MacOS/Utage"
cp "$here/LICENSE" "$app/Contents/Resources/"
# Xcode 26 turns the layered icon into Liquid Glass; without it the plain one is used.
if xcrun -f actool >/dev/null 2>&1; then
  t=$(mktemp -d)
  xcrun actool "$here/packaging/icon/Utage.icon" --compile "$t" --app-icon Utage --platform macosx --target-device mac --minimum-deployment-target 13.0 --output-partial-info-plist "$t/i.plist" >/dev/null
  [ -s "$t/Assets.car" ] && cp "$t/Assets.car" "$app/Contents/Resources/"
fi
codesign --force -s - "$app/Contents/Frameworks/libutage-nowplaying.dylib"
codesign --force -s - "$app"
codesign --verify --deep --strict "$app"
ditto -c -k --keepParent "$app" "$out/Utage-$v-macos.zip"
ls -la "$out"
