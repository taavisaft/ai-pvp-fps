"""Seamless aggregate asphalt; Python standard library only."""
from pathlib import Path
import math
import random
import struct
import zlib

rng = random.Random(1843)
size = 1024
pixels = bytearray(max(0, min(255, round(rng.gauss(93, 7)))) for _ in range(size*size))
for _ in range(85000):
    x, y = rng.randrange(size), rng.randrange(size)
    radius = rng.uniform(.6, 3.4)
    shade = rng.randrange(72, 151)
    for dy in range(-4, 5):
        for dx in range(-4, 5):
            distance = math.hypot(dx, dy*.85)
            alpha = max(0, min(1, radius-distance))*.72
            if alpha:
                index = ((y+dy) % size)*size+(x+dx) % size
                pixels[index] = round(pixels[index]*(1-alpha)+shade*alpha)
rgb = bytearray()
for value in pixels:
    rgb.extend((value, value, max(0, value-2)))
raw = b''.join(b'\0'+rgb[y*size*3:(y+1)*size*3] for y in range(size))
def chunk(kind, data):
    return struct.pack('>I', len(data))+kind+data+struct.pack('>I', zlib.crc32(kind+data))
output = Path(__file__).resolve().parents[1]/'models/textures/valley_asphalt.png'
output.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR', struct.pack('>IIBBBBB',size,size,8,2,0,0,0))+
                   chunk(b'IDAT', zlib.compress(raw,9))+chunk(b'IEND',b''))
