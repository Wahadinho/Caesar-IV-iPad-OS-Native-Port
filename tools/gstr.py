"""Print the strings at game addresses: gstr.py <hex>..."""
import os,sys,re
d=open(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),'work/lift/C4l.exe'),'rb').read()
for a in sys.argv[1:]:
    o=int(a,16)-0x400000; b=d[o:o+300]
    w=re.match(rb'(?:[\x09\x0a\x0d\x20-\x7e]\x00)+',b); s=re.match(rb'[\x09\x0a\x0d\x20-\x7e]+',b)
    print(a, repr(w[0].decode('utf-16le')) if w and len(w[0])>2 else repr(s[0].decode()) if s else b[:16].hex())
