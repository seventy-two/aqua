# RRV changes to the frozen PS2Recomp tree

`third_party/ps2recomp` started as the byte-exact import of the producer tree `88f6378c0502a22ba55ab4d01dfcce4af7cb0d36` (commit `bdbdede9…`, "RRV d52-compatible PS2Recomp producer v2", itself upstream `ran-j/PS2Recomp` `cf9d22b9…` plus RRV compatibility edits). The commit that follows the import applies the Gate-3 product stage `build-gate3-temporal-stage-g8-2c3f04f` (runtime v141) on top of it. From then on this is ordinary source: edit it directly.

Upstream licence and GPL-3.0 notices are retained: `LICENSE` is unchanged, and the in-file headers of the upstream sources were not touched except where an edit lies inside them. PCSX2-derived behaviour carries its provenance (revision `d5f75c9e4`, file, function) in the overlay docstrings summarised below and in the code comments.

The Python overlays that produced these edits are history only: `scripts/historical/` (templates in `scripts/historical/templates/`; see `tools/patches/INDEX.md`). The files below are the truth.

## Overlays folded in (chain order of the product stage)

| Overlay | What it did |
|---|---|
| `scripts/historical/gate3_temporal_memory.py` | Gate-3 memory-bus MMIO boundary (ps2_memory.h/.cpp). |
| `scripts/historical/gate3_guest_admission.py` | Gate-3 input, CD and named-HLE admission into the guest-time scheduler. |
| `scripts/historical/gate4_vu_vif_overlay.py` | Gate-4 G4-8 VU1/VIF host-overhead trims (VIF1 UNPACK fast path etc.); same guest-visible result. |
| `scripts/historical/gate4_owner_timeline_overlay.py` | Gate-4 S0 owner-work timeline instrument (off by default). Header: rrv_gate4_owner_timeline.h. |
| `scripts/historical/gate4_owner_stream_overlay.py` | Gate-4 VU1+GS owner stream (RRV_VU1GS_EXECUTION; default inline). |
| `scripts/historical/gate4_lazy_checkpoint_overlay.py` | Gate-4 lazy instruction checkpoint (RRV_GATE4_LAZY_CHECKPOINT=0 disables). |
| `scripts/historical/gate4_store_path_overlay.py` | Gate-4 guest load/store path trims (RRV_GATE4_SPR_FAST=0 disables). |
| `scripts/historical/gate8_audio_overlay.py` | Gate-8 audio hook points for the PCSX2 SPU2 + host IOP sound driver; null unless linked. |
| `scripts/historical/vu_opclamp_overlay.py` | VU FMAC operand clamp, PCSX2 vuDouble rules (RRV_VU_OPCLAMP=0 disables). |
| `scripts/historical/ee_fpclamp_overlay.py` | EE COP2-macro/COP1 float clamps (RRV_EE_FPCLAMP=0 disables). |
| `scripts/historical/vu_eatan_overlay.py` | VU EFU arctangent as microVU computes it (RRV_VU_EATAN_MVU=0 disables). |
| `scripts/historical/pad_rumble_overlay.py` | DualShock 2 vibration: libpad actuator calls drive the host pad (RRV_PAD_RUMBLE=0 disables). |
| `scripts/historical/wait_idle_overlay.py` | RR5-specific: job-table wait 0x298EB0 skips idle guest time (src/product/patches.cpp). |
| `scripts/historical/vu_aot_overlay.py` | Statically recompiled VU microcode (RRV_VU_AOT=0 interprets). |

The six base stages and the Gate-3 scheduler/temporal composition are not listed separately above; edits not attributed to a listed overlay come from the base product stages (`gate3_product_sources.compose`: spr-pending-chain, pad-pressure, product-host, callback-stack-main-reservation, iop-heap, rpc-memory-safety) and the Gate-3 scheduler/temporal/accounting composition (`gate3_scheduler_overlay.py`, `gate3_temporal_overlay.py`, `gate3_temporal_accounting_overlay.py`, templates under `tools/patches/gate3_*`).

