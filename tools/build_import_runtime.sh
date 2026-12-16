#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Only the release builder needs a compiler and the upstream source archive.
set -eu
root=$(pwd)
out="$root/build"
version=3.14.11
sha=700b6544c39dab58dcde2d9358e77a3408995aa1bf9fa6eb51105432fe4e6335
archive="Python-$version.tar.xz"
pkg="$out/$archive"
if [ ! -f "$pkg" ]; then
    if [ -n "${OPENBF42_PYTHON_SOURCE:-}" ]; then
        cp "$OPENBF42_PYTHON_SOURCE" "$pkg.incoming"
    else
        curl -fL --proto '=https' --retry 2 "https://www.python.org/ftp/python/$version/$archive" -o "$pkg.incoming"
    fi
    printf '%s  %s\n' "$sha" "$pkg.incoming" | shasum -a 256 --check --status
    mv "$pkg.incoming" "$pkg"
fi
printf '%s  %s\n' "$sha" "$pkg" | shasum -a 256 --check --status
stage=$(mktemp -d /private/tmp/openbf42-import.XXXXXXXX)
trap 'rm -rf "$stage"' EXIT
tar -xf "$pkg" -C "$stage" --strip-components=1
python3 tools/import_inventory.py "$stage" "$out/Python"
cd "$stage"
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
export SDKROOT="$(xcrun --sdk macosx --show-sdk-path)"
export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-14.0}"
export MODULE_BUILDTYPE=static
export CFLAGS="-O2 -g0 -ffile-prefix-map=$PWD=."
# Restrict the native standard library before configure generates Modules/config.c.
awk '/^\*[@]MODULE_BUILDTYPE[@]\*/ || $1 ~ /^@MODULE_[A-Z0-9_]+_TRUE@(array|_bisect|_csv|_heapq|_json|_pickle|_random|_struct|math|_statistics|binascii|zlib|_sha1|_sha2|_sha3|_md5|_blake2|pyexpat|_elementtree|_posixsubprocess|select|_ctypes|fcntl|termios|unicodedata|_contextvars|_multibytecodec|_codecs_jp|_codecs_cn|_codecs_kr|_codecs_tw|_codecs_hk|_codecs_iso2022)$/' Modules/Setup.stdlib.in > Modules/selected
mv Modules/selected Modules/Setup.stdlib.in
./configure --without-ensurepip --disable-test-modules --with-system-expat --disable-remote-debug --prefix=/OpenBF42 > "$out/import-configure.log" 2>&1 || { tail -20 "$out/import-configure.log"; exit 1; }
grep -q '^_ctypes ' Modules/Setup.stdlib
grep -q '^pyexpat ' Modules/Setup.stdlib
make -j8 libpython3.14.a Modules/_hacl/libHacl_Hash_MD5.a Modules/_hacl/libHacl_Hash_SHA1.a Modules/_hacl/libHacl_Hash_SHA2.a Modules/_hacl/libHacl_Hash_SHA3.a Modules/_hacl/libHacl_Hash_BLAKE2.a > "$out/import-compile.log" 2>&1 || { tail -15 "$out/import-compile.log"; exit 1; }
clang -arch arm64 -O2 -IInclude -I. -c "$root/tools/import_runner.c" -o runner.o
clang++ -arch arm64 -std=c++17 -O2 "$root/tools/codename_eagle_bake.cpp" runner.o libpython3.14.a Modules/_hacl/libHacl_Hash_*.a \
    -Wl,-exported_symbol,_bake_ce_terrain -Wl,-dead_strip -lffi -lz -lexpat -framework CoreFoundation -o OpenBF42Import
strip -x OpenBF42Import
mv OpenBF42Import "$out/"
