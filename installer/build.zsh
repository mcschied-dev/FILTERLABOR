#!/bin/zsh
set -eu
cd "${0:A:h:h}"
out="$PWD/build/installer"
base=Filterlabor-v1.4.0-macOS-arm64
payload="$PWD/build/release/$base.zip"
[[ "$(shasum -a 256 "$payload" |cut -d' ' -f1)" == "$(awk -F'"' '/static let digest =/ {print $2}' installer/Install.swift)" ]] || { echo "Incorrect payload digest" >&2; exit 1; }
mkdir -p "$out"/{cache,Setup.iconset}
folder=$(mktemp -d "$out/disk.XXXXXX")
contents="$folder/Filterlabor Installer.app/Contents"
mkdir -p "$contents"/{Resources,MacOS}
swiftc -target arm64-apple-macos11.0 -module-cache-path "$out/cache" -O installer/{Install,Window}.swift -o "$contents/MacOS/Installer"
swift -module-cache-path "$out/cache" installer/icon.swift "$out/Setup.iconset"
iconutil -c icns "$out/Setup.iconset" -o "$contents/Resources/Setup.icns"
cp Assets/Ambient/blauestunde.png "$contents/Resources/cover.png"
cp "$payload" "$contents/Resources/payload.zip"
cat > "$contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>Installer</string>
<key>CFBundleIdentifier</key><string>com.filterlabor.installer</string>
<key>CFBundleName</key><string>Filterlabor Installer</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleIconFile</key><string>Setup</string>
<key>CFBundleShortVersionString</key><string>1.4.0</string>
<key>CFBundleVersion</key><string>12</string>
<key>CFBundleDevelopmentRegion</key><string>en</string>
<key>CFBundleLocalizations</key><array><string>de</string><string>en</string></array>
<key>LSMinimumSystemVersion</key><string>11.0</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
PLIST
cp installer/ReadMe.txt "$folder/ReadMe.txt"
cp LICENSE "$folder/LICENSE.txt"
ditto "build/release/$base/Notices" "$folder/Notices"
ditto "build/release/$base/Atlas" "$folder/Atlas"
ditto "build/release/$base/mcp" "$folder/mcp"
ditto "build/release/$base/docs" "$folder/docs"
codesign --force --sign - --timestamp=none "$folder/Filterlabor Installer.app"
codesign --verify --deep --strict "$folder/Filterlabor Installer.app"
cd "$out"
hdiutil create -ov -quiet -volname 'Filterlabor 1.4.0' -fs HFS+ -srcfolder "$folder" -format UDZO "$base.dmg"
hdiutil verify -quiet "$base.dmg"
shasum -a 256 "$base.dmg" >"$base.dmg.sha256"
cat "$base.dmg.sha256"
