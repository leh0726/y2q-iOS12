#!/usr/bin/env python3
"""glslots12.py CACHE OLD_SLOTS OUT: the iOS 12 OpenGLES function table, read off the gl* stubs of the shared cache."""
import mmap,struct,sys
F=open(sys.argv[1],'rb'); m=mmap.mmap(F.fileno(),0,access=mmap.ACCESS_READ)
map_off,map_n,img_off,img_n=struct.unpack_from('<IIII',m,0x10)
maps=[struct.unpack_from('<QQQ',m,map_off+32*i) for i in range(map_n)]
def off(va):
    for a,sz,o in maps:
        if a<=va<a+sz: return o+va-a
def cstr(o): return m[o:m.find(b'\0',o)].decode()
syms={}
for i in range(img_n):
    addr,_,_,poff=struct.unpack_from('<QQQI',m,img_off+32*i)
    if not cstr(poff).endswith('OpenGLES.framework/OpenGLES'): continue
    hdr=off(addr); ncmds=struct.unpack_from('<I',m,hdr+16)[0]; p=hdr+32
    for _ in range(ncmds):
        cmd,size=struct.unpack_from('<II',m,p)
        if cmd==2:
            so,ns,st,_=struct.unpack_from('<IIII',m,p+8)
            for k in range(ns):
                sx,t,sec,d,v=struct.unpack_from('<IBBHQ',m,so+16*k)
                n=cstr(st+sx)
                if n.startswith('_gl') and (t&0x0e)==0x0e: syms[n[1:]]=v
        p+=size
res={}
for n,v in syms.items():
    ins=struct.unpack('<16I',m[off(v):off(v)+64])
    if ins[0]!=0xd53bd068: continue
    found=[]
    for w in ins[3:16]:
        if (w&0xffc00000)==0xf9400000 and ((w>>5)&31)==8: found.append((w&31,((w>>10)&0xfff)*8))
        if (w&0xfffffc1f)==0xd61f0000: break
    ent=[i for r,i in found if r!=8]; ctx=[i for r,i in found if r==8]
    if ent: res[n]=(ent[0],ctx[0] if ctx else None)
print('functions',len(syms),'decoded',len(res),'context offsets',{c for e,c in res.values()})
old={}
for l in open(sys.argv[2]):
    l=l.replace('\r','').split()
    if l and l[0].startswith('0x'): old[l[2]]=(int(l[0],16),l[1])
diff=[(n,hex(old[n][0]),hex(res[n][0])) for n in old if n in res and res[n][0]!=old[n][0]+0x20]
print('iOS 16 entries',len(old),'not at +0x20:',len(diff),diff[:20])
print('not in iOS 12:',[n for n in old if n not in res])
with open(sys.argv[3],'w') as f:
    f.write('# iOS 12.4.1 (16G102) OpenGLES: entry offsets, read by gpu12/gl/glslots12.py (context at +0x20)\n')
    for n,(e,c) in sorted(res.items(),key=lambda x:x[1][0]):
        f.write('%#06x %s %s\n'%(e,old.get(n,(0,'-'))[1],n))
