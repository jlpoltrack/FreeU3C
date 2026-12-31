#!/usr/bin/env python3
"""List peripheral addresses an app loads as literals, and where.

  lits.py APP.bin 0x01018000
"""
import sys,struct
from collections import Counter,defaultdict
f,base=sys.argv[1],int(sys.argv[2],16); d=open(f,'rb').read()
C=defaultdict(list)
for o in range(0,len(d)-1,2):
    h=struct.unpack_from('<H',d,o)[0]
    if h>>11==9:
        t=((o+4)&~3)+(h&255)*4
        if t+4<=len(d): C[struct.unpack_from('<I',d,t)[0]].append(base+o)
P=Counter()
for v,l in sorted(C.items()):
    if 0x20000<=v<0x30000 or base<=v<base+0x40000 or v<0x1000: continue
    r=v>>12
    if 0x000C0000<=v<0x00110000 or 0x40000000<=v<0x50000000 or 0xE0000000<=v<0xE0100000 or 0x01000000<=v<0x01100000: print(hex(v),len(l),[hex(x) for x in l[:5]])