## Per-file changes

Paths are relative to `third_party/ps2recomp/`. "Overlays" are those whose transform changed the stage file; an empty cell means the edit comes from the base stages / Gate-3 composition above.

| File | Status | Overlays that changed it |
|---|---|---|
| `RRV_STAGE_PROVENANCE.md` | new (RRV-authored) | base / Gate-3 composition |
| `ps2xRecomp/src/lib/code_generator.cpp` | edited | `ee_fpclamp_overlay.py` |
| `ps2xRecomp/src/lib/ps2_recompiler.cpp` | edited | base / Gate-3 composition |
| `ps2xRuntime/include/ps2_host_backend.h` | edited | base / Gate-3 composition |
| `ps2xRuntime/include/ps2_runtime.h` | edited | `gate3_guest_admission.py`, `gate4_owner_stream_overlay.py`, `gate4_lazy_checkpoint_overlay.py`, `gate8_audio_overlay.py` |
| `ps2xRuntime/include/ps2_runtime_macros.h` | edited | `ee_fpclamp_overlay.py` |
| `ps2xRuntime/include/rrv_gate4_owner_timeline.h` | new (RRV-authored) | `gate4_owner_timeline_overlay.py` |
| `ps2xRuntime/include/rrv_guest_scheduler.h` | new (RRV-authored) | `gate4_lazy_checkpoint_overlay.py` |
| `ps2xRuntime/include/rrv_intc.h` | new (RRV-authored) | `gate4_lazy_checkpoint_overlay.py` |
| `ps2xRuntime/include/rrv_temporal_owner.h` | new (RRV-authored) | `gate4_lazy_checkpoint_overlay.py` |
| `ps2xRuntime/include/runtime/ps2_memory.h` | edited | `gate3_temporal_memory.py`, `gate4_owner_stream_overlay.py` |
| `ps2xRuntime/include/runtime/ps2_pad.h` | edited | `pad_rumble_overlay.py` |
| `ps2xRuntime/include/runtime/ps2_vu1.h` | edited | `vu_aot_overlay.py` |
| `ps2xRuntime/include/runtime/rrv_vu_ir.h` | edited | `vu_aot_overlay.py` |
| `ps2xRuntime/src/lib/Kernel/Stubs/CD.cpp` | edited | `gate3_guest_admission.py` |
| `ps2xRuntime/src/lib/Kernel/Stubs/GS.cpp` | edited | `gate4_lazy_checkpoint_overlay.py` |
| `ps2xRuntime/src/lib/Kernel/Stubs/Helpers/Support.h` | edited | base / Gate-3 composition |
| `ps2xRuntime/src/lib/Kernel/Stubs/MemoryCard.cpp` | edited | base / Gate-3 composition |
| `ps2xRuntime/src/lib/Kernel/Stubs/Pad.cpp` | edited | `gate3_guest_admission.py`, `pad_rumble_overlay.py` |
| `ps2xRuntime/src/lib/Kernel/Stubs/SIF.cpp` | edited | `gate8_audio_overlay.py` |
| `ps2xRuntime/src/lib/Kernel/Syscalls/Helpers/Runtime.h` | edited | base / Gate-3 composition |
| `ps2xRuntime/src/lib/Kernel/Syscalls/Helpers/State.h` | edited | base / Gate-3 composition |
| `ps2xRuntime/src/lib/Kernel/Syscalls/Interrupt.cpp` | edited | base / Gate-3 composition |
| `ps2xRuntime/src/lib/Kernel/Syscalls/RPC.cpp` | edited | `gate8_audio_overlay.py` |
| `ps2xRuntime/src/lib/Kernel/Syscalls/Sync.cpp` | edited | base / Gate-3 composition |
| `ps2xRuntime/src/lib/Kernel/Syscalls/System.cpp` | edited | `gate4_lazy_checkpoint_overlay.py` |
| `ps2xRuntime/src/lib/Kernel/Syscalls/Thread.cpp` | edited | base / Gate-3 composition |
| `ps2xRuntime/src/lib/gate3_guest_admission_loader.inc` | new (RRV-authored) | `gate3_guest_admission.py` |
| `ps2xRuntime/src/lib/gate3_guest_admission_runtime.inc` | new (RRV-authored) | `gate3_guest_admission.py`, `gate4_lazy_checkpoint_overlay.py`, `gate8_audio_overlay.py` |
| `ps2xRuntime/src/lib/gate3_rrv_intc.inc` | new (RRV-authored) | `gate4_lazy_checkpoint_overlay.py` |
| `ps2xRuntime/src/lib/gate3_rrv_temporal_owner.inc` | new (RRV-authored) | `gate4_lazy_checkpoint_overlay.py` |
| `ps2xRuntime/src/lib/gate3_temporal_runtime.inc` | new (RRV-authored) | `gate4_owner_timeline_overlay.py`, `gate4_owner_stream_overlay.py`, `gate4_lazy_checkpoint_overlay.py` |
| `ps2xRuntime/src/lib/ps2_audio.cpp` | edited | base / Gate-3 composition |
| `ps2xRuntime/src/lib/ps2_gif_arbiter.cpp` | edited | `gate4_owner_timeline_overlay.py` |
| `ps2xRuntime/src/lib/ps2_gs_gpu.cpp` | edited | `gate4_lazy_checkpoint_overlay.py` |
| `ps2xRuntime/src/lib/ps2_memory.cpp` | edited | `gate3_temporal_memory.py`, `gate4_owner_timeline_overlay.py`, `gate4_owner_stream_overlay.py`, `gate4_lazy_checkpoint_overlay.py` |
| `ps2xRuntime/src/lib/ps2_pad.cpp` | edited | `pad_rumble_overlay.py` |
| `ps2xRuntime/src/lib/ps2_runtime.cpp` | edited | `gate3_guest_admission.py`, `gate4_owner_timeline_overlay.py`, `gate4_owner_stream_overlay.py`, `gate4_lazy_checkpoint_overlay.py`, `gate4_store_path_overlay.py`, `gate8_audio_overlay.py`, `vu_aot_overlay.py` |
| `ps2xRuntime/src/lib/ps2_vif1_interpreter.cpp` | edited | `gate4_vu_vif_overlay.py`, `gate4_owner_timeline_overlay.py` |
| `ps2xRuntime/src/lib/ps2_vu1.cpp` | edited | `gate4_vu_vif_overlay.py`, `vu_opclamp_overlay.py`, `vu_eatan_overlay.py`, `vu_aot_overlay.py` |

