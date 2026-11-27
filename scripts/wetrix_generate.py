#!/usr/bin/env python3
"""Generate Aqua Aqua's game code from your own ELF into generated/rr5.

The Wetrix counterpart of fukami_generate.py. It builds the in-tree recompiler
(third_party/ps2recomp), recompiles SLUS_201.62 (Aqua Aqua, USA: the NTSC
release of Aqua Aqua: Wetrix 2.0) with Ghidra's function boundaries, derives
the VU and native include sources, and writes the manifests that
scripts/verify_owned_source.py and the product build check.

    scripts/wetrix_generate.py --elf local/ntsc/disc/SLUS_201.62 --ghidra-csv local/ntsc/export/aquaaqua.csv

Only the NTSC release is supported: Fukami's guest clock and GS sync registers
are NTSC (60000/1001 fields a second); the European SLES_500.53 is PAL.

The Ghidra CSV comes from wetrix-scripts/generate.sh (Ghidra 12.2 with
ghidra-emotionengine-reloaded, PS2Recomp's ExportPS2Functions.java). Everything
written here is game-derived: generated/ is ignored by git; never commit it.

(The directory keeps Fukami's name, generated/rr5, so the product build and
verify_owned_source.py need no changes.)
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GEN = ROOT / "generated/rr5"
WETRIX_ELF = "SLUS_201.62"
WETRIX_ELF_SHA256 = "3e33e4cbefe0ef3aa809965eb24c924d9181714db1fd3964cd2ebf03366715ba"
LOW_PRIORITY = ["nice", "-n", "19"]
# SDK functions src/product/patches.cpp overrides; their addresses come from the analyzer's stub list
# and go to generated/rr5/native/wetrix_sdk_addrs.h.
PATCHED_SDK_FUNCTIONS = ("sceGsResetGraph", "sceSpu2Remote")
# SDK functions recompiled from the game instead of bound to the runtime's stand-ins: the stand-ins
# compute the display setup for Ridge Racer's 224-line field mode, and Aqua Aqua runs in frame mode
# (DISPLAY MAGH 3, DW 2559, DH 447 on a reference PCSX2; the stand-ins gave 0, 639, 223).
UNSTUBBED_SDK_FUNCTIONS = ("sceGsSetDefDispEnv", "sceGsPutDispEnv", "sceGsSetDefDBuffDc", "sceGsSwapDBuffDc",
                           # their helpers, so the real code above gets real results
                           "sceGsSetDefDrawEnv", "sceGsSetDefDrawEnv2", "sceGsSetDefClear", "sceGsPutDrawEnv",
                           "sceGszbufaddr",
                           # libm's double functions: the game is built with software doubles (in and out in
                           # 64-bit integer registers), and the stand-ins take and return single floats in the
                           # FPU registers. exp's stand-in returned its argument, so the GAME OVER letters'
                           # wobble, 1 + exp(-t/8) (0.5 + 0.5 cos 40t), grew without end and filled the screen.
                           "exp", "pow", "ceil", "fabs")

DATA_SECTIONS = {".data", ".rodata", ".sdata", ".lit4", ".vudata"}


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def say(msg: str) -> None:
    print(f"[wetrix-generate] {msg}", flush=True)


def run(cmd: list, **kw) -> None:
    subprocess.run([str(c) for c in cmd], check=True, **kw)


def git_head(path: Path) -> str:
    return subprocess.run(["git", "rev-parse", "HEAD"], cwd=path, capture_output=True, text=True,
                          check=True).stdout.strip()


# ---------- config ----------

def elf_sections(elf: bytes) -> dict[str, tuple[int, int, int]]:
    """{name: (addr, offset, size)} of the PROGBITS sections of an ELF32 little-endian file."""
    shoff, = struct.unpack_from("<I", elf, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", elf, 0x2E)
    headers = [struct.unpack_from("<IIIIII", elf, shoff + i * shentsize) for i in range(shnum)]
    strtab = headers[shstrndx][4]

    def name(off: int) -> str:
        return elf[strtab + off:elf.index(b"\0", strtab + off)].decode()

    return {name(h[0]): (h[3], h[4], h[5]) for h in headers if h[1] == 1}


def code_pointers(elf: bytes, starts: set[int]) -> list[int]:
    """Words in the data sections that point at an aligned .text address no function starts at.

    Callback and handler tables are reached only by indirect calls, so the function map
    misses their targets and the runtime would have nothing to dispatch to."""
    secs = elf_sections(elf)
    text_addr, _, text_size = secs[".text"]
    found = set()
    for name, (_, off, size) in secs.items():
        if name not in DATA_SECTIONS:
            continue
        for i in range(off, off + size - 3, 4):
            word, = struct.unpack_from("<I", elf, i)
            if text_addr <= word < text_addr + text_size and word % 4 == 0 and word not in starts:
                found.add(word)
    return sorted(found)


def text_words(elf: bytes) -> tuple[int, tuple[int, ...]]:
    text_addr, text_off, text_size = elf_sections(elf)[".text"]
    return text_addr, struct.unpack_from(f"<{text_size // 4}I", elf, text_off)


def gap_starts(elf: bytes, ranges: list[tuple[int, int]]) -> list[int]:
    """The first non-zero word of every stretch of .text that no function range covers.

    Ghidra leaves functions that are only reached indirectly unmarked; such a gap starts with
    one (after any zero padding)."""
    text_addr, words = text_words(elf)
    text_end = text_addr + 4 * len(words)
    found, cursor = [], text_addr
    for start, end in sorted(r for r in ranges if text_addr <= r[0] < text_end):
        addr = cursor
        while addr < start and words[(addr - text_addr) // 4] == 0:
            addr += 4
        if addr < start:
            found.append(addr)
        cursor = max(cursor, end)
    return found


def writes_register(word: int, reg: int) -> bool:
    """True when the instruction (roughly) writes GPR `reg`: I-type ALU ops and loads write rt,
    SPECIAL and MMI ops write rd. Good enough to end a lui+addiu search."""
    op = word >> 26
    rt, rd = (word >> 16) & 0x1F, (word >> 11) & 0x1F
    if op in (0x00, 0x1C):  # SPECIAL, MMI
        return rd == reg
    if op in (0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x18, 0x19) or 0x20 <= op <= 0x27 or op in (0x1A, 0x1B, 0x1E, 0x37):
        return rt == reg
    return op == 0x03 and reg == 31  # JAL writes ra


def built_code_addresses(elf: bytes) -> set[int]:
    """Code addresses the game builds in a register: lui, then addiu/ori from that register within
    24 instructions (RenderWare batches several lui's before their addiu's), unless something else
    writes the register in between."""
    text_addr, words = text_words(elf)
    text_end = text_addr + 4 * len(words)
    found = set()
    for i, word in enumerate(words):
        if word >> 26 != 0x0F:  # LUI
            continue
        rt, high = (word >> 16) & 0x1F, (word & 0xFFFF) << 16
        for nxt in words[i + 1:i + 25]:
            op = nxt >> 26
            if op in (0x09, 0x0D) and (nxt >> 21) & 0x1F == rt:  # ADDIU / ORI from that register
                low = nxt & 0xFFFF
                if op == 0x09 and low & 0x8000:
                    low -= 0x10000
                addr = (high + low) & 0xFFFFFFFF
                if text_addr <= addr < text_end and addr % 4 == 0:
                    found.add(addr)
                if (nxt >> 16) & 0x1F == rt:
                    break  # the register itself was replaced by the sum
                continue
            if writes_register(nxt, rt):
                break
    return found


def has_delay_slot(word: int) -> bool:
    """True for MIPS branches and jumps (their next instruction is a delay slot)."""
    op = word >> 26
    rs, rt, funct = (word >> 21) & 0x1F, (word >> 16) & 0x1F, word & 0x3F
    if op in (0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x14, 0x15, 0x16, 0x17):
        return True
    if op == 0x01:  # REGIMM: BLTZ, BGEZ, BLTZL, BGEZL and the AL forms
        return rt in (0x00, 0x01, 0x02, 0x03, 0x10, 0x11, 0x12, 0x13)
    if op == 0x00:  # SPECIAL: JR, JALR
        return funct in (0x08, 0x09)
    return op in (0x10, 0x11, 0x12) and rs == 0x08  # BC0x, BC1x, BC2x


def read_ghidra_map(src: Path) -> list[tuple[int, int]]:
    """(start, end) of every function in Ghidra's map (ExportPS2Functions.java CSV)."""
    with src.open(newline="") as f:
        return [(int(row["Start"], 16), int(row["End"], 16)) for row in csv.DictReader(f)]


