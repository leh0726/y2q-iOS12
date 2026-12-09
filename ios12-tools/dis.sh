#!/bin/bash
# dis.sh ADDR LEN: disassemble LEN bytes of the iOS 12 shared cache at ADDR (hex, unslid)
S=${TMPDIR:-/tmp}
cd "$(dirname "$0")" && python3 -c "
import mmap,struct,sys
f=open('dsc_arm64','rb'); m=mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ)
map_off,map_n=struct.unpack_from('<II',m,0x10)
maps=[struct.unpack_from('<QQQ',m,map_off+32*i) for i in range(map_n)]
a=int('$1',16); n=int('$2',0)
for x,sz,o in maps:
    if x<=a<x+sz: open('$S/d.bin','wb').write(m[o+a-x:o+a-x+n])
" && cd $S && printf '.text\n.globl _f\n_f:\n.incbin "d.bin"\n' > d.s && clang -target arm64-apple-ios12.0 -c d.s -o d.o 2>/dev/null && objdump -d --no-show-raw-insn d.o | awk 'NR>6' | python3 -c "
import sys,re
B=int('$1',16)
for l in sys.stdin:
    mo=re.match(r'\s*([0-9a-f]+):\s*(.*)',l)
    if not mo: continue
    t=mo.group(2)
    t=re.sub(r'0x([0-9a-f]+) <[^>]*>', lambda q: hex((B+int(q.group(1),16))&0xFFFFFFFFFFFFFFFF), t)
    print(hex(B+int(mo.group(1),16)), t)
"
