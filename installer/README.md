# Building the installer

This native SwiftUI installer packages the Filterlabor 1.4.0 ZIP named below. The build and the installer both verify its SHA-256 digest.

On an Apple Silicon Mac with Xcode, copy the original ZIP to `build/release/`. From the repository root, run the following commands. The extracted Notices folder supplies the third-party acknowledgements on the disk image. The Atlas folder contains an offline player and previews of all 68 presets. The docs and mcp folders accompany the download. The installer only installs the selected bundles. When preparing a new release, verify the ZIP contents and update the pinned digest in `Install.swift` before building the disk image.

```sh
base=Filterlabor-v1.4.0-macOS-arm64
ditto -x -k "build/release/$base.zip" build/release
zsh installer/build.zsh
swiftc -target arm64-apple-macos11.0 installer/Install.swift installer/Test.swift -o build/installer/test
build/installer/test "build/release/$base.zip"
```

For the downloadable build, include the encoder in `Filterlabor.app/Contents/Helpers` and place its Homebrew library list in `Contents/Resources` before signing. Keep the optional adapter in `mcp/`, the three guides in `docs/` and the Syphon license with the notices. The helper links against a separate installation of FFmpeg.

```sh
app="build/release/$base/Filterlabor.app"
otool -L "$app/Contents/Helpers/FilterlaborEncoder" | awk '/^[[:space:]]+\/opt\/homebrew/ {print $1}' > "$app/Contents/Resources/FilterlaborEncoder-libraries.txt"
codesign --force --sign - --timestamp=none "$app/Contents/Helpers/FilterlaborEncoder"
codesign --force --sign - --timestamp=none "$app"
codesign --verify --deep --strict "$app"
```

The ZIP carries `installer/ReadMe-zip.txt` as its `ReadMe.txt` (manual installation). The disk image carries `installer/ReadMe.txt`. The DMG and checksum are written to `build/installer/`. The test uses an isolated folder there. The installer is ad hoc signed. This script does not notarize or publish the DMG.