def write_function_map(dst: Path, ghidra: list[tuple[int, int]], extra: list[int], elf: bytes) -> int:
    """Write the function map the recompiler reads, every function named sub_XXXXXXXX (the naming the
    product build globs). Returns how many functions it holds.

    Every range stops at the next known start. The recompiler registers a resumable entry for each
    address inside a function, and one at another function's start replaces that function in the
    dispatch table: Ghidra nests functions (entry labels, and SDK stubs such as sceCdInitEeCB inside
    a neighbour), so the stub would never run. Code past the cut falls through to the next function.

    A range that ends on a branch takes one more word for the delay slot (the per-instruction
    accounting needs it decoded), unless that word is another function's start; such a range is a
    fragment and is left out (hand-written SDK code has jr ra functions whose delay slot is the next
    function's first word)."""
    text_addr, words = text_words(elf)
    text_end = text_addr + 4 * len(words)
    ghidra_end: dict[int, int] = {}
    for start, end in ghidra:
        ghidra_end[start] = max(end, ghidra_end.get(start, 0))
    starts = sorted(set(ghidra_end) | set(extra))
    known = set(starts)
    count = 0
    with dst.open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["Name", "Start", "End", "Size"])
        for i, start in enumerate(starts):
            in_text = text_addr <= start < text_end
            if not in_text:  # outside .text (Ghidra's odd entries): kept as Ghidra gave them
                writer.writerow([f"sub_{start:08X}", f"0x{start:08X}", f"0x{ghidra_end[start]:08X}",
                                 ghidra_end[start] - start])
                count += 1
                continue
            following = starts[i + 1] if i + 1 < len(starts) else text_end
            end = min(ghidra_end[start], following) if start in ghidra_end else following
            if end - 4 >= start and has_delay_slot(words[(end - 4 - text_addr) // 4]):
                if end in known or end >= text_end:
                    continue
                end += 4
            writer.writerow([f"sub_{start:08X}", f"0x{start:08X}", f"0x{end:08X}", end - start])
            count += 1
    return count


def toml_list(name: str, values: list[str]) -> str:
    return f"{name} = [\n" + "".join(f'  "{v}",\n' for v in values) + "]\n"


def materialize_config(analyzer_toml: Path, elf: Path, csv_path: Path, output: Path, destination: Path) -> None:
    """The analyzer's config with the ELF, output and function map filled in."""
    text = analyzer_toml.read_text()
    for key, value in (("input", elf), ("output", output), ("ghidra_output", csv_path)):
        text, n = re.subn(rf'(?m)^{key}\s*=\s*".*"$', f'{key} = "{value}"', text, count=1)
        if n != 1:
            raise SystemExit(f"analyzer config has no {key} line")
    # Output generation defaults to every core; keep CPU for the rest of the machine.
    text, n = re.subn(r"(?m)^(single_file_output\s*=.*)$", lambda m: m.group(1) + "\noutput_worker_threads = 4", text, count=1)
    if n != 1:
        raise SystemExit("analyzer config has no single_file_output line")
    for name in UNSTUBBED_SDK_FUNCTIONS:
        text, n = re.subn(rf'(?m)^\s*"{name}@0x[0-9A-Fa-f]+",\n', "", text)
        if n == 0:
            raise SystemExit(f"{name} is not in the analyzer's stub list")
    destination.write_text(text)


# ---------- staging ----------

def derive_legacy_stubs(generated_header: Path, destination: Path) -> None:
    """The stub header src/rrv_stubs.cpp compiles against: the recompiler's own, sorted by address."""
    lines = generated_header.read_text().splitlines()
    decl = re.compile(r"^void sub_([0-9A-Fa-f]{8})_0x[0-9a-f]+\(")
    head = [ln for ln in lines if not decl.match(ln)]
    decls = sorted({ln for ln in lines if decl.match(ln)}, key=lambda ln: int(decl.match(ln).group(1), 16))
    while head and head[-1] == "":
        head.pop()
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text("\n".join(head) + "\n\n" + "\n".join(decls) + "\n")


def file_entries(directory: Path) -> list[dict]:
    return [{"path": p.name, "sha256": sha256(p), "size": p.stat().st_size}
            for p in sorted(directory.iterdir()) if p.is_file()]


def file_times(root: Path) -> dict[str, tuple[str, int]]:
    """{relative path: (sha256, mtime_ns)} of every file under root (empty when it doesn't exist)."""
    if not root.exists():
        return {}
    return {str(p.relative_to(root)): (sha256(p), p.stat().st_mtime_ns) for p in root.rglob("*") if p.is_file()}


def restore_times(root: Path, previous: dict[str, tuple[str, int]]) -> int:
    """Give files whose content is unchanged their previous mtime, so ninja doesn't rebuild them."""
    kept = 0
    for path in root.rglob("*"):
        if not path.is_file():
            continue
        old = previous.get(str(path.relative_to(root)))
        if old and old[0] == sha256(path):
            os.utime(path, ns=(old[1], old[1]))
            kept += 1
    return kept


def write_sdk_addresses(config: Path, destination: Path) -> None:
    """constexpr addresses of the SDK functions patches.cpp overrides, from the recompiler config."""
    found = {}
    for name, addr in re.findall(r'"([A-Za-z_][A-Za-z0-9_]*)@(0x[0-9A-Fa-f]+)"', config.read_text()):
        if name in PATCHED_SDK_FUNCTIONS:
            found.setdefault(name, set()).add(int(addr, 16))
    lines = ["// Generated by scripts/wetrix_generate.py -- do not edit. Game-derived addresses.", "#pragma once",
             "#include <cstdint>", "namespace wetrix::sdk {"]
    for name in PATCHED_SDK_FUNCTIONS:
        addrs = found.get(name, set())
        if len(addrs) != 1:
            raise SystemExit(f"{name}: expected one address in the stub list, found {sorted(addrs)}")
        lines.append(f"constexpr uint32_t k_{name} = 0x{addrs.pop():08X}u;")
    lines.append("}")
    destination.write_text("\n".join(lines) + "\n")


def write_manifests(gen: Path, elf_sha: str, tools: dict[str, Path], config: Path) -> None:
    lock = (ROOT / "config/dependencies.lock.toml").read_text()
    producer_commit = re.search(r'compatible_revision\s*=\s*"([0-9a-f]{40})"', lock).group(1)
    producer_tree = re.search(r'compatible_tree\s*=\s*"([0-9a-f]{40})"', lock).group(1)
    tool_hashes = {f"{name}_sha256": sha256(path) for name, path in tools.items()}
    generated = file_entries(gen / "output")
    accounted = {
        "schema": "rrv-gate3-accounted-generation-v1",
        "note": "Wetrix 2 generation by scripts/wetrix_generate.py",
        "producer_commit": producer_commit,
        "user_elf_sha256": elf_sha,
        "effective_config_sha256": sha256(config),
        **tool_hashes,
        "generated": generated,
    }
    accounted_path = gen / "gate3-accounted-generation-manifest.json"
    accounted_path.write_text(json.dumps(accounted, indent=1) + "\n")
    source = {
        "schema_version": 2,
        "kind": "generated-cpp-source",
        "read_only": True,
        "note": f"Aqua Aqua ({WETRIX_ELF}), generated by scripts/wetrix_generate.py",
        "game_input": {"identifier": "owner-local-sles-500-53", "sha256": elf_sha},
        "recompiler": {
            "path": "third_party/ps2recomp",
            "producer_commit": producer_commit,
            "producer_tree": producer_tree,
            "rrv_commit_at_freeze": git_head(ROOT),
            **tool_hashes,
            "effective_config_sha256": sha256(config),
        },
        "accounted_generation_manifest": {
            "path": "generated/rr5/gate3-accounted-generation-manifest.json",
            "sha256": sha256(accounted_path),
        },
        "generated": {"directory": "output", "file_count": len(generated), "files": generated},
        "legacy_stubs": {"directory": "legacy-stubs", "files": file_entries(gen / "legacy-stubs")},
    }
    (gen / "source-manifest.json").write_text(json.dumps(source, indent=1) + "\n")


# Spin loops the game burns guest time in, waiting for something only an interrupt, DMA completion
# or the next scheduled event can change. At the back-edge (branch address), when the branch loops
# again, the generated code skips straight to the end of the Gate-4 lazy window: nothing can happen
# before it, so the skipped iterations would only have re-read the same memory. Anything that
# changes state (a DMA kick, an interrupt) bumps the quiet generation, the window closes and no
# skip happens. Saves the host from executing ~150M spin instructions per guest second.
SPIN_SKIPS = {
    # RenderWare's DMA queue wait (sub_001A7AB0): loops while 4 packets are in flight and a busy flag
    # is set (di; flag |= 4; ei), until the VIF1/GIF completion handlers retire one.
    0x001A7B58: "RenderWare DMA queue wait",
    # The LOADING screen's bar waits (sub_00107F40 at boot, sub_00107A50): once the load's work is
    # done, the bar restarts at 0 and the game waits until the per-frame screen handler
    # (sub_00108548) has filled it ($gp-0x77B4 > 0xC7FFFF, 16.16 progress to 200, about 14 s).
    0x0010803C: "LOADING bar wait",
    0x00107C1C: "LOADING bar wait",
}
# At the bar waits, fast loads (WETRIX_FAST_LOADS=1, src/product/patches.cpp) fill the bar, so the
# game goes on as soon as the work is done instead of after the bar's fixed animation.
FAST_LOAD_BARS = {0x0010803C, 0x00107C1C}
FAST_LOAD_BAR_CODE = """            {{ // Wetrix fast loads: fill the LOADING bar (scripts/wetrix_generate.py FAST_LOAD_BARS)
                extern bool wetrixFastLoadsV1();
                if (wetrixFastLoadsV1()) WRITE32(ADD32(GPR_U32(ctx, 28), 0xFFFF884Cu), 0x00C80000u);
            }}
"""
# Guest functions the native tool rebuilds without per-instruction checkpoints, found by sampling
# the game thread (wetrix-scripts: gdb stacks during loads and play).
NATIVE_HOT = [
    0x001AF578,  # recursive byte-box subdivision: most of the CPU time of each LOADING screen
]
SPIN_SKIP_CODE = """            {{ // Wetrix spin skip ({why}): jump to the end of the lazy window (scripts/wetrix_generate.py SPIN_SKIPS)
                uint64_t spinGeneration = 0;
                const uint64_t spinLimit = runtime->gate4NativeLimitV1(ctx, spinGeneration);
                if (spinLimit > runtime->gate4NativeCyclesV1() + 1u)
                    runtime->gate4NativeCommitV1(ctx, spinLimit - 1u, spinLimit - 1u, true);
            }}
"""


def apply_spin_skips(output: Path) -> None:
    """Insert the SPIN_SKIPS code at each listed back-edge of the generated game code."""
    for branch, why in SPIN_SKIPS.items():
        marker = f"if (branch_taken_0x{branch:x}) {{\n"
        # Every function whose range covers the loop has its own copy (overlapping entries).
        hits = [f for f in sorted(output.glob("sub_*.cpp")) if marker in f.read_text()]
        if not hits:
            raise SystemExit(f"spin skip 0x{branch:x}: no generated file has its branch")
        for hit in hits:
            text = hit.read_text()
            code = SPIN_SKIP_CODE.format(why=why)
            if branch in FAST_LOAD_BARS:
                code = FAST_LOAD_BAR_CODE.format() + code
            hit.write_text(text.replace(marker, marker + code))
        say(f"spin skip at 0x{branch:x} ({why}) in {', '.join(h.name for h in hits)}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--elf", type=Path, required=True, help="your SLUS_201.62 (Aqua Aqua, USA)")
    ap.add_argument("--ghidra-csv", type=Path, required=True, help="function map from ExportPS2Functions.java")
    ap.add_argument("--work", type=Path, default=ROOT / "build/wetrix-generate")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--force", action="store_true", help="replace an existing generated/rr5")
    args = ap.parse_args()

    elf = args.elf.resolve()
    elf_sha = sha256(elf)
    if elf_sha != WETRIX_ELF_SHA256:
        raise SystemExit(f"{elf} is not {WETRIX_ELF} (sha256 {elf_sha[:16]}...); only Aqua Aqua (USA) is supported")
    if GEN.exists() and not args.force:
        raise SystemExit("generated/rr5 exists; use --force to regenerate")

    work = args.work.resolve()
    build = work / "recompiler"
    run(LOW_PRIORITY + ["cmake", "-S", ROOT, "-B", build, "-G", "Ninja",
                        "-DRRV_BUILD_RECOMPILER=ON", "-DCMAKE_BUILD_TYPE=Release"], stdout=subprocess.DEVNULL)
    run(LOW_PRIORITY + ["cmake", "--build", build, "--target", "ps2_analyzer", "ps2_recomp",
                        "--parallel", args.jobs], stdout=subprocess.DEVNULL)
    tools = {"analyzer": build / "ps2recomp/ps2xAnalyzer/ps2_analyzer",
             "recompiler": build / "ps2recomp/ps2xRecomp/ps2_recomp"}

    extract = work / "extract"
    if extract.exists():
        shutil.rmtree(extract)
    (extract / "output").mkdir(parents=True)
    with (extract / "analyzer.log").open("w") as log:
        run(LOW_PRIORITY + [tools["analyzer"], elf, extract / "analyzer.toml"], stdout=log, stderr=subprocess.STDOUT)
    csv_path = extract / "functions.csv"
    elf_bytes = elf.read_bytes()
    ghidra = read_ghidra_map(args.ghidra_csv.resolve())
    starts = {start for start, _ in ghidra}
    pointers = set(code_pointers(elf_bytes, starts))
    gaps = set(gap_starts(elf_bytes, ghidra))
    built = built_code_addresses(elf_bytes) - starts
    text_addr, words = text_words(elf_bytes)
    # A function never starts in a branch's delay slot; such a candidate would split the pair.
    extra = sorted(a for a in pointers | gaps | built
                   if a == text_addr or not has_delay_slot(words[(a - text_addr) // 4 - 1]))
    total = write_function_map(csv_path, ghidra, extra, elf_bytes)
    config = extract / "wetrix.toml"
    materialize_config(extract / "analyzer.toml", elf, csv_path, extract / "output", config)
    say(f"{len(starts)} Ghidra functions + {len(extra)} extra starts -> {total} functions (extra from {len(pointers)} data pointers, "
        f"{len(gaps)} unmarked gaps, {len(built)} built addresses)")
    with (extract / "recompiler.log").open("w") as log:
        run(LOW_PRIORITY + [tools["recompiler"], config], stdout=log, stderr=subprocess.STDOUT)
    if sha256(elf) != elf_sha:
        raise SystemExit("the ELF changed during generation")

    stage = ROOT / "generated/rr5.partial"
    if stage.exists():
        shutil.rmtree(stage)
    shutil.copytree(extract / "output", stage / "output")
    derive_legacy_stubs(stage / "output/ps2_recompiled_stubs.h", stage / "legacy-stubs/ps2_recompiled_stubs.h")
    apply_spin_skips(stage / "output")
    (stage / "vu").mkdir()
    (stage / "native").mkdir()
    previous = file_times(GEN)
    if GEN.exists():
        shutil.rmtree(GEN)
    stage.rename(GEN)

    run(LOW_PRIORITY + [sys.executable, ROOT / "tools/vu-aot/vu_aot_gen.py", "--elf", elf, "--output", GEN / "vu"])
    run(LOW_PRIORITY + [sys.executable, ROOT / "tools/vu-aot/vu_prog_gen.py", "--elf", elf, "--output", GEN / "vu"])
    write_manifests(GEN, elf_sha, tools, config)
    # Native hot functions (exact: the same statements with the per-instruction checkpoint batched,
    # tools/ee-native/ee_native_gen.py), enabled by RRV_RR5_NATIVE_HOT=1.
    run(LOW_PRIORITY + [sys.executable, ROOT / "tools/ee-native/ee_native_gen.py", "--generation", GEN,
                        "--output", GEN / "native", *(f"0x{a:x}" for a in NATIVE_HOT)])
    write_sdk_addresses(config, GEN / "native/wetrix_sdk_addrs.h")

    kept = restore_times(GEN, previous)
    say(f"{kept} unchanged files keep their timestamps (an incremental build recompiles only the rest)")
    sys.path.insert(0, str(ROOT / "scripts"))
    import verify_owned_source  # noqa: PLC0415
    summary = verify_owned_source.verify(ROOT)
    say(f"OK: {summary['file_count']} generated files in generated/rr5 (ELF {elf_sha[:16]}...)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
