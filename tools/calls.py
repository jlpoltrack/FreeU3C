#!/usr/bin/env python3
"""List BL callers of the given functions, with nearby constant arguments.

  calls.py APP.bin 0x01018000 TARGET [...]           hex addresses
"""
import sys,struct
f,base=sys.argv[1],int(sys.argv[2],16); d=open(f,'rb').read()
T={int(x,16) for x in sys.argv[3:]}
for o in range(0,len(d)-3,2):
    a,b=struct.unpack_from('<HH',d,o)
    if a>>11==0x1e and b>>11==0x1f:
        off=((a&0x7ff)<<12)|((b&0x7ff)<<1)
        if off&(1<<22): off-=1<<23
        t=base+o+4+off
        if t in T:
            # nearest preceding movs r0..r2 immediates
            r={}
            for k in range(1,9):
                h=struct.unpack_from('<H',d,o-2*k)[0]
                if h>>11==4: r.setdefault((h>>8)&7,h&255)
            print(hex(base+o),'->',hex(t),{f'r{k}':hex(v) for k,v in sorted(r.items()) if k<4})
