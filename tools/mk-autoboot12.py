#!/usr/bin/env python3
"""Build the iOS 12 boot image that starts without the computer: out/y2q-autoboot12.img.

usage: [LOADER=loader.efi] [PMIC_FIX=1] mk-autoboot12.py KERNEL RAMDISK RESIDENT CMDLINE [OUT]

It is out/y2q-usb-loader.img (the boot partition's loader image now: shim + UEFI FD + DTB + payload,
an Android boot image) with the payload remade: loader.efi (the same one), the kernel, the ramdisk
(root12, mounted on /redwood: md1), the resident image (the RAM boot volume, md0) and the command line,
and no "usb" entry: the loader then starts the kernel by itself, unless a volume key is held in its
first two seconds (then it takes USB commands, as now). The kernel field is gzip(shim + FD + payload) + DTB
(mkxnuimg.py); the header's sizes and its id (sha1, as mkbootimg makes it) are made again.
"""
import gzip
import os
import hashlib
import zlib
import struct
import sys


def pmic_fix(blob):
    """UEFI's PmicDxeLa.efi repeats XBL's power-key long-press check; on a power-key start (after a real
    power off) it says "Invalid pwrkey press. Shutting down!" and turns the phone off again. NOP its two
    shutdown calls (file offsets 0x11a54, 0x11ce8), as woa/pmicpatch/README.md does for Windows. The driver
    is in the FD's LZMA section: decompress, patch, recompress no bigger, pad to the old size."""
    import lzma, uuid
    g = uuid.UUID('EE4E5898-3914-4259-9D6E-DC7BD79403CF').bytes_le
    gi = blob.find(g)
    assert gi > 0, 'no LZMA section in the FD'
    ssz = int.from_bytes(blob[gi - 4:gi - 1], 'little')
    doff, = struct.unpack_from('<H', blob, gi + 16)
    a, b = gi - 4 + doff, gi - 4 + ssz
    fv = bytearray(lzma.decompress(blob[a:b], format=lzma.FORMAT_ALONE))
    # PmicDxeLa.efi (md5 3479c85a, 192512 bytes): the PE image that holds the message
    msg = fv.find(b'Invalid pwrkey press. Shutting down!')
    assert msg > 0 and fv.find(b'Invalid pwrkey press. Shutting down!', msg + 1) < 0, 'pwrkey message not found once'
    pi = max(i for i in range(msg - 192512, msg) if fv[i:i + 2] == b'MZ' and
             fv[i + struct.unpack_from('<I', fv, i + 0x3c)[0]:][:4] == b'PE\0\0')
    for o, old in ((0x11a54, '5cffff97'), (0x11ce8, 'b7feff97')):
        assert fv[pi + o:pi + o + 4].hex() == old
        fv[pi + o:pi + o + 4] = bytes.fromhex('1f2003d5')
    best = None
    for f in ({'id': lzma.FILTER_LZMA1, 'preset': 9 | lzma.PRESET_EXTREME, 'dict_size': 1 << 22},
              {'id': lzma.FILTER_LZMA1, 'preset': 9 | lzma.PRESET_EXTREME, 'dict_size': 1 << 24}):
        c = lzma.compress(bytes(fv), format=lzma.FORMAT_ALONE, filters=[f])
        # FORMAT_ALONE writes size -1 (unknown); EDK2 wants the real size in the 13-byte header
        c = c[:5] + struct.pack('<Q', len(fv)) + c[13:]
        if best is None or len(c) < len(best):
            best = c
    assert len(best) <= b - a, 'recompressed FV bigger than the old one (%d > %d)' % (len(best), b - a)
    assert lzma.decompress(best, format=lzma.FORMAT_ALONE) == bytes(fv)
    print('PmicDxe power-key check off: FV recompressed %d -> %d bytes (padded)' % (b - a, len(best)))
    return blob[:a] + best + b'\0' * (b - a - len(best)) + blob[b:]

kernel, ramdisk, resident, cmdline = sys.argv[1:5]
out = sys.argv[5] if len(sys.argv) > 5 else 'out/y2q-autoboot12.img'
TEMPLATE = os.environ.get('TEMPLATE', 'out/y2q-usb-loader.img')
PAGE = 2048
MAGIC = struct.pack('<I', 0x50554E58)   # "XNUP"

img = bytearray(open(TEMPLATE, 'rb').read())
assert img[:8] == b'ANDROID!', 'not an Android boot image'
ksz, kaddr, rsz, raddr, ssz = struct.unpack_from('<IIIII', img, 8)
koff = PAGE
roff = koff + (ksz + PAGE - 1) // PAGE * PAGE
kfield = bytes(img[koff:koff + ksz])
rfield = bytes(img[roff:roff + rsz])
# the kernel field is gzip(shim + UEFI FD + payload, padded to 16) followed by the DTB (mkxnuimg.py)
z = zlib.decompressobj(31)
blob = z.decompress(kfield)
dtb = z.unused_data
assert z.eof and dtb[:4] == b'\xd0\x0d\xfe\xed', 'not gzip + DTB'
kfield = blob
i = kfield.find(MAGIC)
assert i >= 0, 'no payload in the template'
psize, = struct.unpack_from('<I', kfield, i + 4)
assert kfield[i + 8 + psize:].strip(b'\0') == b'', 'something after the payload'

# the old payload's entries: keep loader.efi as it is
entries = {}
p, end = i + 8, i + 8 + psize
while p < end:
    name, sz, _ = struct.unpack_from('<16sII', kfield, p)
    name = name.rstrip(b'\0').decode()
    if not name:
        break
    entries[name] = kfield[p + 24:p + 24 + sz]
    p += 24 + sz + (-sz % 16)
print('template payload:', ', '.join('%s %d' % (k, len(v)) for k, v in entries.items()))

body = b''
def add(name, data):
    global body
    body += struct.pack('<16sII', name.encode(), len(data), 0) + data + b'\0' * (-len(data) % 16)

import os
loader = os.environ.get('LOADER')
add('loader.efi', open(loader, 'rb').read() if loader else entries['loader.efi'])
print('loader.efi:', loader or 'the template\'s')
add('kernel', open(kernel, 'rb').read())
add('ramdisk', open(ramdisk, 'rb').read())
add('resident', open(resident, 'rb').read())
add('cmdline', cmdline.encode() + b'\0')
body += struct.pack('<16sII', b'', 0, 0)
payload = MAGIC + struct.pack('<I', len(body)) + body

assert len(payload) <= 0x04000000 - 0x1000, 'payload over PAYLOAD_MAX'
fd = kfield[:i]
if os.environ.get('PMIC_FIX') == '1':
    fd = pmic_fix(fd)
    assert len(fd) == i
newblob = fd + payload
newblob += b'\0' * (-len(newblob) % 16)
newk = gzip.compress(newblob, 6) + dtb
hdr = bytearray(img[:PAGE])
struct.pack_into('<I', hdr, 8, len(newk))
s = hashlib.sha1()
for b in (newk, rfield, b''):
    s.update(b)
    s.update(struct.pack('<I', len(b)))
rd, = struct.unpack_from('<I', hdr, 1632)
s.update(b'')
s.update(struct.pack('<I', rd))
hdr[576:608] = s.digest() + b'\0' * 12

pad = lambda b: b + b'\0' * (-len(b) % PAGE)
data = bytes(hdr) + pad(newk) + pad(rfield)
assert len(data) <= 64 << 20, 'more than the 64 MB boot partition'
open(out, 'wb').write(data)
print('%s: %d bytes (%.1f MB of 64), payload %d bytes' % (out, len(data), len(data) / 2**20, len(payload)))
