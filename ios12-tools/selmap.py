#!/usr/bin/env python3
"""selmap.py CACHE LIBPATH-SUBSTR TEXTBASE DISASM: which exported function of a cache library calls IOKit with which selector."""
import mmap,struct,sys,re
cache,lib,BASE,dis=sys.argv[1],sys.argv[2],int(sys.argv[3],16),sys.argv[4]
f=open(cache,'rb'); m=mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ)
map_off,map_n,img_off,img_n=struct.unpack_from('<IIII',m,0x10)
maps=[struct.unpack_from('<QQQ',m,map_off+32*i) for i in range(map_n)]
def off(va):
    for a,sz,o in maps:
        if a<=va<a+sz: return o+va-a
def cstr(o): return m[o:m.find(b'\0',o)].decode('utf-8','replace')
def follow(t):
    o=off(t)
    if o is None: return t
    ins=[struct.unpack_from('<I',m,o+4*k)[0] for k in range(3)]
    if ins[0]&0x9F00001F==0x90000010 and ins[2]==0xd61f0200 and ins[1]&0xFFC003FF==0xF9400210:
        imm=((ins[0]>>29)&3)|(((ins[0]>>5)&0x7FFFF)<<2)
        if imm&(1<<20): imm-=1<<21
        ptr=(t&~0xfff)+(imm<<12)+((ins[1]>>10)&0xfff)*8
        po=off(ptr)
        return struct.unpack_from('<Q',m,po)[0]&0xFFFFFFFFFF if po else t
    return t
IOK={0x181123f48:'CallMethod',0x1811241e8:'CallScalarMethod',0x18112416c:'CallStructMethod',0x1811242cc:'Trap1'}
syms=[]
for i in range(img_n):
    addr,_,_,poff=struct.unpack_from('<QQQI',m,img_off+32*i)
    if lib not in cstr(poff): continue
    hdr=off(addr); ncmds=struct.unpack_from('<I',m,hdr+16)[0]; p=hdr+32
    for _ in range(ncmds):
        cmd,sz=struct.unpack_from('<II',m,p)
        if cmd==2:
            so,ns,st,_=struct.unpack_from('<IIII',m,p+8)
            for k in range(ns):
                sx,t,sc,d,v=struct.unpack_from('<IBBHQ',m,so+16*k)
                if sc and v: syms.append((v,cstr(st+sx)))
        p+=sz
# exported names from the export trie (LC_DYLD_INFO(_ONLY) = 0x22 / 0x80000022)
def uleb(b,i):
    r=s_=0
    while True:
        x=b[i]; i+=1; r|=(x&0x7f)<<s_; s_+=7
        if x<0x80: return r,i
for i in range(img_n):
    addr,_,_,poff=struct.unpack_from('<QQQI',m,img_off+32*i)
    if lib not in cstr(poff): continue
    hdr=off(addr); ncmds=struct.unpack_from('<I',m,hdr+16)[0]; p=hdr+32
    for _ in range(ncmds):
        cmd,sz=struct.unpack_from('<II',m,p)
        if cmd in (0x22,0x80000022):
            eo,es=struct.unpack_from('<II',m,p+40)
            trie=m[eo:eo+es]
            def walk(node,prefix):
                term,i=uleb(trie,node)
                if term:
                    flags,j=uleb(trie,i); v,_=uleb(trie,j)
                    syms.append((addr+v,prefix))
                i+=term; n=trie[i]; i+=1
                for _ in range(n):
                    e=trie.index(b'\0',i); edge=trie[i:e].decode(); i=e+1
                    child,i=uleb(trie,i); walk(child,prefix+edge)
            walk(0,'')
        p+=sz
syms=[x for x in syms if x[1]!='<redacted>']
syms.sort()
def name(va):
    best=None
    for v,n in syms:
        if v<=va: best=(v,n)
        else: break
    return best[1] if best else '?'
w1=None; out={}
for l in open(dis):
    mo=re.match(r'\s*([0-9a-f]+):\s+(\S+)\s*(.*)',l)
    if not mo: continue
    a=BASE+int(mo.group(1),16); op=mo.group(2); args=mo.group(3)
    mm=re.match(r'w1, (?:wzr, )?#(0x[0-9a-f]+|\d+)',args)
    if op in('mov','orr') and mm: w1=int(mm.group(1),0)
    elif args.startswith('w1,') or args.startswith('x1,'): w1='?'
    if op=='bl':
        mt=re.search(r'0x([0-9a-f]+)',args)
        t=(BASE+int(mt.group(1),16))&0xFFFFFFFFFFFFFFFF
        r=follow(t)
        if r in IOK: out.setdefault(str(w1),set()).add((name(a),IOK[r]))
        w1=None
for sel in sorted(out, key=lambda x:(not x.isdigit(), int(x) if x.isdigit() else 0)):
    print(sel, ', '.join('%s(%s)'%x for x in sorted(out[sel])))
