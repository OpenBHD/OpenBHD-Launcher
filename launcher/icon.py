"""Make a small 32-bit sight icon using the launcher colors."""
from struct import pack
from pathlib import Path
pixels = bytearray()
for y in reversed(range(32)):
    for x in range(32):
        a, b = abs(x-15.5), abs(y-15.5)
        mark = (8 < (a*a+b*b)**0.5 < 10 or
                (min(a,b)<1 and 6<max(a,b)<14) or max(a,b)<2)
        pixels.extend((80,182,243,255) if mark else (42,42,32,255))
dib = pack('<IIIHH6I',40,32,64,1,32,0,len(pixels),0,0,0,0)+pixels+bytes(128)
Path('coop.ico').write_bytes(pack('<HHH4BHHII',0,1,1,32,32,0,0,1,32,len(dib),22)+dib)
