#!/usr/bin/env python3
"""Disassemble Thumb address ranges, resolving literal loads (needs capstone).

  thumbdis.py APP.bin 0x01018000 START-END [...]     hex addresses
"""
import sys,struct,re
from capstone import *
f,base=sys.argv[1],int(sys.argv[2],16); d=open(f,'rb').read()
md=Cs(CS_ARCH_ARM,CS_MODE_THUMB)
for rng in sys.argv[3:]:
    a,b=[int(x,16) for x in rng.split('-')]; print('-----',rng); pc=a
    while pc<b:
        i=next(md.disasm(d[pc-base:pc-base+4],pc),None)
        if not i: print(hex(pc),'.short',d[pc-base:pc-base+2].hex()); pc+=2; continue
        n=''; m=re.search(r'\[pc, #(\w+)\]',i.op_str)
        if m:
            t=((pc+4)&~3)+int(m[1],0)
            if t-base+4<=len(d):
                v=struct.unpack_from('<I',d,t-base)[0]; n=f' ; ={v:#x}'
                if base<=v<base+len(d):
                    s=d[v-base:v-base+40].split(b'\0')[0]
                    if len(s)>4 and all(9<=c<127 for c in s): n+=' '+repr(s.decode())
        print(f'{pc:x} {i.mnemonic} {i.op_str}{n}'); pc+=i.size
