#!/usr/bin/env bash
# Install the iOS 12 standalone setup with darwin over all of userdata's space (from TWRP), step by step,
# stopping at the first check that fails. See IOS12_NOTES.md (2026-12-09).
set -u
cd "$(dirname "$0")/.."
export PATH=/opt/local/bin:$PATH XL_DEVICE=y2q XL_YES=1
D=gpt-big-20261209
SYS=userland/system12-flash.apfs
HFS=$D/data-hfs.raw
IMG=out/y2q-autoboot12-big.img
say() { echo "[$(date +%T)] $*"; }
die() { say "STOP: $*"; exit 1; }
waitrec() { for i in $(seq 1 ${1:-300}); do adb devices 2>/dev/null | grep -q "recovery$" && return 0; sleep 3; done; return 1; }

say "waiting for TWRP"; waitrec 300 || die "no TWRP"
sz=$(adb shell cat /sys/block/sda/size | tr -d '\r'); [ "$sz" = 499671040 ] || die "sda size $sz"

ONLY=${ONLY:-}
if [ -z "$ONLY" ] && [ "$(adb shell cat /sys/block/sda/sda38/start 2>/dev/null | tr -d '\r')" = 231233536 ]; then
	# step 1: the GPT (only if it still is the 128 GB darwin table)
	adb exec-out "dd if=/dev/block/sda bs=4096 count=8 2>/dev/null" > $D/before-head.bin
	adb exec-out "dd if=/dev/block/sda bs=4096 skip=62458872 count=8 2>/dev/null" > $D/before-tail.bin
	python3 - $D <<'EOF' || exit 1
import sys
D=sys.argv[1]; BS=4096
for f,blocks in (('head',[1,2,3,4,5]),('tail',[3,4,5,6,7])):
    a=open(D+'/before-%s.bin'%f,'rb').read(); o=open('gpt-merge-20261122-095011/gpt-%s.bin'%f,'rb').read()
    if not all(a[b*BS:(b+1)*BS]==o[b*BS:(b+1)*BS] for b in blocks): sys.exit('the table on the phone is not the 128 GB darwin one: stop')
print('table on the phone = the 128 GB darwin table')
EOF
	adb shell 'umount /data 2>/dev/null; umount /sdcard 2>/dev/null; true'
	adb push $D/gpt-head.new /tmp/gh.new >/dev/null && adb push $D/gpt-tail.new /tmp/gt.new >/dev/null || die "push"
	adb shell 'cd /tmp && dd if=gh.new of=/dev/block/sda bs=4096 skip=1 seek=1 count=1 conv=notrunc,fsync 2>/dev/null && dd if=gh.new of=/dev/block/sda bs=4096 skip=3 seek=3 count=1 conv=notrunc,fsync 2>/dev/null && dd if=gt.new of=/dev/block/sda bs=4096 skip=4 seek=62458876 count=1 conv=notrunc,fsync 2>/dev/null && dd if=gt.new of=/dev/block/sda bs=4096 skip=7 seek=62458879 count=1 conv=notrunc,fsync 2>/dev/null && sync' || die "GPT dd"
	adb exec-out "dd if=/dev/block/sda bs=4096 count=8 2>/dev/null" > $D/after-head.bin
	adb exec-out "dd if=/dev/block/sda bs=4096 skip=62458872 count=8 2>/dev/null" > $D/after-tail.bin
	python3 - $D <<'EOF' || exit 1
import sys
D=sys.argv[1]; BS=4096
for f,blocks in (('head',[1,2,3,4,5]),('tail',[3,4,5,6,7])):
    a=open(D+'/after-%s.bin'%f,'rb').read(); o=open(D+'/gpt-%s.new'%f,'rb').read()
    if not all(a[b*BS:(b+1)*BS]==o[b*BS:(b+1)*BS] for b in blocks): sys.exit('GPT read back DIFFERENT')
print('GPT written and read back')
EOF
	say "step 1 done: GPT; rebooting TWRP"
	adb reboot recovery; sleep 20; waitrec 100 || die "TWRP did not come back"
fi

# the new darwin, as the kernel and the loader now expect it
P=$(adb shell readlink /dev/block/by-name/darwin | tr -d '\r')
[ "$P" = /dev/block/sda38 ] || die "darwin is $P, not sda38"
geo=$(adb shell 'cat /sys/block/sda/sda38/start /sys/block/sda/sda38/size; ls /dev/block/by-name/userdata 2>&1 | grep -c "No such"' | tr -d '\r' | tr '\n' ' ')
[ "$geo" = "24121344 475549656 1 " ] || die "darwin geometry: $geo"
say "darwin = sda38 (entry 37 empty), LBA 3015168..62458874, no userdata"

if [ -z "$ONLY" ]; then
# step 3: the system image at darwin's block 0
N=$(( $(wc -c < $SYS) / 4096 )); H=$(shasum -a 256 $SYS | cut -d' ' -f1)
adb exec-in "dd of=$P bs=1048576 conv=fsync" < $SYS || die "system dd"
B=$(adb shell "dd if=$P bs=4096 count=$N 2>/dev/null | sha256sum" | cut -d' ' -f1)
[ "$B" = "$H" ] || die "system read back $B, wrote $H"
say "step 3 done: system image ($N blocks, $H)"
fi

# step 4: the data volume's written extents at darwin's block 2042368 on
python3 - $HFS > /tmp/install-big12-ext.txt <<'EOF'
import os,sys
f=os.open(sys.argv[1],os.O_RDONLY); size=os.fstat(f).st_size; off=0
while off<size:
    try: d=os.lseek(f,off,4)
    except OSError: break
    h=os.lseek(f,d,3); print(d//4096,(h-d)//4096); off=h
EOF
while read blk cnt; do
	dd if=$HFS bs=4096 skip=$blk count=$cnt 2>/dev/null | adb exec-in "dd of=$P bs=4096 seek=$((2042368 + blk)) conv=notrunc,fsync" || die "data dd at $blk"
	a=$(dd if=$HFS bs=4096 skip=$blk count=$cnt 2>/dev/null | shasum -a 256 | cut -d' ' -f1)
	b=$(adb shell "dd if=$P bs=4096 skip=$((2042368 + blk)) count=$cnt 2>/dev/null | sha256sum" < /dev/null | cut -d' ' -f1)
	[ "$a" = "$b" ] || die "data extent at $blk read back different"
	say "data volume: blocks $blk +$cnt written and read back"
done < /tmp/install-big12-ext.txt
[ "$(wc -l < /tmp/install-big12-ext.txt)" -eq 4 ] || die "expected 4 extents"
say "step 4 done: data volume"

# step 5: the boot image (with ONLY=data: it is there already; just restart)
if [ -z "$ONLY" ]; then ./xl restore-boot $IMG 2>&1 | tail -3; else adb reboot; fi
say "step 5 done (the phone restarts into iOS)"
