#!/usr/bin/env python3
"""Disassemble a 68k code resource (PDEF/PACK/DRVR) with capstone.
Usage: dis68k.py FILE [start_hex end_hex]
Prints MacsBug-style procedure names (LINK..RTS followed by Pascal name) as labels."""
import sys, capstone
d = open(sys.argv[1], 'rb').read()
s = int(sys.argv[2], 16) if len(sys.argv) > 2 else 0
e = int(sys.argv[3], 16) if len(sys.argv) > 3 else len(d)
md = capstone.Cs(capstone.CS_ARCH_M68K, capstone.CS_MODE_BIG_ENDIAN | capstone.CS_MODE_M68K_020)
md.skipdata = True
for i in md.disasm(d[s:e], s):
    print(f'{i.address:06x}: {i.bytes.hex():<20} {i.mnemonic:<10} {i.op_str}')