`RRV_STAGE_PROVENANCE.md` is the stage's own provenance note, kept verbatim because the stage file bytes are part of the identity check. `rrv-stage-map.json` maps every stage file to its frozen source.

## Edits after the freeze

- `ps2xRecomp/CMakeLists.txt`, `ps2xAnalyzer/CMakeLists.txt`: `${CMAKE_SOURCE_DIR}/ps2x...` →
  `${CMAKE_CURRENT_SOURCE_DIR}/../ps2x...` so the analyzer and recompiler can be built from the RRV
  repository (`-DRRV_BUILD_RECOMPILER=ON`) instead of only as a top-level project.
- `ps2xRuntime/src/lib/ps2_runtime.cpp`: the three stage-era includes `gate3_guest_rtc.inc`,
  `gate3_rrv_guest_time.inc`, `gate3_rrv_ee_timers.inc` now name the live sources they always were
  (`rrv_guest_rtc.cpp`, `rrv_guest_time.cpp`, `rrv_ee_timers.cpp`, found in `src/guest-time`): no build-local copies.
- `ps2xRuntime/include/ps2_runtime_macros.h`, `src/lib/Kernel/Syscalls/System.cpp`, `src/lib/ps2_memory.cpp`,
  `src/lib/ps2_vu1.cpp`: SPDX / PCSX2 provenance header lines added (they adapt PCSX2 logic); no code change.
