#!/usr/bin/env python3
"""findsym.py CACHE LIBSUBSTR NAME...: addresses (unslid) of exported/local symbols in one cache library."""
import mmap, struct, sys
path, lib, names = sys.argv[1], sys.argv[2], set(sys.argv[3:])
f = open(path, 'rb'); m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
map_off, map_n, img_off, img_n = struct.unpack_from('<IIII', m, 0x10)
maps = [struct.unpack_from('<QQQ', m, map_off + 32 * i) for i in range(map_n)]
def off(va):
    for a, sz, o in maps:
        if a <= va < a + sz: return o + va - a
def cstr(o): return m[o:m.find(b'\0', o)].decode('utf-8', 'replace')
for i in range(img_n):
    addr, _, _, poff = struct.unpack_from('<QQQI', m, img_off + 32 * i)
    if lib not in cstr(poff): continue
    hdr = off(addr); ncmds = struct.unpack_from('<I', m, hdr + 16)[0]; p = hdr + 32
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', m, p)
        if cmd == 2:
            symoff, nsyms, stroff, _ = struct.unpack_from('<IIII', m, p + 8)
            for k in range(nsyms):
                strx, t, sect, d, v = struct.unpack_from('<IBBHQ', m, symoff + 16 * k)
                n = cstr(stroff + strx)
                if n in names: print(cstr(poff).rsplit('/',1)[-1], n, hex(v))
        p += size
