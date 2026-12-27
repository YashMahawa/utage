#!/bin/sh
# Builds Utage.app for both kinds of Mac and zips it: packaging/mac/package.sh
set -e
here=$(cd "$(dirname "$0")/../.." && pwd); out="$here/dist"; mkdir -p "$out"
gen=""; command -v ninja >/dev/null && gen="-G Ninja"
for a in arm64 x86_64; do
  cmake $gen -S "$here" -B "$here/build-$a" -DCMAKE_BUILD_TYPE=Release ${UTAGE_FLAGS:-} -DCMAKE_OSX_ARCHITECTURES=$a >/dev/null
  cmake --build "$here/build-$a" --target utage utage-video -j"$(sysctl -n hw.ncpu)"
done
app="$out/Utage.app"; rm -rf "$app"
cmake --install "$here/build-arm64" --prefix "$out" >/dev/null
lipo -create "$here/build-arm64/Utage.app/Contents/MacOS/Utage" "$here/build-x86_64/Utage.app/Contents/MacOS/Utage" -output "$app/Contents/MacOS/Utage"
lipo -create "$here/build-arm64/libutage-video.dylib" "$here/build-x86_64/libutage-video.dylib" -output "$app/Contents/Frameworks/libutage-video.dylib"
strip -x "$app/Contents/MacOS/Utage" "$app/Contents/Frameworks/libutage-video.dylib"
cp "$here/LICENSE" "$app/Contents/Resources/"
# Xcode 26 turns the layered icon into Liquid Glass; without it the plain one is used.
if xcrun -f actool >/dev/null 2>&1; then
  t=$(mktemp -d)
  xcrun actool "$here/packaging/icon/Utage.icon" --compile "$t" --app-icon Utage --platform macosx --target-device mac --minimum-deployment-target 13.0 --output-partial-info-plist "$t/i.plist" >/dev/null
  [ -s "$t/Assets.car" ] && cp "$t/Assets.car" "$app/Contents/Resources/"
fi
codesign --force -s - "$app"/Contents/Frameworks/*.dylib
codesign --force -s - "$app"
codesign --verify --deep --strict "$app"
ditto -c -k --keepParent "$app" "$out/Utage-macos.zip"
# The same app as a disk image: drag it to Applications.
d=$(mktemp -d); ditto "$app" "$d/Utage.app"; ln -s /Applications "$d/Applications"
hdiutil create -quiet -ov -volname Utage -srcfolder "$d" -format UDZO "$out/Utage-macos.dmg"; rm -rf "$d"
ls -la "$out"
