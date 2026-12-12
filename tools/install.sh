#!/usr/bin/env bash
# Install iOS 12 on an SM-G986N from TWRP (phone connected, adb working), step by step. Every write is
# read back; the first check that fails stops everything. ANDROID'S USERDATA IS GIVEN UP: only a full
# Odin flash (BL/AP/CP/CSC) brings Android back.
#
# usage: tools/install.sh SYSTEM.apfs DATA-HFS.raw BOOT.img
#   SYSTEM.apfs   tools/build-system-image.py's result (must be under 2042368 blocks of 4096)
#   DATA-HFS.raw  tools/make-data-hfs.sh's result (sparse; only its written parts are sent)
#   BOOT.img      the release's y2q-ios12-boot.img, or tools/mk-autoboot12.py's result
# Steps:
#   1. GPT: read LUN 0's first/last 8 blocks, make the new table (tools/make-gpt-big.py: stock or already
#      split table in, userdata removed and darwin = LBA 3015168..62458874 out), write GPT blocks 1, 3 and
#      the backup's 4, 7 only, read back, restart TWRP. Skipped when darwin already is that big.
#   2. check darwin = sda38 at LBA 3015168, 59443707 blocks, no userdata
#   3. the system image at darwin's block 0
#   4. the data volume's written extents at darwin's block 2042368 on
#   5. the boot partition (xl restore-boot), then the phone restarts into iOS
set -u
[ $# -eq 3 ] || { sed -n 2,20p "$0"; exit 2; }
abs() { echo "$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"; }
SYS=$(abs "$1") HFS=$(abs "$2") IMG=$(abs "$3")
HERE=$(cd "$(dirname "$0")" && pwd)
export PATH=/opt/local/bin:$PATH XL_DEVICE=y2q XL_YES=1
WORK=$(mktemp -d)
say() { echo "[$(date +%T)] $*"; }
die() { say "STOP: $*"; exit 1; }
waitrec() { for i in $(seq 1 ${1:-300}); do adb devices 2>/dev/null | grep -q "recovery$" && return 0; sleep 3; done; return 1; }
for f in "$SYS" "$HFS" "$IMG"; do [ -s "$f" ] || die "$f missing"; done
N=$(( $(wc -c < "$SYS") / 4096 )); [ $N -lt 2042368 ] || die "system image too big ($N blocks)"
[ "$(wc -c < "$HFS")" -eq $((57401339 * 4096)) ] || die "data volume is not 57401339 blocks"

say "waiting for TWRP"; waitrec 300 || die "no TWRP"
[ "$(adb shell cat /sys/block/sda/size | tr -d '\r')" = 499671040 ] || die "sda is not the 238 GB UFS of a G986N"

if [ "$(adb shell cat /sys/block/sda/sda38/start 2>/dev/null | tr -d '\r')" != 24121344 ]; then
	adb exec-out "dd if=/dev/block/sda bs=4096 count=8 2>/dev/null" > $WORK/gpt-head.bin
	adb exec-out "dd if=/dev/block/sda bs=4096 skip=62458872 count=8 2>/dev/null" > $WORK/gpt-tail.bin
	cp $WORK/gpt-head.bin ./gpt-head-before-install.bin; cp $WORK/gpt-tail.bin ./gpt-tail-before-install.bin
	python3 "$HERE/make-gpt-big.py" $WORK/gpt-head.bin $WORK/gpt-tail.bin $WORK || die "unexpected partition table"
	adb shell 'umount /data 2>/dev/null; umount /sdcard 2>/dev/null; true'
	adb push $WORK/gpt-head.new /tmp/gh.new >/dev/null && adb push $WORK/gpt-tail.new /tmp/gt.new >/dev/null || die "push"
	adb shell 'cd /tmp && dd if=gh.new of=/dev/block/sda bs=4096 skip=1 seek=1 count=1 conv=notrunc,fsync 2>/dev/null &&
		dd if=gh.new of=/dev/block/sda bs=4096 skip=3 seek=3 count=1 conv=notrunc,fsync 2>/dev/null &&
		dd if=gt.new of=/dev/block/sda bs=4096 skip=4 seek=62458876 count=1 conv=notrunc,fsync 2>/dev/null &&
		dd if=gt.new of=/dev/block/sda bs=4096 skip=7 seek=62458879 count=1 conv=notrunc,fsync 2>/dev/null && sync' || die "GPT dd"
	adb exec-out "dd if=/dev/block/sda bs=4096 count=8 2>/dev/null" > $WORK/after-head.bin
	adb exec-out "dd if=/dev/block/sda bs=4096 skip=62458872 count=8 2>/dev/null" > $WORK/after-tail.bin
	python3 - $WORK <<'EOF' || exit 1
import sys
W = sys.argv[1]; BS = 4096
for f, blocks in (('head', [1, 2, 3, 4, 5]), ('tail', [3, 4, 5, 6, 7])):
    a = open(W + '/after-%s.bin' % f, 'rb').read(); o = open(W + '/gpt-%s.new' % f, 'rb').read()
    if not all(a[b * BS:(b + 1) * BS] == o[b * BS:(b + 1) * BS] for b in blocks):
        sys.exit('GPT read back DIFFERENT')
print('GPT written and read back (the old one is in gpt-*-before-install.bin)')
EOF
	say "step 1 done: GPT; restarting TWRP"
	adb reboot recovery; sleep 20; waitrec 100 || die "TWRP did not come back"
fi

P=$(adb shell readlink /dev/block/by-name/darwin | tr -d '\r')
[ "$P" = /dev/block/sda38 ] || die "darwin is $P, not sda38"
geo=$(adb shell 'cat /sys/block/sda/sda38/start /sys/block/sda/sda38/size; ls /dev/block/by-name/userdata 2>&1 | grep -c "No such"' | tr -d '\r' | tr '\n' ' ')
[ "$geo" = "24121344 475549656 1 " ] || die "darwin geometry: $geo"
say "step 2 done: darwin = sda38, LBA 3015168..62458874, no userdata"

H=$(shasum -a 256 "$SYS" | cut -d' ' -f1)
adb exec-in "dd of=$P bs=1048576 conv=fsync" < "$SYS" || die "system dd"
B=$(adb shell "dd if=$P bs=4096 count=$N 2>/dev/null | sha256sum" < /dev/null | cut -d' ' -f1)
[ "$B" = "$H" ] || die "system read back $B, wrote $H"
say "step 3 done: system image ($N blocks)"

python3 - "$HFS" > $WORK/ext.txt <<'EOF'
import os, sys
f = os.open(sys.argv[1], os.O_RDONLY); size = os.fstat(f).st_size; off = 0
while off < size:
    try:
        d = os.lseek(f, off, os.SEEK_DATA)
    except OSError:
        break
    h = os.lseek(f, d, os.SEEK_HOLE); print(d // 4096, (h - d) // 4096); off = h
EOF
while read blk cnt; do
	dd if="$HFS" bs=4096 skip=$blk count=$cnt 2>/dev/null | adb exec-in "dd of=$P bs=4096 seek=$((2042368 + blk)) conv=notrunc,fsync" || die "data dd at $blk"
	a=$(dd if="$HFS" bs=4096 skip=$blk count=$cnt 2>/dev/null | shasum -a 256 | cut -d' ' -f1)
	b=$(adb shell "dd if=$P bs=4096 skip=$((2042368 + blk)) count=$cnt 2>/dev/null | sha256sum" < /dev/null | cut -d' ' -f1)
	[ "$a" = "$b" ] || die "data extent at $blk read back different"
	say "data volume: blocks $blk +$cnt written and read back"
done < $WORK/ext.txt
say "step 4 done: data volume ($(wc -l < $WORK/ext.txt | tr -d ' ') extents)"

"$HERE/xl" restore-boot "$IMG" 2>&1 | tail -3
say "step 5 done: the phone restarts into iOS (the first start fills /var and takes a while)"
