#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The Vision Pro app's layered icon: draws the layers (tools/generate_vision_icon.swift) into the
# asset catalog in ios/vision_icon and compiles it with actool.
# Usage: ios/build_vision_icon.sh <work folder> <minimum visionOS>
# Writes <work>/compiled/Assets.car and <work>/partial.plist (the icon's Info.plist keys).
set -eu
work=$1
minos=${2:-26.0}
rm -rf "$work"
mkdir -p "$work/layers" "$work/compiled"
cp -R ios/vision_icon/Assets.xcassets "$work/Assets.xcassets"
swift tools/generate_vision_icon.swift "$work/layers"
stack="$work/Assets.xcassets/AppIcon.solidimagestack"
cp "$work/layers/Front.png" "$stack/Front.solidimagestacklayer/Content.imageset/Front.png"
cp "$work/layers/Back.png" "$stack/Back.solidimagestacklayer/Content.imageset/Back.png"
xcrun actool "$work/Assets.xcassets" --compile "$work/compiled" --platform xros --target-device vision \
    --minimum-deployment-target "$minos" --app-icon AppIcon --output-partial-info-plist "$work/partial.plist" \
    --notices --warnings --errors --output-format human-readable-text
ls -la "$work/compiled"
plutil -p "$work/partial.plist"
