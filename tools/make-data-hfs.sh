#!/usr/bin/env bash
# Make the /var data volume (HFS+, journaled, case-sensitive, "Data") on the Mac, as a sparse file of exactly
# the size of darwin's writable part (blocks 2042368..end of the 59443707-block darwin = 57401339 blocks).
# tools/install-big12.sh then copies only the parts newfs_hfs wrote (4 extents, ~300 MB) to the phone.
# usage: make-data-hfs.sh OUT.raw
set -eu
F=$1
rm -f "$F"
python3 -c "open('$F','wb').truncate(57401339 * 4096)"
DEV=$(hdiutil attach -imagekey diskimage-class=CRawDiskImage -nomount "$F" | head -1 | awk '{print $1}')
/sbin/newfs_hfs -s -J -b 4096 -v Data "$DEV"
hdiutil detach "$DEV" >/dev/null
python3 "$(dirname "$0")/hfs-head.py" "$F"
