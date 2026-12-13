#!/usr/bin/env bash
# Build the libraries the port inserts into iOS processes (root12/etc/inject.conf names which goes where).
# Mac clang, no iOS SDK needed except for webkit12 (CoreFoundation's .tbd, from Xcode).
#
# usage: inject/build.sh OUTDIR      -> OUTDIR/libredwood-*.dylib (bb12, sb12, wifi12, webkit12: byte-identical to root12-wifi.apfs)
set -eu
cd "$(dirname "$0")"
OUT=${1:?usage: build.sh OUTDIR}
mkdir -p "$OUT"
CC="clang -target arm64-apple-ios12.0 -nostdlib -dynamiclib -O2 -fno-stack-protector"
lib() { echo "-install_name /redwood/lib/libredwood-$1.dylib -o $OUT/libredwood-$1.dylib"; }
$CC $(lib bb12) bb12.c touch12.c libSystem.tbd                             # backboardd
$CC -fno-builtin $(lib sb12) sb12.c libSystem.tbd libobjc.tbd                          # SpringBoard
$CC -fno-builtin $(lib wifi12) wifi12.c libSystem.tbd                     # wifid
$CC $(lib nowarm) nowarm.c libSystem.tbd libobjc.tbd     # mediaserverd (the ramdisk's copy was built earlier, not byte-identical)
SDK=$(xcrun --sdk iphoneos --show-sdk-path)
$CC -fno-builtin $(lib webkit12) webkit12.c libSystem.tbd \
    "$SDK/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation.tbd"   # MobileSafari
ls -l "$OUT"
