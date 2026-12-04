import sys
s,e=int(sys.argv[2],16),int(sys.argv[3],16)
for l in open(sys.argv[1]):
    try: a=int(l[:6],16)
    except: continue
    if s<=a<e: print(l.rstrip()[:110])
