#!/usr/bin/env python3
"""Add a 32-bit MMIO read/write to the iOS 12 kernel, reachable from user space as framebuffer selector 120.

usage: mmio-patch.py IN-KERNEL OUT-KERNEL

IOMobileFramebufferUserClient::externalMethod(this, selector, args, ...) gets, at its first instruction, a
branch to a stub put over iokit_symbol_basic_test (a test function only a debug sysctl calls, 0x150 bytes).
The stub: selector 120 with 3 scalar inputs [op, address, value]:
  op 2: map the physical range starting at address's page, value bytes long (ml_io_map), once: the kernel
        virtual address comes back in scalar output 0. (ml_io_unmap of such a mapping panics -- "Attempting
        to remove permanent VM map entry" -- so the caller keeps it and maps each range only once.)
  op 0: read 32 bits at the kernel virtual address; op 1: write value there, then read it back.
The value read (or the mapping) is returned in scalar output 0 (kIOReturnSuccess). This hands whoever
holds a framebuffer connection (backboardd) kernel memory access: a development kernel only. Any other selector runs
the displaced first instruction and goes on at the second one, as before.
For the display power work (DSI commands to the panel) done from user space; see IOS12_NOTES.md.
"""
import os
import struct
import subprocess
import sys
import tempfile

TEXT_FILEOFF, TEXT_VA = 2801664, 0xfffffff0072b0000          # __TEXT_EXEC
EXTERNAL_METHOD = 0xfffffff007a6465c
CAVE, CAVE_SIZE = 0xfffffff0079dfcd0, 0x150                  # iokit_symbol_basic_test
ML_IO_MAP = 0xfffffff00748711c
ML_IO_UNMAP = 0xfffffff0074879f8
ML_IO_READ32 = 0xfffffff007314918
ML_IO_WRITE32 = 0xfffffff007314c70
SELECTOR = 120

ASM = f"""
.text
.globl _stub
_stub:
  cmp w1, #{SELECTOR}
  b.ne orig
  stp x29, x30, [sp, #-0x40]!
  mov x29, sp
  stp x19, x20, [sp, #0x10]
  stp x21, x22, [sp, #0x20]
  stp x23, x24, [sp, #0x30]
  mov x19, x2
  ldr w9, [x19, #0x28]
  cmp w9, #3
  b.lo bad
  ldr x9, [x19, #0x20]
  ldr x20, [x9]
  ldr x21, [x9, #8]
  ldr x22, [x9, #0x10]
  cmp x20, #2
  b.eq do_map
  cbz x20, do_read
  mov x0, x21
  mov w1, w22
  bl ext_write32
do_read:
  mov x0, x21
  bl ext_read32
  mov w22, w0
  b give
do_map:
  and x0, x21, #0xfffffffffffff000
  mov x1, x22
  bl ext_map
  cbz x0, bad
  mov x22, x0
give:
  ldr w9, [x19, #0x50]
  cbz w9, ok
  ldr x9, [x19, #0x48]
  str x22, [x9]
  mov w9, #1
  str w9, [x19, #0x50]
ok:
  mov w0, #0
  b out
bad:
  mov w0, #0x2c2
  movk w0, #0xe000, lsl #16
out:
  ldp x23, x24, [sp, #0x30]
  ldp x21, x22, [sp, #0x20]
  ldp x19, x20, [sp, #0x10]
  ldp x29, x30, [sp], #0x40
  ret
orig:
  sub sp, sp, #0xd0
  b ext_back
ext_map: brk #1
ext_write32: brk #2
ext_read32: brk #3
ext_unmap: brk #4
ext_back: brk #5
"""


def assemble():
    d = tempfile.mkdtemp()
    open(f'{d}/s.s', 'w').write(ASM)
    subprocess.check_call(['clang', '-target', 'arm64-apple-ios12.0', '-c', f'{d}/s.s', '-o', f'{d}/s.o'],
                          stderr=subprocess.DEVNULL)
    out = subprocess.check_output(['otool', '-t', '-X', f'{d}/s.o']).decode().split()
    words = []
    for tok in out:
        if len(tok) == 8 and all(c in '0123456789abcdef' for c in tok):
            words.append(int(tok, 16))
    return words


def branch(at, to, link):
    off = (to - at) // 4
    assert -(1 << 25) <= off < (1 << 25)
    return (0x94000000 if link else 0x14000000) | (off & 0x3ffffff)


def main():
    src, dst = sys.argv[1], sys.argv[2]
    k = bytearray(open(src, 'rb').read())
    words = assemble()
    # the five placeholders (brk #1..#5) are the last five words: where the calls and the way back go
    brks = {0xd4200020: ML_IO_MAP, 0xd4200040: ML_IO_WRITE32, 0xd4200060: ML_IO_READ32, 0xd4200080: ML_IO_UNMAP,
            0xd42000a0: EXTERNAL_METHOD + 4}
    pos = {w: i for i, w in enumerate(words) if w in brks}
    assert len(pos) == 5, [hex(w) for w in words[-6:]]
    body = words[:min(pos.values())]
    for i, w in enumerate(body):
        at = CAVE + 4 * i
        if w & 0xfc000000 in (0x94000000, 0x14000000):          # bl / b to a placeholder: point it at the real place
            off = w & 0x3ffffff
            if off & (1 << 25):
                off -= 1 << 26
            target_index = i + off
            if target_index in pos.values():
                placeholder = words[target_index]
                body[i] = branch(at, brks[placeholder], (w & 0xfc000000) == 0x94000000)
    assert 4 * len(body) <= CAVE_SIZE, len(body)
    # the displaced first instruction must be what the stub replays
    first_off = TEXT_FILEOFF + EXTERNAL_METHOD - TEXT_VA
    first = struct.unpack_from('<I', k, first_off)[0]
    assert first == 0xd10343ff, hex(first)                       # sub sp, sp, #0xd0
    cave_off = TEXT_FILEOFF + CAVE - TEXT_VA
    for i, w in enumerate(body):
        struct.pack_into('<I', k, cave_off + 4 * i, w)
    for i in range(len(body), CAVE_SIZE // 4):
        struct.pack_into('<I', k, cave_off + 4 * i, 0xd4200000)  # brk #0 in the rest
    struct.pack_into('<I', k, first_off, branch(EXTERNAL_METHOD, CAVE, False))
    open(dst, 'wb').write(k)
    print(f'{dst}: stub of {len(body)} instructions at {CAVE:#x}; externalMethod now begins with b {CAVE:#x}')


if __name__ == '__main__':
    main()
