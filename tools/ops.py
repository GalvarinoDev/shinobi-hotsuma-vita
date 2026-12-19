import struct, sys, collections
d = open(sys.argv[1],'rb').read()
F=[l.split(None,2) for l in open(sys.argv[2])]
H=collections.Counter(); ex={}
names={}
for a,s,n in F:
    a=int(a,16); s=int(s)
    if not 0x180000<=a<0x482780: continue
    for p in range(a,a+s&~3,4):
        i,=struct.unpack_from('<I',d,p-0x180000+0x100); op=i>>26; fn=i&63
        if op==0:k=('SPEC',fn)
        elif op==1:k=('REGIMM',i>>16&31)
        elif op==16:k=('COP0',i>>21&31,fn if i>>25&1 else 0)
        elif op==17:
            r=i>>21&31;k=('COP1',r,fn if r in(16,20) else (i>>16&3 if r==8 else 0))
        elif op==18:
            r=i>>21&31
            k=('COP2',r) if r<16 else ('VU',fn if fn<60 else 64+((i>>6&31)<<2|fn&3), )
        elif op==28:
            k=('MMI',fn,i>>6&31) if fn in(8,9,40,41) else ('MMI',fn)
        else:k=('OP',op)
        H[k]+=1; ex.setdefault(k,n.strip())
for k in sorted(H,key=str): print(k,H[k],ex[k])
