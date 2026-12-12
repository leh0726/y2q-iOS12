#!/usr/bin/env python3
"""Make the GPT that gives the port all of Android's userdata space.

usage: make-gpt-big.py HEAD TAIL OUTDIR

HEAD, TAIL  the first and last 8 blocks (4096 bytes each) of LUN 0 (sda), read from TWRP:
              dd if=/dev/block/sda bs=4096 count=8 > gpt-head.bin
              dd if=/dev/block/sda bs=4096 skip=62458872 count=8 > gpt-tail.bin
            Either Samsung's stock table (entry 37 userdata = LBA 3015168..62458874, entry 38 empty) or one
            already split for the port (entry 37 userdata, entry 38 darwin = LBA 28904192..62458874).
OUTDIR      gets gpt-head.new and gpt-tail.new: entry 37 (userdata) zeroed, entry 38 (darwin) starting at
            LBA 3015168, CRCs made again. Only blocks 1 and 3 of the head and 4 and 7 of the tail change;
            write just those (see tools/install.sh).
"""
import os
import struct
import sys
import uuid
import zlib

BS = 4096
crc = lambda b: zlib.crc32(b) & 0xffffffff


# darwin: APFS type GUID, the unique GUID kernel and loader look for, LBA 3015168..62458874, no attributes
DARWIN = (uuid.UUID('7c3457ef-0000-11aa-aa11-00306543ecac').bytes_le +
          uuid.UUID('ed95d4da-c7dc-4d4a-a874-6ac0978eb385').bytes_le +
          struct.pack('<QQQ', 3015168, 62458874, 0) + 'darwin'.encode('utf-16le').ljust(72, b'\0'))


def name(buf, e):
    return buf[e + 56:e + 128].decode('utf-16le').rstrip('\0')


def fix(buf, hdr, ent):
    n, sz = struct.unpack_from('<II', buf, hdr + 80)
    assert sz == 128 and n >= 38
    e37, e38 = ent + 36 * sz, ent + 37 * sz
    assert name(buf, e37) == 'userdata', 'entry 37 is not userdata'
    first, last = struct.unpack_from('<QQ', buf, e37 + 32)
    if buf[e38:e38 + sz] == b'\0' * sz:
        assert (first, last) == (3015168, 62458874), 'stock userdata not where expected'
    else:
        assert name(buf, e38) == 'darwin' and (first, last) == (3015168, 28904191)
        assert struct.unpack_from('<QQ', buf, e38 + 32) == (28904192, 62458874)
    buf[e37:e37 + sz] = b'\0' * sz
    buf[e38:e38 + sz] = DARWIN
    struct.pack_into('<I', buf, hdr + 88, crc(bytes(buf[ent:ent + n * sz])))
    struct.pack_into('<I', buf, hdr + 16, 0)
    struct.pack_into('<I', buf, hdr + 16, crc(bytes(buf[hdr:hdr + 92])))


def main():
    head, tail, out = sys.argv[1:4]
    h = bytearray(open(head, 'rb').read())
    t = bytearray(open(tail, 'rb').read())
    fix(h, BS, 2 * BS)        # primary header at LBA 1, entries from LBA 2
    fix(t, 7 * BS, 3 * BS)    # backup header at the last LBA, its entries 4 blocks before
    os.makedirs(out, exist_ok=True)
    open(os.path.join(out, 'gpt-head.new'), 'wb').write(h)
    open(os.path.join(out, 'gpt-tail.new'), 'wb').write(t)
    print('darwin: LBA 3015168..62458874 (59443707 blocks of 4096)')


if __name__ == '__main__':
    main()
