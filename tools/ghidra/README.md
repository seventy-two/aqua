# Ghidra scripts

`ExportPS2Functions.java` is from [PS2Recomp](https://github.com/ran-j/PS2Recomp)
(`ps2xRecomp/tools/ghidra/`, GPL-3.0) at commit e5636981a1c9de368f6b71e819c3dc188dfedbf4, unchanged. It exports the function map
(CSV) that `scripts/wetrix_generate.py` reads. Run it headless with Ghidra 12.2 and
[ghidra-emotionengine-reloaded](https://github.com/chaoticgd/ghidra-emotionengine-reloaded); see `wetrix-scripts/generate.sh`.
