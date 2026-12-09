#!/usr/bin/env python3
"""Name the addresses of a crash line against an arm64 dyld shared cache (the iOS 12 one: dyld_v1).

usage: symbolicate.py CACHE SLIDE ADDR [ADDR ...]
  SLIDE and ADDR in hex, as the kernel's "crash:" lines print them (cache slide 0x..., pc 0x..., called from ...).
Prints, for each address, the library and the nearest symbol at or below it (exported or local).
"""
import mmap
import struct
import sys

LC_SEGMENT_64, LC_SYMTAB = 0x19, 0x2

path, slide = sys.argv[1], int(sys.argv[2], 16)
addrs = [int(a, 16) for a in sys.argv[3:]]
f = open(path, 'rb')
m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)

map_off, map_n, img_off, img_n = struct.unpack_from('<IIII', m, 0x10)
mappings = [struct.unpack_from('<QQQ', m, map_off + 32 * i) for i in range(map_n)]


def to_file(va):
    for addr, size, off in mappings:
        if addr <= va < addr + size:
            return off + va - addr
    return None


def cstr(off):
    return m[off:m.find(b'\0', off)].decode('utf-8', 'replace')


images = []
for i in range(img_n):
    addr, _mt, _ino, poff = struct.unpack_from('<QQQI', m, img_off + 32 * i)
    images.append((addr, cstr(poff)))

# local symbols (stripped out of the dylibs into one area): offset/size at 0x48 in the header
local_off, local_size = struct.unpack_from('<II', m, 0x48)
locals_by_dylib = {}
if local_off:
    nl_off, nl_n, str_off, str_size, ent_off, ent_n = struct.unpack_from('<IIIIII', m, local_off)
    for i in range(ent_n):
        dylib_off, start, count = struct.unpack_from('<III', m, local_off + ent_off + 12 * i)
        locals_by_dylib[dylib_off] = (local_off + nl_off, start, count, local_off + str_off)


def text_range(hdr):
    ncmds = struct.unpack_from('<I', m, hdr + 16)[0]
    p, rng, symtab = hdr + 32, None, None
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', m, p)
        if cmd == LC_SEGMENT_64 and m[p + 8:p + 24].rstrip(b'\0') == b'__TEXT':
            vm, vs = struct.unpack_from('<QQ', m, p + 24)
            rng = (vm, vm + vs)
        elif cmd == LC_SYMTAB:
            symtab = struct.unpack_from('<IIII', m, p + 8)
        p += size
    return rng, symtab


def nearest(syms, va):
    best = None
    for name, value in syms:
        if value <= va and (best is None or value > best[1]):
            best = (name, value)
    return best


def symbols(nl, first, count, strtab):
    out = []
    for i in range(first, first + count):
        strx, ntype, sect, _desc, value = struct.unpack_from('<IBBHQ', m, nl + 16 * i)
        if ntype & 0x0e == 0x0e and sect and value:
            out.append((cstr(strtab + strx), value))
    return out


for a in addrs:
    va = a - slide
    found = None
    for addr, name in images:
        hdr = to_file(addr)
        rng, symtab = text_range(hdr)
        if rng and rng[0] <= va < rng[1]:
            found = (addr, name, hdr, symtab)
            break
    if not found:
        print('0x%x (0x%x): not in the cache' % (a, va))
        continue
    addr, name, hdr, symtab = found
    syms = []
    if symtab:
        symoff, nsyms, stroff, _ = symtab
        syms += symbols(symoff, 0, nsyms, stroff)
    if hdr in locals_by_dylib:
        nl, start, count, strtab = locals_by_dylib[hdr]
        syms += symbols(nl, start, count, strtab)
    hit = nearest(syms, va)
    lib = name.rsplit('/', 1)[-1]
    if hit:
        print('0x%x  %-28s %s + 0x%x' % (a, lib, hit[0], va - hit[1]))
    else:
        print('0x%x  %-28s +0x%x' % (a, lib, va - addr))
