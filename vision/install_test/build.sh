#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the throwaway Vision Pro install test: sh vision/install_test/build.sh <outdir>
# Ad-hoc signed only; Feather or Apparition re-signs it for the headset.
set -eu
OUT=$1
APP=$OUT/Payload/OpenBF42VisionTest.app
rm -rf "$OUT" && mkdir -p "$APP"
xcrun --sdk xros --show-sdk-version
xcrun --sdk xros swiftc -parse-as-library -O -target arm64-apple-xros26.0 \
    vision/install_test/InstallTestApp.swift -o "$APP/OpenBF42VisionTest"
cp vision/install_test/Info.plist "$APP/Info.plist"
cp LICENSE "$APP/"
plutil -lint "$APP/Info.plist"
plutil -convert binary1 "$APP/Info.plist"
codesign --force --sign - --timestamp=none "$APP"
(cd "$OUT" && zip -qry OpenBF42VisionTest.ipa Payload)
plutil -p "$APP/Info.plist" | grep -E 'UIDeviceFamily|MinimumOSVersion|CFBundleIdentifier' -A2
otool -l "$APP/OpenBF42VisionTest" | grep -A4 LC_BUILD_VERSION
ls -la "$OUT/OpenBF42VisionTest.ipa"
