#!/usr/bin/env bash
# From TWRP: show the data volume's HFS+ header (read only); with WRITE_SYS=1 also write
# userland/system12-flash.apfs at darwin's block 0 and check it, then restart.
set -u
cd "$(dirname "$0")/.."
export PATH=/opt/local/bin:$PATH
say() { echo "[$(date +%T)] $*"; }
die() { say "STOP: $*"; exit 1; }
for i in $(seq 1 300); do adb devices 2>/dev/null | grep -q "recovery$" && break; sleep 3; done
adb devices | grep -q "recovery$" || die "no TWRP"
P=/dev/block/sda38
[ "$(adb shell cat /sys/block/sda/sda38/start | tr -d '\r')" = 24121344 ] || die "darwin is not where it should be"
adb exec-out "dd if=$P bs=4096 skip=2042368 count=1 2>/dev/null" > logs/hfs-head-now.bin
say "data volume header: $(python3 tools/hfs-head.py logs/hfs-head-now.bin)"
[ "${WRITE_SYS:-0}" = 1 ] || exit 0
SYS=userland/system12-flash.apfs; N=$(( $(wc -c < $SYS) / 4096 )); H=$(shasum -a 256 $SYS | cut -d' ' -f1)
[ $N -lt 2042368 ] || die "system image too big"
adb exec-in "dd of=$P bs=1048576 conv=fsync" < $SYS || die "system dd"
B=$(adb shell "dd if=$P bs=4096 count=$N 2>/dev/null | sha256sum" < /dev/null | cut -d' ' -f1)
[ "$B" = "$H" ] || die "system read back $B, wrote $H"
say "system image written and read back ($N blocks, ${H:0:16})"
adb reboot
