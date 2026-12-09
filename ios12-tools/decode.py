#!/usr/bin/env python3
"""decode.py CACHE ADDR [N]: the movz/bl/b/ret of a cache function, with call targets followed through stubs."""
import mmap, struct, sys
f=open(sys.argv[1],'rb'); m=mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ)
map_off,map_n=struct.unpack_from('<II',m,0x10)
maps=[struct.unpack_from('<QQQ',m,map_off+32*i) for i in range(map_n)]
def off(va):
    for a,sz,o in maps:
        if a<=va<a+sz: return o+va-a
def follow(t):
    o=off(t); ins=[struct.unpack_from('<I',m,o+4*k)[0] for k in range(3)]
    if ins[0]&0x9F00001F==0x90000010 and ins[2]==0xd61f0200 and ins[1]&0xFFC003FF==0xF9400210:
        imm=((ins[0]>>29)&3)|(((ins[0]>>5)&0x7FFFF)<<2)
        if imm&(1<<20): imm-=1<<21
        ptr=(t&~0xfff)+(imm<<12)+((ins[1]>>10)&0xfff)*8
        return struct.unpack_from('<Q',m,off(ptr))[0]&0xFFFFFFFFFF
    return t
pc=int(sys.argv[2],16); n=int(sys.argv[3]) if len(sys.argv)>3 else 120
for k in range(n):
    a=pc+4*k; ins=struct.unpack_from('<I',m,off(a))[0]; note=''
    if ins&0x7F800000==0x52800000: note='movz w%d, #%d'%(ins&31,(ins>>5)&0xffff)
    elif ins&0x7C000000==0x14000000:
        imm=ins&0x3FFFFFF
        if imm&(1<<25): imm-=1<<26
        t=a+imm*4; note=('bl ' if ins&0x80000000 else 'b ')+hex(follow(t))
    elif ins==0xd65f03c0: note='ret'
    if note: print(hex(a),note)
