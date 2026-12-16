#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu

# Finder can restore extended attributes while signing a bundle in iCloud
# Drive. Sign in the local temporary directory, then install the sealed files.
stage=$(mktemp -d "${TMPDIR:-/private/tmp}/openbf42-package.XXXXXX")
trap 'rm -rf "$stage"' EXIT
bundle="$stage/OpenBF42 Client.app"
contents="$bundle/Contents"
mkdir -p "$contents/MacOS" "$contents/Frameworks" "$contents/Resources/FFmpeg"
cp -X build/bfview build/OpenBF42Setup build/OpenBF42Import "$contents/MacOS/"
cp -X build/rfa-import-reader "$contents/MacOS/OpenBF42Archive"
mkdir -p "$contents/Resources/Python" "$contents/Resources/Import"
cp -X build/Python/LICENSE.txt build/Python/stdlib.zip "$contents/Resources/Python/"
for name in $(python3 tools/import_inventory.py); do
    cp -X "tools/$name" "$contents/Resources/Import/"
done
codesign --force --sign - --timestamp=none "$contents/MacOS/OpenBF42Import"
codesign --force --sign - --timestamp=none "$contents/MacOS/OpenBF42Archive"
codesign --force --sign - --timestamp=none "$contents/MacOS/OpenBF42Setup"
licenses="$contents/Resources/Licenses"
mkdir -p "$licenses"
cp -X LICENSE THIRD_PARTY.md "$licenses/"
cp -X vendor/blender_reference/LICENSE "$licenses/Blender-reference-MIT.txt"
cp -X vendor/minilzo/minilzo.h "$licenses/miniLZO-header.txt"
cp -X Info.plist "$contents/"
cp -X resources/OpenBF42.icns "$contents/Resources/"
cp -X build/libOpenBF42Movie.dylib "$contents/Frameworks/"
cp -X build/ffmpeg-menu/ffmpeg-7.1.5.tar.xz tools/build_front_movie.sh \
    tools/front_movie_codec.c src/front_movie_codec.h vendor/front_movie/* "$contents/Resources/FFmpeg/"
codesign --force --sign - --timestamp=none "$contents/Frameworks/libOpenBF42Movie.dylib"
codesign --force --sign - --timestamp=none "$bundle"
codesign --verify --deep --strict "$bundle"
ditto --noextattr --norsrc --noqtn "$bundle" "../OpenBF42 Client.app"
codesign --verify --deep "../OpenBF42 Client.app"
