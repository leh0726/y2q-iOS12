#!/usr/bin/env python3
"""Name addresses in an arm64 (not arm64e) dyld_v1 shared cache by the Objective-C methods whose code
holds them, for the libraries whose own symbols say only <redacted>.

usage: objcnames.py CACHE SLIDE ADDR [ADDR ...]   (hex, as the kernel's crash: lines print them)
"""
import mmap
import struct
import sys

LC_SEGMENT_64 = 0x19
PTR_MASK = 0xFFFFFFFFFF  # slide info v2 keeps the rebase chain in the high bits

path, slide = sys.argv[1], int(sys.argv[2], 16)
addrs = [int(a, 16) - slide for a in sys.argv[3:]]
f = open(path, 'rb')
m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
map_off, map_n, img_off, img_n = struct.unpack_from('<IIII', m, 0x10)
maps = [struct.unpack_from('<QQQ', m, map_off + 32 * i) for i in range(map_n)]


def off(va):
    for a, sz, o in maps:
        if a <= va < a + sz:
            return o + va - a
    return None


def u64(va):
    o = off(va)
    return None if o is None else struct.unpack_from('<Q', m, o)[0] & PTR_MASK


def cstr_va(va):
    o = off(va)
    return '?' if o is None else m[o:m.find(b'\0', o)].decode('utf-8', 'replace')


def segments(hdr):
    ncmds = struct.unpack_from('<I', m, hdr + 16)[0]
    p, text, sects = hdr + 32, None, {}
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', m, p)
        if cmd == LC_SEGMENT_64:
            seg = m[p + 8:p + 24].rstrip(b'\0').decode()
            vm, vs = struct.unpack_from('<QQ', m, p + 24)
            if seg == '__TEXT':
                text = (vm, vm + vs)
            nsects = struct.unpack_from('<I', m, p + 64)[0]
            for s in range(nsects):
                q = p + 72 + 80 * s
                sname = m[q:q + 16].rstrip(b'\0').decode()
                saddr, ssize = struct.unpack_from('<QQ', m, q + 32)
                sects[sname] = (saddr, ssize)
        p += size
    return text, sects


def methods(list_va, owner, plus, out):
    if not list_va:
        return
    o = off(list_va)
    if o is None:
        return
    entsize, count = struct.unpack_from('<II', m, o)
    entsize &= 0xFFFC
    for i in range(count):
        e = list_va + 8 + entsize * i
        name, imp = u64(e), u64(e + 16)
        if imp:
            out.append((imp, '%s[%s %s]' % (plus, owner, cstr_va(name))))


def class_methods(cls, out):
    for meta, plus in ((False, '-'), (True, '+')):
        c = u64(cls + 0) if meta else cls
        if not c:
            continue
        ro = u64(c + 32)
        if not ro:
            continue
        ro &= ~7
        name = cstr_va(u64(ro + 24))
        methods(u64(ro + 32), name, plus, out)


def objc_imps(hdr):
    _text, sects = segments(hdr)
    out = []
    if '__objc_classlist' in sects:
        a, s = sects['__objc_classlist']
        for i in range(s // 8):
            cls = u64(a + 8 * i)
            if cls:
                class_methods(cls, out)
    if '__objc_catlist' in sects:
        a, s = sects['__objc_catlist']
        for i in range(s // 8):
            cat = u64(a + 8 * i)
            if not cat:
                continue
            cname = cstr_va(u64(cat))
            cls = u64(cat + 8)
            owner = '%s(%s)' % (class_name(cls), cname) if cls else '?(%s)' % cname
            methods(u64(cat + 16), owner, '-', out)
            methods(u64(cat + 24), owner, '+', out)
    return sorted(out)


def class_name(cls):
    ro = u64(cls + 32)
    return cstr_va(u64((ro & ~7) + 24)) if ro else '?'


images = []
for i in range(img_n):
    addr, _mt, _ino, poff = struct.unpack_from('<QQQI', m, img_off + 32 * i)
    images.append((addr, m[poff:m.find(b'\0', poff)].decode()))

cache = {}
for va in addrs:
    hit = None
    for addr, name in images:
        hdr = off(addr)
        text, _ = segments(hdr)
        if text and text[0] <= va < text[1]:
            hit = (hdr, name)
            break
    if not hit:
        print('0x%x: not in the cache' % (va + slide))
        continue
    hdr, name = hit
    if hdr not in cache:
        cache[hdr] = objc_imps(hdr)
    best = None
    for imp, label in cache[hdr]:
        if imp <= va:
            best = (imp, label)
        else:
            break
    lib = name.rsplit('/', 1)[-1]
    if best and va - best[0] < 0x4000:
        print('0x%x  %-14s %s + 0x%x' % (va + slide, lib, best[1], va - best[0]))
    else:
        print('0x%x  %-14s (no method within reach: a C function)' % (va + slide, lib))
