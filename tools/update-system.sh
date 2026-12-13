#!/usr/bin/env bash
# For a phone that already runs this port: from TWRP, write a new system image at darwin's block 0 and read it
# back. The data volume (/var, from block 2042368 on) is not touched: settings and data stay.
#
# usage: tools/update-system.sh SYSTEM.apfs      (tools/build-system-image.py's result)
set -u
SYS=${1:?usage: update-system.sh SYSTEM.apfs}
say() { echo "[$(date +%T)] $*"; }
die() { say "STOP: $*"; exit 1; }
adb devices 2>/dev/null | grep -q "recovery$" || die "the phone is not in TWRP"
P=/dev/block/sda38
[ "$(adb shell cat /sys/block/sda/sda38/start | tr -d '\r')" = 24121344 ] || die "darwin (sda38) is not at LBA 3015168: install with tools/install.sh"
N=$(( $(wc -c < "$SYS") / 4096 )); H=$(shasum -a 256 "$SYS" | cut -d' ' -f1)
[ $N -lt 2042368 ] || die "system image too big ($N blocks)"
say "writing $SYS: $N blocks, sha256 ${H:0:16}..."
adb exec-in "dd of=$P bs=1048576 conv=fsync" < "$SYS" || die "dd failed (try another cable, then run again)"
B=$(adb shell "dd if=$P bs=4096 count=$N 2>/dev/null | sha256sum" < /dev/null | cut -d' ' -f1)
[ "$B" = "$H" ] || die "read back $B, wrote $H"
say "system image written and read back"
