#!/usr/bin/env python3
"""Summarise a WETRIX_VIF1_DUMP file (native-renderer survey).

Groups the VIF1 stream into batches (the UNPACKs and state codes up to each MSCAL/MSCNT) and reports, per batch
kind (start PC + the formats and destinations of its UNPACKs), how many there were and how much data they carried,
plus microcode uploads, DIRECT (PATH2) GIF packets and the frame rate the dump covers.

  vif1_survey.py dump.bin [--frames] [--show N]
"""
import argparse, collections, hashlib, struct, sys

FMT = {0: 'S', 1: 'V2', 2: 'V3', 3: 'V4'}
LEN = {0: '32', 1: '16', 2: '8', 3: '5'}


def records(path):
    with open(path, 'rb') as f:
        while True:
            h = f.read(16)
            if len(h) < 16:
                return
            tag, n, ns = h[:4].decode(), *struct.unpack('<IQ', h[4:])
            yield tag, ns, f.read(n)


def unpack_bytes(op, num):
    vn, vl = (op >> 2) & 3, op & 3
    n = num or 256
    bits = n * (32 >> vl) * (vn + 1)
    return ((bits + 31) // 32) * 4


def walk(data):
    """Yields (opcode, imm, num, payload) for each VIF code of one transfer."""
    pos = 0
    while pos + 4 <= len(data):
        cmd = struct.unpack_from('<I', data, pos)[0]
        pos += 4
        op, num, imm = (cmd >> 24) & 0x7F, (cmd >> 16) & 0xFF, cmd & 0xFFFF
        if op >= 0x60:
            n = unpack_bytes(op, num)
        elif op == 0x4A:
            n = (num or 256) * 8
        elif op in (0x50, 0x51):
            n = (imm or 65536) * 16
        elif op == 0x20:
            n = 4
        elif op in (0x30, 0x31):
            n = 16
        else:
            n = 0
        yield op, imm, num, data[pos:pos + n]
        pos += n


def gif_prims(payload):
    """PRIM values of the GIF tags in a DIRECT payload (PACKED/REGLIST/IMAGE walk)."""
    out, pos = [], 0
    while pos + 16 <= len(payload):
        lo, hi = struct.unpack_from('<QQ', payload, pos)
        pos += 16
        nloop, eop, pre, prim, flg, nreg = lo & 0x7FFF, (lo >> 15) & 1, (lo >> 46) & 1, (lo >> 47) & 0x7FF, (lo >> 58) & 3, (lo >> 60) or 16
        if pre:
            out.append(prim & 7)
        if flg == 0:
            pos += nloop * nreg * 16
        elif flg == 1:
            pos += ((nloop * nreg + 1) // 2) * 16
        else:
            out.append('image')
            pos += nloop * 16
        if eop:
            break
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('dump')
    ap.add_argument('--show', type=int, default=25)
    a = ap.parse_args()

    kinds = collections.Counter()
    kind_qw = collections.Counter()
    pcs = collections.Counter()
    mpg = collections.Counter()
    direct = collections.Counter()
    first_ns = last_ns = None
    transfers = 0
    total = 0
    cur = []
    code = None
    for tag, ns, data in records(a.dump):
        if tag == 'CODE':
            code = data
            continue
        transfers += 1
        total += len(data)
        first_ns = ns if first_ns is None else first_ns
        last_ns = ns
        for op, imm, num, payload in walk(data):
            if op >= 0x60:
                vn, vl, flg = (op >> 2) & 3, op & 3, (imm >> 15) & 1
                cur.append(f"{FMT[vn]}-{LEN[vl]}@{imm & 0x3FF:03x}{'+t' if flg else ''}{'m' if op & 0x10 else ''}x{num or 256}")
                kind_qw[None] += 0
            elif op in (0x14, 0x15, 0x17):
                pc = imm * 8 if op != 0x17 else -1
                sig = (pc, tuple(sorted(set(u.split('x')[0] for u in cur))))
                kinds[sig] += 1
                verts = sum(int(u.split('x')[1]) for u in cur)
                kind_qw[sig] += verts
                pcs[pc] += 1
                cur = []
            elif op == 0x4A:
                mpg[(imm * 8, hashlib.sha1(payload).hexdigest()[:10], len(payload))] += 1
            elif op in (0x50, 0x51):
                for p in gif_prims(payload):
                    direct[p] += 1

    secs = (last_ns - first_ns) / 1e9 if first_ns is not None else 0
    print(f"{transfers} transfers, {total / 1e6:.2f} MB over {secs:.2f} s")
    print(f"program starts by PC: " + ', '.join(f"{('MSCNT' if pc < 0 else hex(pc))}={n}" for pc, n in pcs.most_common()))
    print(f"microcode uploads (dest, sha1, bytes): {dict(mpg) or 'none'}")
    print(f"DIRECT (PATH2) GIF prims: {dict(direct) or 'none'}")
    print(f"batch kinds: {len(kinds)}")
    for (pc, fm), n in kinds.most_common(a.show):
        print(f"  {n:6d}x  start {('MSCNT' if pc < 0 else hex(pc)):>6}  elements {kind_qw[(pc, fm)] / n:7.1f}/batch  {' '.join(fm)}")


if __name__ == '__main__':
    main()
