# Building the Alpha 3 installer

This native SwiftUI installer packages the exact [Alpha 3 ZIP](https://github.com/mcschied-dev/FILTERLABOR/releases/tag/v0.1.0-alpha.3). The build and the installer both verify its SHA-256 digest.

On an Apple Silicon Mac with Xcode, download the original ZIP to `build/release/`. From the repository root, run the following commands. The extracted Notices folder supplies the third-party acknowledgements on the disk image.

```sh
base=Filterlabor-v0.1.0-alpha.3-macOS-arm64
ditto -x -k "build/release/$base.zip" build/release
zsh installer/build.zsh
swiftc -target arm64-apple-macos11.0 installer/Install.swift installer/Test.swift -o build/installer/test
build/installer/test "build/release/$base.zip"
```

The DMG and checksum are written to `build/installer/`. The test uses an isolated folder there. The installer is ad hoc signed. This script does not notarize or publish the DMG.
