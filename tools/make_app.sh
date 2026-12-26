#!/bin/sh
# Builds the program for use, and the same as an app with an icon: build/engine and "build/Vein Engine.app". With both goes the program that plays
# finished games, for `engine ship`: build/alone, and Contents/Resources/alone in the app.
set -e
cd "$(dirname "$0")/.."
export PATH="$HOME/.blood/bin:$PATH" BLOOD_CC="${BLOOD_CC:-/usr/bin/clang}"
mkdir -p build
blood build engine -o build/engine.new --release
# Moved into place, so that a program that is running keeps its own file.
mv build/engine.new build/engine
tools/make_alone.sh
app="build/Vein Engine.app/Contents"
mkdir -p "$app/MacOS" "$app/Resources"
rm -rf "$app/Resources/alone" && cp -R build/alone "$app/Resources/alone"
cp art/logo/icon.icns "$app/Resources/icon.icns"
cp build/engine "$app/MacOS/engine.new" && mv "$app/MacOS/engine.new" "$app/MacOS/engine"
cat > "$app/Info.plist" <<'P'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>Vein Engine</string>
<key>CFBundleIdentifier</key><string>local.vein-engine</string>
<key>CFBundleExecutable</key><string>engine</string>
<key>CFBundleIconFile</key><string>icon</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>0.3</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
P
echo "build/engine and build/Vein Engine.app are ready"
