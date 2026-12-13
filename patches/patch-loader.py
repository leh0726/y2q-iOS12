#!/usr/bin/env python3
"""Apply the y2q iOS 12 patches to xnuloader's loader.efi.

usage: patch-loader.py IN OUT

IN   loader.efi (sha256 e69a8652...), the XNU loader the boot image carries. Not published here.
OUT  the loader the boot image uses (sha256 ee94f09b...).

- darwin's first LBA (u64 at file 0xb550): 28904192 -> 3015168, like the kernel (patch-kernel.py).
  Its last LBA (0xb558, 62458874) is unchanged.
- The product node of the device tree the loader builds has a table of 61 properties
  {char *name, u32 value offset, u32 length} at file 0xba30, values at file 0xb8b0.
  It had no `home-button-type`, so iOS took the phone for one with a home button (keyboard of the
  older iPhones, low and too small). The `hearingaid-low-energy-audio` entry is renamed to
  `home-button-type` (string at file 0xcd78) and its value (at 0xb8b0 + 0x80) set to 2, iPhone X's.
- That was not enough: MobileGestalt reads HomeButtonType from IODeviceTree:/buttons, a node the loader
  does not make. Its small root node `defaults` (string at 0xc8d8), whose one property `kern.vm_compressor`
  (0xca98) already has the value 2, becomes `buttons` with `home-button-type`. The kernel stops looking in
  /defaults (patch-kernel.py) and gets vm_compressor=2 as a boot-arg.
- `closed-loop` in /product/haptics (0xcc18) becomes `no-haptics`: with it, every app's UIKit plays
  haptic feedback through mediaserverd's haptic server, which never answers, and each switch or slider
  waited 2 s for it. (MobileGestalt's cache on /var may still hold the old answer: wifi12.c removes it.)
"""
import hashlib
import struct
import sys

IN_SHA = 'e69a865223981d30b35ab01c35dcc160316f67faaee0d2da02e700f96843dbec'
OUT_SHA = 'ee94f09bdf81b9dc05f37053fd098538ee2ca3f80599ca87f81a1b5023682edb'


def main():
    src, dst = sys.argv[1:3]
    d = bytearray(open(src, 'rb').read())
    if hashlib.sha256(d).hexdigest() != IN_SHA:
        sys.exit('patch-loader: %s is not the expected loader.efi' % src)
    assert struct.unpack_from('<QQ', d, 0xb550) == (28904192, 62458874)
    struct.pack_into('<Q', d, 0xb550, 3015168)
    assert d[0xcd78:0xcd78 + 28] == b'hearingaid-low-energy-audio\0'
    d[0xcd78:0xcd78 + 28] = b'home-button-type'.ljust(28, b'\0')
    assert struct.unpack_from('<I', d, 0xb8b0 + 0x80)[0] == 1
    struct.pack_into('<I', d, 0xb8b0 + 0x80, 2)
    assert d[0xc8d8:0xc8e1] == b'defaults\0'
    d[0xc8d8:0xc8e1] = b'buttons\0\0'
    assert d[0xca98:0xcaab] == b'kern.vm_compressor\0'
    d[0xca98:0xcaab] = b'home-button-type\0\0\0'
    assert d[0xcc18:0xcc24] == b'closed-loop\0'
    d[0xcc18:0xcc24] = b'no-haptics\0\0'
    assert hashlib.sha256(d).hexdigest() == OUT_SHA
    open(dst, 'wb').write(d)
    print('%s: ok' % dst)


if __name__ == '__main__':
    main()
