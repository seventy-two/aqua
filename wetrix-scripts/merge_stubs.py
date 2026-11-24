"""Merge PS2Recomp's SDK stub list into the Ghidra-exported TOML.

Ghidra gives the function boundaries; ps2_analyzer recognises far more Sony
SDK functions by signature. The result keeps Ghidra's config and adds every
analyzer stub whose address Ghidra's list doesn't already bind.

usage: merge_stubs.py <ghidra.toml> <analyzer.toml> <out.toml>
"""
import re
import sys


def entries(text, key):
    m = re.search(r'^' + key + r'\s*=\s*\[(.*?)\]', text, re.S | re.M)
    return re.findall(r'"([^"]+)"', m.group(1)) if m else []


def main(ghidra_path, analyzer_path, out_path):
    ghidra = open(ghidra_path).read()
    analyzer = open(analyzer_path).read()
    stubs = entries(ghidra, 'stubs')
    bound = {s.split('@')[-1] for s in stubs}
    extra = [s for s in entries(analyzer, 'stubs') if s.split('@')[-1] not in bound]
    body = 'stubs = [\n' + ''.join(f'  "{s}",\n' for s in stubs + extra) + ']'
    merged = re.sub(r'^stubs\s*=\s*\[.*?\]', lambda _: body, ghidra, flags=re.S | re.M)
    # The analyzer's entry points: SDK functions reached by address without a handler.
    entry = entries(analyzer, 'entry_points')
    entry_body = 'entry_points = [\n' + ''.join(f'  "{e}",\n' for e in entry) + ']\n'
    merged = re.sub(r'^(skip\s*=)', lambda m: entry_body + m.group(1), merged, count=1, flags=re.M)
    open(out_path, 'w').write(merged)
    print(f'{len(stubs)} Ghidra stubs + {len(extra)} analyzer stubs, {len(entry)} entry points -> {out_path}')


if __name__ == '__main__':
    main(*sys.argv[1:4])
