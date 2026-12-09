#!/usr/bin/env python3
"""Print an HFS+ volume header (the 4096-byte block 0 of the volume) read from stdin or a file."""
import struct, sys, datetime
b = open(sys.argv[1], 'rb').read(4096) if len(sys.argv) > 1 else sys.stdin.buffer.read(4096)
h = b[1024:1536]
sig, ver, attr, lmv = struct.unpack_from('>2sHI4s', h, 0)
jib, cre, mod, bak, chk, files, folders, bsz, total, free = struct.unpack_from('>IIIIIIIIII', h, 12)
wc, = struct.unpack_from('>I', h, 68)
t = lambda s: (datetime.datetime(1904, 1, 1) + datetime.timedelta(seconds=s)).isoformat()
print(f'{sig} v{ver} attr {attr:#x} (unmounted bit {bool(attr & 0x100)}, journaled {bool(attr & 0x2000)}) '
      f'last mounted by {lmv} modified {t(mod)} files {files} folders {folders} free {free}/{total} writes {wc}')
