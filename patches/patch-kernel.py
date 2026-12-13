#!/usr/bin/env python3
"""Apply the y2q iOS 12 kernel patches to the MMIO-patched development kernel.

usage: patch-kernel.py IN OUT

IN   mach.development.bcm2837.noaging.mmio (sha256 80e51e5d...: the port's own XNU 8796 build, run through
     mmio-patch.py). The kernel binary is not published here.
OUT  the kernel the boot image uses (sha256 6c055fcb...).

Every patch checks the bytes it replaces, so a different kernel is refused instead of broken.
File offsets; __TEXT_EXEC is at file 0x2ac000 = VA 0xfffffff0072b0000.
"""
import hashlib
import sys

IN_SHA = '80e51e5da8d4f5c6044a9ce1e22a4fc1bed1c146f04db2677e5399f791f3fcea'
OUT_SHA = '6c055fcb89ae615888b8bd4f6f85b7481e0e5234136c820d2b001b3a568b4007'

PATCHES = [
    # ufs_darwin_place(): darwin = LBA 3015168..62458874 (all of Android's old userdata), not 28904192 + 33554683
    (0x4ed6dc, '681f8052', '683f8152', 'movz w8, #0xfb  -> #0x9fb    (darwin blocks 59443707, low half)'),
    (0x4ed6e0, '0840a072', '6871a072', 'movk w8, #0x200 -> #0x38b    (darwin blocks, high half)'),
    (0x4ed6e4, '09608152', '09408052', 'movz w9, #0xb00 -> #0x200    (darwin first LBA 3015168, low half)'),
    (0x4ed6e8, '2937a072', 'c905a072', 'movk w9, #0x1b9 -> #0x2e     (darwin first LBA, high half)'),
    # reboot_kernel(): slide-to-power-off hung; see docs/NOTES.md ("Power off")
    (0x858a2c, '48020034', '12000014', 'cbz w8 -> b: do not wait for the swap-file threads (they never end)'),
    (0x858bb8, 'a656f497', '1f2003d5', 'bl vfs_unmountall(system) -> nop: unmounting the read-only system hung'),
    (0x858c80, 'b056f797', '1f2003d5', 'bl if_down_all -> nop'),
]

# The device tree's /defaults node is looked up in four places, and pmap's lookup asserts that it is there
# ("err == kSuccess"). The loader's /defaults node becomes /buttons (patch-loader.py: iOS reads the home button
# type there), so the four look in /chosen instead, which is always there and has none of their properties:
# each takes its default. The one value /defaults had, kern.vm_compressor = 2, comes from boot-arg
# vm_compressor=2 instead.
STRINGS = [0x9ca46, 0xc00550, 0xc015d0, 0xc06af8]


def main():
    src, dst = sys.argv[1:3]
    d = bytearray(open(src, 'rb').read())
    if hashlib.sha256(d).hexdigest() != IN_SHA:
        sys.exit('patch-kernel: %s is not the expected input kernel' % src)
    for off, old, new, what in PATCHES:
        assert d[off:off + 4].hex() == old, hex(off)
        d[off:off + 4] = bytes.fromhex(new)
        print('%#x  %s' % (off, what))
    for off in STRINGS:
        assert d[off:off + 10] == b'/defaults\0', hex(off)
        d[off:off + 10] = b'/chosen\0\0\0'
        print('%#x  "/defaults" -> "/chosen"' % off)
    assert hashlib.sha256(d).hexdigest() == OUT_SHA
    open(dst, 'wb').write(d)
    print('%s: ok' % dst)


if __name__ == '__main__':
    main()
