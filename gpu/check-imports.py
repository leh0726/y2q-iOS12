#!/usr/bin/env python3
"""check-imports.py CACHE DYLIB...: the symbols these dylibs import that no iOS 12 library they could bind to exports."""
import mmap,struct,subprocess,sys
F=open(sys.argv[1],'rb'); m=mmap.mmap(F.fileno(),0,access=mmap.ACCESS_READ)
map_off,map_n,img_off,img_n=struct.unpack_from('<IIII',m,0x10)
maps=[struct.unpack_from('<QQQ',m,map_off+32*i) for i in range(map_n)]
def off(va):
    for a,sz,o in maps:
        if a<=va<a+sz: return o+va-a
def cstr(o): return m[o:m.find(b'\0',o)].decode('utf-8','replace')
WANT=('/usr/lib/system/','/usr/lib/libc++','/usr/lib/libz','IOKit.framework','IOSurface.framework','CoreFoundation.framework','/usr/lib/libobjc','/usr/lib/libSystem')
have=set(); paths=[]
def uleb(b,p):
    r=s=0
    while True:
        x=b[p]; p+=1; r|=(x&0x7f)<<s; s+=7
        if x<0x80: return r,p
for i in range(img_n):
    addr,_,_,poff=struct.unpack_from('<QQQI',m,img_off+32*i); path=cstr(poff)
    if not any(w in path for w in WANT): continue
    paths.append(path)
    hdr=off(addr); ncmds=struct.unpack_from('<I',m,hdr+16)[0]; p=hdr+32; linkedit=None
    for _ in range(ncmds):
        cmd,size=struct.unpack_from('<II',m,p)
        if cmd==0x19 and m[p+8:p+18].rstrip(b'\0')==b'__LINKEDIT': linkedit=struct.unpack_from('<QQQ',m,p+24)
        if cmd in (0x80000022,0x22):
            eo,es=struct.unpack_from('<II',m,p+40)
            if es and linkedit:
                vm,vs,fo=linkedit; base=off(vm)-fo
                t=m[base+eo:base+eo+es]
                stack=[(0,b'')]
                while stack:
                    n,pre=stack.pop()
                    ts,q=uleb(t,n)
                    if ts: have.add(pre.decode('utf-8','replace'))
                    q+=ts; cnt=t[q]; q+=1
                    for _ in range(cnt):
                        e=t.index(b'\0',q); s=t[q:e]; q=e+1; ch,q=uleb(t,q); stack.append((ch,pre+s))
        p+=size
missing=set()
for d in sys.argv[2:]:
    for l in subprocess.run(['nm','-u',d],capture_output=True,text=True).stdout.split():
        if l not in have and l!='dyld_stub_binder': missing.add(l)
print('exports read from',len(paths),'libraries:',len(have)); print('missing:',sorted(missing))
