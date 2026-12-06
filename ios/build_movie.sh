#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# Builds the same FFmpeg Bink video decoder as tools/build_front_movie.sh, for iOS.
# Usage: ios/build_movie.sh OUTPUT_DIRECTORY MINIMUM_OS [SDK PLATFORM] (from the repository root);
# SDK and PLATFORM default to iphoneos and ios; the Vision Pro build passes xros xros.
set -eu
out=$1
minimum=$2
sdkname=${3:-iphoneos}
platform=${4:-ios}
version=7.1.5
archive=ffmpeg-$version.tar.xz
sha=de668509caf9e35e3cd162473441fdb29538c6d96ed080292b3cf9e6fc5d558f
root=$(pwd -P)
sdk=$(xcrun --sdk $sdkname --show-sdk-path)
clang=$(xcrun --sdk $sdkname --find clang)
target="-target arm64-apple-$platform$minimum -isysroot $sdk"
mkdir -p "$out/ffmpeg"
out=$(cd "$out" && pwd -P)
work=$out/ffmpeg
if [ ! -f "$work/$archive" ]; then # a dropped connection is tried again and leaves no half file behind
    curl -fL --retry 4 --retry-all-errors --connect-timeout 20 --proto '=https' "https://ffmpeg.org/releases/$archive" -o "$work/$archive.part"
    mv "$work/$archive.part" "$work/$archive"
fi
printf '%s  %s\n' "$sha" "$work/$archive" | shasum -a 256 --check --status
src=$work/source
if [ ! -f "$src/.configured" ]; then
    rm -rf "$src"; mkdir -p "$src"
    tar -xf "$work/$archive" -C "$src" --strip-components=1
    (cd "$src" && ./configure --enable-cross-compile --target-os=darwin --arch=aarch64 --cc="$clang" --as="$clang $target" \
        --extra-cflags="$target" --extra-ldflags="$target" --sysroot="$sdk" \
        --ar="$(xcrun --sdk $sdkname --find ar)" --ranlib="$(xcrun --sdk $sdkname --find ranlib)" --nm="$(xcrun --sdk $sdkname --find nm)" \
        --disable-everything --disable-autodetect --disable-programs --disable-doc --disable-network --disable-avformat \
        --disable-avfilter --disable-avdevice --disable-swresample --disable-swscale --disable-debug --disable-iconv \
        --disable-securetransport --disable-audiotoolbox --disable-videotoolbox --disable-bzlib --disable-zlib --disable-lzma \
        --enable-decoder=bink --enable-small) > "$work/configure.log" 2>&1 || { tail -30 "$work/configure.log"; tail -40 "$src/ffbuild/config.log" 2>/dev/null; exit 1; }
    touch "$src/.configured"
fi
make -C "$src" -j"$(sysctl -n hw.ncpu)" libavcodec/libavcodec.a libavutil/libavutil.a > "$work/compile.log" 2>&1 || { tail -30 "$work/compile.log"; exit 1; }
"$clang" $target -Os -I"$src" -I"$root/src" -c "$root/tools/front_movie_codec.c" -o "$work/front_movie_codec.o"
rm -f "$out/libopenbf42movie.a"
xcrun --sdk $sdkname libtool -static -o "$out/libopenbf42movie.a" "$work/front_movie_codec.o" "$src/libavcodec/libavcodec.a" "$src/libavutil/libavutil.a" 2>/dev/null
