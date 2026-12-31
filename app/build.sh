#!/bin/sh
# Builds "Tiga Display.app" into ./build. Bluetooth access on macOS needs an app bundle
# with a usage description, so the tool is always run from inside the bundle.
#
#   ./build.sh            build
#   ./build.sh --install  build and copy to /Applications
set -eu
cd "$(dirname "$0")"

APP="build/Tiga Display.app"
BUNDLE_ID="local.tiga-display"

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
# For Apple Silicon and Intel, from the macOS version in the README and Info.plist on.
# Without -target it would only run on the macOS version it was built on, or newer.
for arch in arm64 x86_64; do
	swiftc -O -target "$arch-apple-macos12.0" -o "build/tiga-display-$arch" Sources/*.swift
done
lipo -create -output "$APP/Contents/MacOS/tiga-display" build/tiga-display-arm64 build/tiga-display-x86_64

# The icon only changes with tools/icon.swift, so it is drawn once and kept.
if [ ! -f build/icon.icns ] || [ tools/icon.swift -nt build/icon.icns ]; then
	ICONSET=build/icon.iconset
	rm -rf "$ICONSET" && mkdir -p "$ICONSET"
	for size in 16 32 128 256 512; do
		swift tools/icon.swift $size "$ICONSET/icon_${size}x${size}.png"
		swift tools/icon.swift $((size * 2)) "$ICONSET/icon_${size}x${size}@2x.png"
	done
	iconutil -c icns "$ICONSET" -o build/icon.icns
fi
cp build/icon.icns "$APP/Contents/Resources/icon.icns"

cat >"$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleName</key><string>Tiga Display</string>
	<key>CFBundleIdentifier</key><string>$BUNDLE_ID</string>
	<key>CFBundleExecutable</key><string>tiga-display</string>
	<key>CFBundleIconFile</key><string>icon</string>
	<key>CFBundlePackageType</key><string>APPL</string>
	<key>CFBundleShortVersionString</key><string>1.1</string>
	<key>CFBundleVersion</key><string>1</string>
	<key>LSMinimumSystemVersion</key><string>12.0</string>
	<key>LSUIElement</key><true/>
	<key>NSBluetoothAlwaysUsageDescription</key>
	<string>Tiga Display sends screens to your Zoom keyboard over Bluetooth.</string>
</dict>
</plist>
PLIST

codesign --force --sign - --identifier "$BUNDLE_ID" "$APP"
echo "built $APP"

if [ "${1:-}" = "--install" ]; then
	rm -rf "/Applications/Tiga Display.app"
	cp -R "$APP" /Applications/
	echo "installed to /Applications/Tiga Display.app"
fi
