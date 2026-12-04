#!/usr/bin/env python3
"""Minimal classic Mac OS resource-fork parser (AppleDouble or raw).

Usage: rsrcdump.py FILE.rsrc [outdir]
Lists resources; if outdir given, writes each as outdir/TYPE_ID[_name].bin
"""
import struct, sys, os

def load_fork(path):
    d = open(path, 'rb').read()
    if d[:4] == b'\x00\x05\x16\x07':  # AppleDouble
        n = struct.unpack('>H', d[24:26])[0]
        for i in range(n):
            eid, off, ln = struct.unpack('>III', d[26+12*i:38+12*i])
            if eid == 2:
                return d[off:off+ln]
        raise ValueError('no resource fork entry')
    return d

def parse(fork):
    doff, moff, dlen, mlen = struct.unpack('>IIII', fork[:16])
    m = fork[moff:moff+mlen]
    tl_off, nl_off = struct.unpack('>HH', m[24:28])
    ntypes = struct.unpack('>H', m[tl_off:tl_off+2])[0] + 1
    out = []
    for t in range(ntypes):
        e = tl_off + 2 + 8*t
        rtype = m[e:e+4].decode('mac_roman')
        cnt, ref = struct.unpack('>HH', m[e+4:e+8])
        for r in range(cnt+1):
            re_ = tl_off + ref + 12*r
            rid, noff, attr_off = struct.unpack('>hHI', m[re_:re_+8])
            attr = attr_off >> 24; off = attr_off & 0xffffff
            name = None
            if noff != 0xffff:
                p = nl_off + noff
                name = m[p+1:p+1+m[p]].decode('mac_roman')
            ln = struct.unpack('>I', fork[doff+off:doff+off+4])[0]
            data = fork[doff+off+4:doff+off+4+ln]
            out.append((rtype, rid, name, attr, data))
    return out

if __name__ == '__main__':
    res = parse(load_fork(sys.argv[1]))
    od = sys.argv[2] if len(sys.argv) > 2 else None
    if od: os.makedirs(od, exist_ok=True)
    for rtype, rid, name, attr, data in res:
        print(f'{rtype!r:8} {rid:6} {len(data):7}  attr={attr:02x}  {name or ""}')
        if od:
            safe = rtype.replace('/', '_').replace(' ', '_').replace('#','N')
            with open(os.path.join(od, f'{safe}_{rid}.bin'), 'wb') as f:
                f.write(data)
