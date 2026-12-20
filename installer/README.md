# Building the installer

This native SwiftUI installer packages the exact [1.0 ZIP](https://github.com/mcschied-dev/FILTERLABOR/releases/tag/v1.0.0). The build and the installer both verify its SHA-256 digest.

On an Apple Silicon Mac with Xcode, download the original ZIP to `build/release/`. From the repository root, run the following commands. The extracted Notices folder supplies the third-party acknowledgements on the disk image.

```sh
base=Filterlabor-v1.0.0-macOS-arm64
ditto -x -k "build/release/$base.zip" build/release
zsh installer/build.zsh
swiftc -target arm64-apple-macos11.0 installer/Install.swift installer/Test.swift -o build/installer/test
build/installer/test "build/release/$base.zip"
```

The ZIP carries `installer/ReadMe-zip.txt` as its `ReadMe.txt` (manual installation). The disk image carries `installer/ReadMe.txt`. The DMG and checksum are written to `build/installer/`. The test uses an isolated folder there. The installer is ad hoc signed. This script does not notarize or publish the DMG.
