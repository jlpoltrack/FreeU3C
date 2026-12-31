#!/usr/bin/env python3
"""Find and compare radio blobs in decrypted apps loaded at 0x01018000.

  blob.py APP.bin [...]
"""
import sys,struct,hashlib
base=0x01018000
def u16(d,o): return struct.unpack_from('<H',d,o)[0]
B={}
for f in sys.argv[1:]:
    d=open(f,'rb').read(); o=-1
    while (o:=d.find(b'\xaa\x55',o+1))>=0:
        if o<2: continue
        n=u16(d,o+2)
        if not 256<n<0xF000: continue
        p=o+4+n; recs=[]
        while p+6<=len(d) and d[p:p+2]==b'\xaa\x55':
            l,a=u16(d,p+2),u16(d,p+4)
            recs.append((l,a,d[p+6:p+6+l])); p+=6+l
        if len(recs)<1: continue
        uc=d[o+4:o+4+n]; B[f]=(uc,recs)
        ref=[hex(base+i) for i in range(0,len(d)-3,4) if struct.unpack_from('<I',d,i)[0] in (base+o-2,)]
        print(f,'blob @',hex(base+o-2),'hdr',d[o-2:o].hex(),'ucode',n,hashlib.sha256(uc).hexdigest()[:12],'recs',len(recs),'total',p-o+2,'refs',ref,'head',uc[:12].hex())
        print('   ',[(l,hex(a),x[:8].hex()) for l,a,x in recs[:40]])
k=list(B)
for i in range(len(k)):
    for j in range(i+1,len(k)):
        a,b=B[k[i]][0],B[k[j]][0]; m=min(len(a),len(b)); print(k[i],k[j],'same bytes %.0f%%'%(100*sum(x==y for x,y in zip(a,b))/m))
