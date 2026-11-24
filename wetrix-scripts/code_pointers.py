"""List code addresses that the game's data points at but no function starts at.

Function-pointer tables (RenderWare callbacks, state handlers) are only reached
by indirect calls, so Ghidra often leaves their targets inside a neighbour or
unmarked. The runtime then has nothing to dispatch to. This scans every
aligned word in the ELF's data sections; a word that lands on a 4-byte-aligned
address in .text and isn't already a function start in Ghidra's CSV becomes an
entry-point hint for ps2_recomp.

usage: code_pointers.py <game.elf> <ghidra.csv> <in.toml> <out.toml>
"""
import csv
import re
import struct
import sys

DATA_SECTIONS = {'.data', '.rodata', '.sdata', '.lit4', '.vudata'}
CODE_SECTION = '.text'


def sections(elf):
    """Return {name: (addr, offset, size)} for an ELF32 little-endian file."""
    shoff, = struct.unpack_from('<I', elf, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from('<HHH', elf, 0x2E)
    headers = [struct.unpack_from('<IIIIII', elf, shoff + i * shentsize) for i in range(shnum)]
    strtab_off = headers[shstrndx][4]

    def name(off):
        end = elf.index(b'\0', strtab_off + off)
        return elf[strtab_off + off:end].decode()

    return {name(h[0]): (h[3], h[4], h[5]) for h in headers if h[1] == 1}  # PROGBITS


def known_starts(csv_path):
    with open(csv_path, newline='') as f:
        return {int(row['Start'], 16) for row in csv.DictReader(f)}


def code_pointers(elf, starts):
    secs = sections(elf)
    text_addr, _, text_size = secs[CODE_SECTION]
    found = set()
    for name, (_, off, size) in secs.items():
        if name not in DATA_SECTIONS:
            continue
        for i in range(off, off + size - 3, 4):
            word, = struct.unpack_from('<I', elf, i)
            if text_addr <= word < text_addr + text_size and word % 4 == 0 and word not in starts:
                found.add(word)
    return sorted(found)


def main(elf_path, csv_path, in_toml, out_toml):
    elf = open(elf_path, 'rb').read()
    pointers = code_pointers(elf, known_starts(csv_path))
    hints = ''.join(f'  "ptr_{a:08x}@0x{a:08X}",\n' for a in pointers)
    toml = open(in_toml).read()
    if re.search(r'^entry_points\s*=\s*\[', toml, re.M):
        toml = re.sub(r'^(entry_points\s*=\s*\[\n?)', lambda m: m.group(1) + hints, toml, count=1, flags=re.M)
    else:
        toml = re.sub(r'^(skip\s*=)', lambda m: 'entry_points = [\n' + hints + ']\n' + m.group(1), toml, count=1, flags=re.M)
    open(out_toml, 'w').write(toml)
    print(f'{len(pointers)} code pointers without a function start -> {out_toml}')


if __name__ == '__main__':
    main(*sys.argv[1:5])
