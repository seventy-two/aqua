"""Convert a MODE2/2352 raw CD image (.bin) to a 2048-byte-sector ISO.

usage: bin2iso.py <game.bin> <game.iso>
"""
import sys

SECTOR = 2352
HEADER = 24  # sync + header + Mode 2 Form 1 subheader
DATA = 2048

src, dst = sys.argv[1], sys.argv[2]
with open(src, 'rb') as f, open(dst, 'wb') as out:
    while True:
        sector = f.read(SECTOR)
        if len(sector) < SECTOR:
            break
        out.write(sector[HEADER:HEADER + DATA])