- `CMakeLists.txt`: `ps2xStudio` (upstream's GUI) and `ps2xTest` (its tests) are added only if their directories exist. The product never builds
  it, and the public Fukami export leaves it out (its bundled fonts carry no licence file).
- `ps2xRuntime/cmake/ReleaseMode.cmake` (Windows port): a clang-cl branch ahead of the `MSVC` one. clang-cl sets `MSVC` too, and
  that branch is for cl.exe (`/fp:fast`, `/GL`, `/LTCG`): fast-math would break the bit-exact guest FPU/VU results. clang-cl gets
  `/O2`-class options only; ThinLTO comes from `INTERPROCEDURAL_OPTIMIZATION_RELEASE` (`-flto=thin`).
- Windows port, runtime sources (clang-cl, MSVC ABI): `ps2xRuntime/include/ThreadNaming.h` includes `windows.h` instead of
  declaring the Win32 calls by hand (the declarations clashed with the real header); `src/lib/gate3_temporal_runtime.inc`
  reads the thread CPU time with `GetThreadTimes` where it used `clock_gettime(CLOCK_THREAD_CPUTIME_ID)` and the process CPU
  time with `GetProcessTimes` where it used `getrusage` (start-proc-cpu.txt);
  `src/lib/gate3_guest_admission_loader.inc` takes the UTC offset from `localtime_s` + `_mkgmtime` where it used
  `tm_gmtoff`; `src/lib/Kernel/Stubs/MemoryCard.cpp` flushes a saved file with `_commit` (opened `r+b`, because
  `FlushFileBuffers` needs write access) where it used `fsync`.
- `ps2xRuntime/include/ps2_runtime.h`, `src/lib/gate3_guest_admission_runtime.inc`: `gate3ChargeNamedHleV1` keeps the
  cost entry it found for a name's address (64 slots, the text compared on every use) instead of building a
  `std::string` and walking the map on every call. Same cost, same order of service; host time only.

## Wetrix 2 fork

- `ps2xRuntime/src/lib/gate3_guest_admission_runtime.inc`: an HLE name or syscall the bound
  workload does not list is charged 0 cycles (reported once) instead of throwing
  "Gate3 HLE cost unbound". Fukami's workload binds every name at 0, so this changes nothing
  for the names it lists; Wetrix calls stubs and syscalls Ridge Racer V never did.
- `ps2xRuntime/src/lib/Kernel/Stubs/DMA.cpp`: `sceDmaRecvN` and `sceDmaRecv` implemented (normal-mode receive through
  the channel registers; RenderWare copies scratchpad data back with it on fromSPR).
- `ps2xRecomp/src/lib/code_generator.cpp`: `registerAllFunctions` registers resumable entry points
  after stub, syscall and library functions (the first registration of an address wins); a
  resumable entry at a nested SDK stub's start had replaced the stub.
- `ps2xRuntime/src/lib/Kernel/Syscalls/Dispatcher.cpp`: syscalls 0x79/0x7A (SifSetReg/SifGetReg)
  go to the existing `sceSifSetReg`/`sceSifGetReg` stubs.
- `ps2xRuntime/src/lib/ps2_memory.cpp`: scratchpad DMA (channels 8/9) raises its D_STAT bit and
  delivers the completion to guest DMAC handlers; RenderWare waits for fromSPR completions.
  `WETRIX_DMA_TRACE=1` logs the first 400 DMA channel starts.
- `ps2xRuntime/src/lib/ps2_runtime.cpp`, `Kernel/Syscalls/Thread.cpp`: the main context and guest
  threads start with a user thread's CP0 Status (IE, IM2, IM3, EIE) instead of 0, so guest INTC
  handlers (Aqua Aqua's VBlank handler) can be delivered.
- `ps2xRuntime/src/lib/ps2_runtime.cpp`, `gate3_temporal_runtime.inc`: eight 16 KB callback stacks
  are reserved at the top of the guest heap when the guest sets it up; gate3 callbacks take one
  before falling back to guestMalloc (RenderWare leaves the shared heap without room for one).
- `ps2xRuntime/src/lib/ps2_memory.cpp`: a GIF/VIF chain transfer leaves the upper half of its last
  tag in CHCR bits 31:16, as on hardware; RenderWare's DMA handler checks it before kicking the
  next packet.
- `ps2xRuntime/src/lib/Kernel/Syscalls/Interrupt.cpp`: before running guest INTC handlers for a
  cause, the cause is acknowledged in INTC_STAT as the kernel does (not VBlank start/end, which the
  SyncV model owns). `WETRIX_INTC_TRACE=1` logs deliveries.
- `ps2xRuntime/src/lib/ps2_memory.cpp`: a GIF/VIF chain transfer with CHCR.TIE ends after a tag
  whose IRQ bit is set, as on hardware; RenderWare ends each queued DMA packet with one.
- `ps2xRuntime/src/lib/ps2_runtime.cpp`, `gate3_temporal_runtime.inc`: DMAC completion interrupts are
  queued and delivered at the next full checkpoint (or idle step) where the guest can take INT1
  (Status IE, EIE, IM3; not EXL/ERL), not synchronously inside the register write that started the
  transfer. Found against a reference PCSX2 trace: RenderWare's kick records its packet in flight
  after the CHCR write.
- `Interrupt.cpp`, `gate3_temporal_runtime.inc`: guest VBlank INTC handlers run once per VBlank; INTC
  causes are acknowledged again after their handlers (a timer line re-asserted during its handler ran
  it ~12 times per overflow); the quiet checkpoint path arms unless an INTC cause is actually
  deliverable (a VBlank bit left pending by a game that never calls sceGsSyncV kept every checkpoint
  on the full path).
- `Kernel/Stubs/MPEG.cpp`: without a game-specific compat layout, `sceMpegIsEnd` reports the end of
  the stream once one picture has been served (no decoder; the movie shows a blank frame).
- `ps2xRecomp/src/lib/code_generator.cpp`: the one-operand MMI instructions (PABSW, PABSH, PEXEW,
  PEXCW, PEXEH, PEXCH, PREVH, PROT3W, PCPYH) read rt, as the EE does, not rs (always `$zero` in
  their encoding), and their shuffles follow the EE manual: PEXEW/PEXEH swap elements 0 and 2,
  PEXCW/PEXCH swap 1 and 2, PROT3W rotates the low three words, PREVH reverses within each
  doubleword, PABS saturates. Aqua Aqua builds its colour-scale quadword with
  `mfc1`/`pexew`/`ppacw`, and the old PEXEW zeroed its y and w (every RenderWare vertex came out
  with green and alpha 0, so the 3D was invisible). The runtime's `PS2_PEXEW` and `PS2_PROT3W`
  macros are corrected to match (generated code no longer uses them).
- `include/ps2_runtime.h`, `src/lib/ps2_runtime.cpp`: the EE context's VU0 `vf0` starts as
  (0,0,0,1), the hardwired value, instead of zero. RenderWare's macro-mode matrix multiply adds
  the translation row through `vf0w` (`vmaddw.xyz ..., $vf0w`), so with zero every frame lost its
  parent's translation (Aqua Aqua's camera sat at (0,0,-75) instead of (4464,4464,4389)).
- `ps2xRecomp/src/lib/code_generator.cpp`: LWU zero-extends to 64 bits; it went through
  `SET_GPR_U32`, which sign-extends (that is LW). RenderWare's instancing code packs each matrix row
  with `lwu`/`dsll32`/`or`/`pcpyld`, so a negative x filled the y lane (and a negative z the w lane)
  with 0xFFFFFFFF, and the Aqua Aqua landscape's vertices landed off-screen.
- `Kernel/Stubs/SIF.cpp`: `sceSifLoadIopHeap` loads the file into the IOP heap (it returned 0
  and loaded nothing), through `writeIopHeapBytes` so the Gate-8 sound driver sees it. Aqua Aqua
  loads its sound-effect banks (AUDIO/PART1.SPU, PART2.SPU) this way; they were uploaded to SPU
  RAM as zeros.
