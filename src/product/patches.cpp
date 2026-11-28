// Aqua Aqua / Wetrix 2 override layer: the only place game behaviour changes (docs/ARCHITECTURE.md).
//
// AquaAqua's Ridge Racer V layer (src/product/patches.cpp before the Wetrix fork) held RRV's
// address-specific fixes and enhancements; this file keeps its game-independent machinery
// (library-stub binding, native hot functions, RRV_FN_HITS) and adds Wetrix's own patches.
// Game: Aqua Aqua (USA, SLUS_201.62), the NTSC release of Aqua Aqua: Wetrix 2.0.
//
// Call registerPatches() AFTER registerAllFunctions().

#include "patches.h"
#include <atomic>
#include <map>
#include "ps2_runtime_macros.h"
#include "ps2_runtime.h"
#include "runtime/rrv_fp_rounding.h"
#include "ps2_stubs.h"
#include "ps2_recompiled_functions.h"
#include "rrv_hle.h"
#include "rrv_disc_activity.h"

#include <algorithm>
#include <chrono>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// ── Display: keep a CRT read circuit enabled ──────────────────────────────
// The runtime's sceGsResetGraph never sets PMODE, and sceGsPutDispEnv copies the
// environment's PMODE (0, as sceGsSetDefDispEnv leaves it) over the register. With no
// read circuit enabled the presenter shows its magenta clear every frame. AquaAqua found
// and measured this on RRV (PMODE 0x66: EN2 with hardware's mode bits, the value read
// from a real console); the same libgraph calls do the same in Wetrix.
#include "wetrix_sdk_addrs.h" // generated/rr5/native: SDK addresses in this ELF (scripts/wetrix_generate.py)

static inline void wetrixEnablePmodeCrt(PS2Runtime& runtime) {
    runtime.memory().writeIORegister(0x12000000u, 0x00000066u);
}

static void patch_sceGsResetGraph(uint8_t* rdram, R5900Context* ctx, PS2Runtime* runtime) {
    runtime->gate3ChargeNamedHleV1(ctx, "ps2_stubs::sceGsResetGraph");
    ps2_stubs::sceGsResetGraph(rdram, ctx, runtime);
    if (runtime) wetrixEnablePmodeCrt(*runtime);
    ctx->pc = GPR_U32(ctx, 31); // jr $ra
}

// ── Sound driver: stand-in for sceSpu2Remote ─────────────────────────────
// The game drives Sony's IOP sound driver (RSPU2DRV) through sceSpu2Remote(wait, command, args...)
// and asserts (BREAK) on some results at boot. Until the sound driver is modelled (AquaAqua's
// src/audio/rspu2_driver.cpp covers Ridge Racer's commands, not these), answer as the driver would:
// 0x11 (write) returns the size transferred, 0x13 (is the transfer complete) returns 1, and anything
// else echoes its data, as AquaAqua's RRV stand-in (src/hle/spu2.cpp) does. No sound comes out.
[[maybe_unused]] static void patch_sceSpu2Remote(uint8_t*, R5900Context* ctx, PS2Runtime* runtime) {
    runtime->gate3ChargeNamedHleV1(ctx, "patch:sceSpu2Remote");
    const uint32_t command = GPR_U32(ctx, 5), data = GPR_U32(ctx, 6), size = GPR_U32(ctx, 7);
    static const bool trace = [] { const char* v = std::getenv("WETRIX_RPC_TRACE"); return v && v[0] == '1'; }();
    static int logged = 0;
    if (trace && logged++ < 3000)
        std::fprintf(stderr, "[spu2remote] wait=%x cmd=%x a2=%x a3=%x t0=%x t1=%x ra=%x\n", GPR_U32(ctx, 4), command, data, size,
                     GPR_U32(ctx, 8), GPR_U32(ctx, 9), GPR_U32(ctx, 31));
    uint32_t result = data;
    if (command == 0x11u)
        result = size;
    else if (command == 0x13u)
        result = 1u;
    SET_GPR_S32(ctx, 2, static_cast<int32_t>(result));
    ctx->pc = GPR_U32(ctx, 31); // jr $ra
}

// ── Movies: skipped until MPEG/IPU decoding exists ───────────────────────
// The boot sequence (0x14F2B8) plays the RenderWare-logo movie (cdrom0:\USR\RW.PSS;1, the only PSS the
// US release uses) in three calls: 0x14F740 opens it (decode thread, semaphores, a 768-wide display),
// 0x14F510 plays it, 0x14F928 tears it down. The runtime's libmpeg stand-ins never deliver a stream, so
// playback waited forever. Until movies are decoded, all three return at once. WETRIX_MOVIES=1 keeps them.
namespace wetrix { constexpr uint32_t kMovieCalls[] = {0x0014F740u, 0x0014F510u, 0x0014F928u}; } // SLUS_201.62
static void patch_playMovie(uint8_t*, R5900Context* ctx, PS2Runtime* runtime) {
    runtime->gate3ChargeNamedHleV1(ctx, "patch:playMovie");
    SET_GPR_S32(ctx, 2, 0);
    ctx->pc = GPR_U32(ctx, 31); // jr $ra
}

// ── Diagnostic: RenderWare pipeline selection (WETRIX_PIPE_TRACE=1) ──────
// 0x1B88E8 picks the VU1 microcode variant from the pipeline table at 0x21D7C0 using a flag byte
// and field 0x24 of its argument; logs the argument's first words for the first 40 calls.
namespace wetrix { constexpr uint32_t kPipeSelect = 0x001B88E8u; } // SLUS_201.62
// Load-time work: the recursive byte-box subdivision that takes most of each LOADING screen once
// the files are read. One call can last the whole screen: while one is in progress, fast loads
// leave the game unpaced.
namespace wetrix { constexpr uint32_t kLoadWork = 0x001AF578u; } // SLUS_201.62
// Widescreen (Hor+): WETRIX_WIDESCREEN=<w>:<h> widens every RenderWare camera's view window by
// (w/h)/(4/3) while RwCameraSetViewWindow (0x191510: camera+0x68 view window, +0x70 its reciprocal,
// then the frustum) runs, so the 3D shows more at the sides at the same height; the caller's RwV2d is
// restored afterwards. The 4:3 framebuffer is then shown at w:h (RRV_PCSX2_GS_ASPECT).
namespace wetrix { constexpr uint32_t kRwCameraSetViewWindow = 0x00191510u; } // SLUS_201.62
static PS2Runtime::RecompiledFunction g_setViewWindowOrig = nullptr;
static float g_widescreenScale = 1.0f;
static void patch_setViewWindow(uint8_t* rdram, R5900Context* ctx, PS2Runtime* runtime) {
    // WETRIX_WIDESCREEN_SKIP=<hex camera>[,...] (developer): leave those cameras at 4:3.
    static const std::vector<uint32_t> skip = [] {
        std::vector<uint32_t> v;
        if (const char* e = std::getenv("WETRIX_WIDESCREEN_SKIP"))
            for (const char* p = e; *p;) {
                char* end = nullptr;
                const unsigned long a = std::strtoul(p, &end, 16);
                if (end == p) break;
                v.push_back(uint32_t(a));
                p = *end == ',' ? end + 1 : end;
            }
        return v;
    }();
    if (std::find(skip.begin(), skip.end(), GPR_U32(ctx, 4)) != skip.end()) {
        g_setViewWindowOrig(rdram, ctx, runtime);
        return;
    }
    uint8_t* vw = getMemPtr(rdram, GPR_U32(ctx, 5));
    float x = 0.0f;
    if (vw) {
        std::memcpy(&x, vw, 4);
        const float wide = x * g_widescreenScale;
        std::memcpy(vw, &wide, 4);
    }
    {
        static const bool trace = [] { const char* t = std::getenv("WETRIX_WIDESCREEN_TRACE"); return t && t[0] == '1'; }();
        static int lines = 0;
        if (trace && vw && lines < 400) {
            float y = 0.0f;
            std::memcpy(&y, vw + 4, 4);
            ++lines;
            std::fprintf(stderr, "[wetrix] view window camera=%08x x=%.4f y=%.4f ra=%08x\n", GPR_U32(ctx, 4), double(x),
                         double(y), GPR_U32(ctx, 31));
        }
    }
    g_setViewWindowOrig(rdram, ctx, runtime);
    if (vw)
        std::memcpy(vw, &x, 4);
}

// WETRIX_CAM_TRACE=<hex>[,<hex>...] (developer): log $a0 and the RwCamera view window (+0x68, +0x6C) and view
// offset (+0x78, +0x7C) at each call of those functions, for the first 400 calls.
static std::map<uint32_t, PS2Runtime::RecompiledFunction>& camTraceOrig() { static std::map<uint32_t, PS2Runtime::RecompiledFunction> m; return m; }
static void patch_camTrace(uint8_t* rdram, R5900Context* ctx, PS2Runtime* runtime) {
    const uint32_t fn = ctx->pc;
    static int lines = 0;
    if (lines < 400) {
        ++lines;
        const uint32_t cam = GPR_U32(ctx, 4);
        float f[4] = {};
        if (uint8_t* p = getMemPtr(rdram, cam)) {
            std::memcpy(&f[0], p + 0x68, 4); std::memcpy(&f[1], p + 0x6C, 4);
            std::memcpy(&f[2], p + 0x78, 4); std::memcpy(&f[3], p + 0x7C, 4);
        }
        std::fprintf(stderr, "[cam] fn=%08x a0=%08x vw=%.4f,%.4f off=%.4f,%.4f ra=%08x\n", fn, cam, double(f[0]), double(f[1]),
                     double(f[2]), double(f[3]), GPR_U32(ctx, 31));
    }
    camTraceOrig()[fn](rdram, ctx, runtime);
}

// WETRIX_DT_TRACE=1 (developer): after each call of the frame-time function 0x110428, log the timer words it
// reads (T0-based times at gp-0x7674 / gp-0x7670 / gp-0x77FC, the overflow word at gp-0x6238) and the
// float results at gp-0x76D8 and gp-0x787C, for the first 20000 calls.
static PS2Runtime::RecompiledFunction g_dtOrig = nullptr;
static void patch_dtTrace(uint8_t* rdram, R5900Context* ctx, PS2Runtime* runtime) {
    g_dtOrig(rdram, ctx, runtime);
    static int lines = 0;
    if (lines >= 20000) return;
    ++lines;
    const uint32_t gp = GPR_U32(ctx, 28);
    auto u32 = [&](int off) { uint32_t v = 0; if (uint8_t* p = getMemPtr(rdram, gp + off)) std::memcpy(&v, p, 4); return v; };
    auto f32 = [&](int off) { float v = 0; if (uint8_t* p = getMemPtr(rdram, gp + off)) std::memcpy(&v, p, 4); return v; };
    std::fprintf(stderr, "[dt] n=%d start=%08x end=%08x base=%08x hi=%08x dt=%g el=%g k=%g,%g\n", lines, u32(-0x7674), u32(-0x7670),
                 u32(-0x77FC), u32(-0x6238), double(f32(-0x76D8)), double(f32(-0x787C)), double(f32(-0x7EE4)), double(f32(-0x7EE0)));
}

// WETRIX_FN_TRACE=<hex>[,<hex>...] (developer): log $ra, $a0-$a2, $f12 and the 12 floats at $a1 at each call of
// those functions and $v0, $v1, $f0 on return, 60000 lines at most. WETRIX_FN_TRACE_AFTER=<hex>: only once that function has been called.
static std::map<uint32_t, PS2Runtime::RecompiledFunction>& fnTraceOrig() { static std::map<uint32_t, PS2Runtime::RecompiledFunction> m; return m; }
static std::atomic<bool> g_fnTraceOn{false};
static PS2Runtime::RecompiledFunction g_fnTraceAfterOrig = nullptr;
static void patch_fnTraceAfter(uint8_t* rdram, R5900Context* ctx, PS2Runtime* runtime) {
    if (!g_fnTraceOn.exchange(true)) std::fprintf(stderr, "[fn] trace on\n");
    g_fnTraceAfterOrig(rdram, ctx, runtime);
}
static void patch_fnTrace(uint8_t* rdram, R5900Context* ctx, PS2Runtime* runtime) {
    const uint32_t fn = ctx->pc;
    static int lines = 0;
    if (g_fnTraceOn.load(std::memory_order_relaxed) && lines < 60000) {
        ++lines;
        float f[12] = {};
        if (uint8_t* p = getMemPtr(rdram, GPR_U32(ctx, 5))) std::memcpy(f, p, sizeof f);
        float f12; std::memcpy(&f12, &ctx->f[12], 4);
        std::fprintf(stderr, "[fn] %06x ra=%06x a0=%016llx a1=%016llx a2=%08x f12=%g |", fn, GPR_U32(ctx, 31),
                     (unsigned long long)GPR_U64(ctx, 4), (unsigned long long)GPR_U64(ctx, 5), GPR_U32(ctx, 6), double(f12));
        for (float v : f) std::fprintf(stderr, " %g", double(v));
        std::fputc('\n', stderr);
    }
    fnTraceOrig()[fn](rdram, ctx, runtime);
    if (g_fnTraceOn.load(std::memory_order_relaxed) && lines < 60000) {
        ++lines;
        float f0; std::memcpy(&f0, &ctx->f[0], 4);
        std::fprintf(stderr, "[fn] %06x ret v0=%016llx v1=%016llx f0=%g\n", fn, (unsigned long long)GPR_U64(ctx, 2),
                     (unsigned long long)GPR_U64(ctx, 3), double(f0));
    }
}

// WETRIX_FAST_LOADS=1; asked by the LOADING bar waits in the generated code (scripts/wetrix_generate.py).
bool wetrixFastLoadsV1() {
    static const bool on = [] { const char* e = std::getenv("WETRIX_FAST_LOADS"); return e && e[0] == '1'; }();
    return on;
}
static PS2Runtime::RecompiledFunction g_loadWorkOrig = nullptr;
static void patch_loadWork(uint8_t* rdram, R5900Context* ctx, PS2Runtime* runtime) {
    struct Active {
        Active() { rrv::g_loadWorkActive.fetch_add(1, std::memory_order_relaxed); }
        ~Active() { rrv::g_loadWorkActive.fetch_sub(1, std::memory_order_relaxed); rrv::noteLoadActivity(); }
    } active;
    g_loadWorkOrig(rdram, ctx, runtime);
}
static PS2Runtime::RecompiledFunction g_pipeSelectOrig = nullptr;
static void patch_pipeSelectTrace(uint8_t* rdram, R5900Context* ctx, PS2Runtime* runtime) {
    static int n = 0;
    static const bool trace = [] { const char* v = std::getenv("WETRIX_PIPE_TRACE"); return v && v[0] == '1'; }();
    if (!trace) n = 1000;
    if (n == 0) { // WETRIX_PIPE_DUMP=<path>: EE RAM at the first call
        if (const char* path = std::getenv("WETRIX_PIPE_DUMP"))
            if (FILE* f = std::fopen(path, "wb")) { std::fwrite(rdram, 1, PS2_RAM_SIZE, f); std::fclose(f); }
    }
    if (n++ < 40) {
        const uint32_t a0 = GPR_U32(ctx, 4);
        uint32_t w[16] = {};
        if (const uint8_t* p = getConstMemPtr(rdram, a0)) std::memcpy(w, p, sizeof w);
        std::fprintf(stderr, "[pipe-select] a0=%08x", a0);
        for (int i = 0; i < 16; ++i) std::fprintf(stderr, " %08x", w[i]);
        std::fputc('\n', stderr);
    }
    // WETRIX_FORCE_NOCLIP=1 (experiment): mark every object fully in view, so the no-clipping
    // microcode variant is chosen.
    static const bool noclip = [] { const char* v = std::getenv("WETRIX_FORCE_NOCLIP"); return v && v[0] == '1'; }();
    if (noclip) {
        if (uint8_t* p = getMemPtr(rdram, GPR_U32(ctx, 4) + 0x24)) { const uint32_t two = 2; std::memcpy(p, &two, 4); }
    }
    g_pipeSelectOrig(rdram, ctx, runtime);
}

// ── Library-import stubs (from AquaAqua) ────────────────────────────────────
// The recompiler emits C++ bodies for rrv.toml `stubs` but not `untracked_stubs`.
// We bind the missing ones to their ps2_stubs:: handlers at runtime.  The raw
// ps2_stubs functions do NOT advance ctx->pc, so when one is reached via direct
// dispatch the dispatch loop re-enters it forever ("PC not updating").  Wrap each
// in a trampoline that runs the handler then performs jr $ra, exactly like the
// generated stub wrappers do.

// Untracked imports bypass generated HLE wrappers. Keep each binding's exact
// name so the trampoline can consume the same explicit cost as a generated
// import, including when reached through nested lookupFunction() dispatch.
struct RrvBoundStub { PS2Runtime::RecompiledFunction fn; const char* name; };
static std::unordered_map<uint32_t, RrvBoundStub>& rrvStubMap() {
    static std::unordered_map<uint32_t, RrvBoundStub> m;
    return m;
}

static void rrvStubTrampoline(uint8_t* rdram, R5900Context* ctx, PS2Runtime* runtime) {
    const uint32_t entry = ctx->pc;
    auto& m = rrvStubMap();
    if (auto it = m.find(entry); it != m.end() && it->second.fn) {
        const auto& bound = it->second;
        std::string costName = "ps2_stubs::";
        costName += bound.name;
        if (std::string_view{bound.name} == "sceGsSyncV") {
            bound.fn(rdram, ctx, runtime); // Charge only after the modeled wait returns.
            runtime->gate3ChargeNamedHleV1(ctx, costName.c_str());
        } else {
            runtime->gate3ChargeNamedHleV1(ctx, costName.c_str());
            bound.fn(rdram, ctx, runtime);
        }
    }
    if (ctx->pc == entry) {
        ctx->pc = GPR_U32(ctx, 31); // jr $ra — avoid dispatch-loop re-entry
    }
}

// Resolve a stub name to its ps2_stubs:: function pointer via the shared call
// list.  Returns nullptr for names without an implementation (compiler-rt,
// unimplemented imports) so they are left unregistered rather than mis-bound.
static PS2Runtime::RecompiledFunction rrvResolveStub(std::string_view n) {
#define RRV_RESOLVE_STUB(name) if (n == std::string_view{#name}) return &ps2_stubs::name;
    PS2_STUB_LIST(RRV_RESOLVE_STUB)
#undef RRV_RESOLVE_STUB
    return nullptr;
}


// ── RRV_FN_HITS=<hex>[,<hex>...] — guest-function call counter ───────────────
// A trampoline over the listed guest addresses that counts entries and forwards
// to whatever body was registered before it, so "is this routine running in
// this scene at all?" is one run instead of a bisect. Counts are dumped by the
// per-frame patch whenever scenePhase changes (and at exit). Default off.
namespace {
std::map<uint32_t, PS2Runtime::RecompiledFunction>& rrvFnHitOrig() {
    static std::map<uint32_t, PS2Runtime::RecompiledFunction> m;
    return m;
}
std::map<uint32_t, std::atomic<uint64_t>>& rrvFnHitCount() {
    static std::map<uint32_t, std::atomic<uint64_t>> m;
    return m;
}
void rrvFnHitTrampoline(uint8_t* rdram, R5900Context* ctx, PS2Runtime* runtime) {
    const uint32_t pc = ctx->pc;
    auto& counts = rrvFnHitCount();
    auto c = counts.find(pc);
    if (c != counts.end())
        c->second.fetch_add(1, std::memory_order_relaxed);
    auto o = rrvFnHitOrig().find(pc);
    if (o != rrvFnHitOrig().end() && o->second)
        o->second(rdram, ctx, runtime);
}
} // namespace

void rrvDumpFnHits(const char* why) {
    if (rrvFnHitCount().empty())
        return;
    std::fprintf(stderr, "[fn-hits] %s:", why);
    for (auto& kv : rrvFnHitCount())
        std::fprintf(stderr, " %08x=%llu", kv.first,
                     (unsigned long long)kv.second.load(std::memory_order_relaxed));
    std::fputc('\n', stderr);
}

// ── Native hot functions (from AquaAqua; list in scripts/wetrix_generate.py) ─
#include <array>
#include <utility>
namespace rrv_native {
struct Word { uint32_t pc, word; };
using Fn = void (*)(uint8_t*, R5900Context*, PS2Runtime*);
struct Entry { uint32_t address; const char* name; Fn original; Fn native; const Word* words; size_t count; };
// Same switch as the runtime's rrvSprFastV1 (RRV_GATE4_SPR_FAST=0 disables).
inline const bool kSprFast = [] { const char* v = std::getenv("RRV_GATE4_SPR_FAST"); return !(v && v[0] == '0'); }();
// The clock of one native function. Its fields must stay in host registers: a native function runs
// the checkpoint test before every guest instruction, and guest stores (through uint8_t*) may alias
// anything whose address has escaped. So no member function that is not inlined takes `this`, and
// nothing outside is handed a reference: the slow paths receive and return the counters by value
// (State), and hooks get the scalars they need. Host disassembly of 2026-10-02 (the address did
// escape, through the out-of-line slow path): five loads and three stores of clock fields per
// guest instruction.
struct Clock {
    struct State { uint64_t c, base, lim, gen, lastck; bool any; };
    PS2Runtime* rt; R5900Context* ctx; uint8_t* spr_;
    uint64_t c = 0, base = 0, lim = 0, gen = 0, lastck = 0; bool any = false;
    __attribute__((always_inline)) Clock(PS2Runtime* r, R5900Context* x) : rt(r), ctx(x), spr_(r->memory().getScratchpad()) { reload(); }
    __attribute__((always_inline)) ~Clock() { sync(); }
    Clock(const Clock&) = delete; Clock& operator=(const Clock&) = delete;
    __attribute__((always_inline)) inline State state() const { return State{c, base, lim, gen, lastck, any}; }
    __attribute__((always_inline)) inline void set(const State& s) { c = s.c; base = s.base; lim = s.lim; gen = s.gen; lastck = s.lastck; any = s.any; }
    // Re-read the runtime after it may have run: cycle count and lazy window.
    __attribute__((always_inline)) inline void reload() { uint64_t g = 0; c = base = rt->gate4NativeCyclesV1(); lim = rt->gate4NativeLimitV1(ctx, g); gen = g; any = false; }
    // Publish the local count exactly as the per-instruction calls would have.
    __attribute__((always_inline)) inline void sync() { if (c != base || any) { rt->gate4NativeCommitV1(ctx, c, lastck, any); base = c; any = false; } }
    __attribute__((always_inline)) inline bool quiet() const { return rrv::guest_time::quiet_generation.load(std::memory_order_relaxed) == gen; }
    // gate3CheckpointV1: the lazy fast path, else the real checkpoint.
    // Always inline: in the largest function the compiler called it instead (199 of its sites, Steam Deck
    // profile 2026-10-02), a call and a return around two compares.
    __attribute__((always_inline)) inline void ck() { if (__builtin_expect(c < lim && quiet(), true)) { lastck = c; any = true; } else set(slow(rt, ctx, state())); }
    __attribute__((always_inline)) inline void begin() { ++c; }
    // Back-edge scheduler check: a no-op while the armed window's generation holds.
    __attribute__((always_inline)) inline bool preempt() {
        if (lim != 0 && quiet()) return false;
        sync(); const bool r = rt->shouldPreemptGuestExecution(); reload(); return r;
    }
    __attribute__((always_inline)) inline void signal(R5900Context* x, PS2Exception e) { set(signalSlow(rt, ctx, x, e, state())); }
    __attribute__((always_inline)) inline void vu0(uint8_t* rdram, R5900Context* x, uint32_t address) { sync(); rt->executeVU0Microprogram(rdram, x, address); reload(); }
    __attribute__((always_inline)) inline void brk(uint8_t* rdram, R5900Context* x) { set(brkSlow(rt, ctx, rdram, x, state())); }
    // The runtime's scratchpad fast path (rrvSprFastV1), inline.
    __attribute__((always_inline)) inline uint8_t* spr(uint32_t vaddr, uint32_t size) const {
        const uint32_t offset = vaddr - PS2_SCRATCHPAD_BASE;
        if (!kSprFast || g_ps2PathWatchArmed || offset >= PS2_SCRATCHPAD_SIZE || (vaddr & (size - 1u)) != 0u) return nullptr;
        return spr_ ? spr_ + offset : nullptr;
    }
private:
    // The slow paths: commit, call the runtime, re-read. By value in and out (see above).
    static inline void commit(PS2Runtime* rt, R5900Context* ctx, State& s) {
        if (s.c != s.base || s.any) { rt->gate4NativeCommitV1(ctx, s.c, s.lastck, s.any); s.base = s.c; s.any = false; }
    }
    static inline void reread(PS2Runtime* rt, R5900Context* ctx, State& s) {
        s.c = s.base = rt->gate4NativeCyclesV1(); s.lim = rt->gate4NativeLimitV1(ctx, s.gen); s.any = false;
    }
    __attribute__((noinline)) static State slow(PS2Runtime* rt, R5900Context* ctx, State s) { commit(rt, ctx, s); rt->gate3CheckpointV1(ctx); reread(rt, ctx, s); return s; }
    __attribute__((noinline)) static State signalSlow(PS2Runtime* rt, R5900Context* ctx, R5900Context* x, PS2Exception e, State s) { commit(rt, ctx, s); rt->SignalException(x, e); reread(rt, ctx, s); return s; }
    __attribute__((noinline)) static State brkSlow(PS2Runtime* rt, R5900Context* ctx, uint8_t* rdram, R5900Context* x, State s) { commit(rt, ctx, s); rt->handleBreak(rdram, x); reread(rt, ctx, s); return s; }
};
} // namespace rrv_native
// Hand-written native routines the generated native functions hook (tools/ee-native --hook).
#pragma push_macro("READ8")
#pragma push_macro("READ16")
#pragma push_macro("READ32")
#pragma push_macro("READ64")
#pragma push_macro("READ128")
#pragma push_macro("WRITE8")
#pragma push_macro("WRITE16")
#pragma push_macro("WRITE32")
#pragma push_macro("WRITE64")
#pragma push_macro("WRITE128")
#undef READ8
#undef READ16
#undef READ32
#undef READ64
#undef READ128
#undef WRITE8
#undef WRITE16
#undef WRITE32
#undef WRITE64
#undef WRITE128
#define RRV_NATIVE_READ(T, N, addr) ([&]() -> T { const uint32_t _a = (uint32_t)(addr); \
    if (!PS2Runtime::isSpecialAddress(_a)) return FAST_READ##N(_a); \
    if (uint8_t* _p = rrvNative.spr(_a, sizeof(T))) { T _v; std::memcpy(&_v, _p, sizeof(T)); return _v; } \
    rrvNative.sync(); const T _v = runtime->Load##N(rdram, ctx, _a); rrvNative.reload(); return _v; }())
#define READ8(addr) RRV_NATIVE_READ(uint8_t, 8, addr)
#define READ16(addr) RRV_NATIVE_READ(uint16_t, 16, addr)
#define READ32(addr) RRV_NATIVE_READ(uint32_t, 32, addr)
#define READ64(addr) RRV_NATIVE_READ(uint64_t, 64, addr)
#define READ128(addr) RRV_NATIVE_READ(__m128i, 128, addr)
#define RRV_NATIVE_WRITE(T, N, NAME, addr, val) do { const uint32_t _a = (addr); \
    if (PS2Runtime::isSpecialAddress(_a)) { \
        if (uint8_t* _p = rrvNative.spr(_a, sizeof(T))) { const T _v = (T)(val); std::memcpy(_p, &_v, sizeof(T)); } \
        else { rrvNative.sync(); runtime->Store##N(rdram, ctx, _a, (val)); rrvNative.reload(); } } \
    else { ps2TraceGuestWrite(rdram, _a, sizeof(T), (T)(val), 0u, NAME, ctx); FAST_WRITE##N(_a, (val)); } } while (0)
#define WRITE8(addr, val) RRV_NATIVE_WRITE(uint8_t, 8, "WRITE8", addr, val)
#define WRITE16(addr, val) RRV_NATIVE_WRITE(uint16_t, 16, "WRITE16", addr, val)
#define WRITE32(addr, val) RRV_NATIVE_WRITE(uint32_t, 32, "WRITE32", addr, val)
#define WRITE64(addr, val) RRV_NATIVE_WRITE(uint64_t, 64, "WRITE64", addr, val)
#define WRITE128(addr, val) do { const uint32_t _a = (addr); const __m128i _value = (val); \
    if (PS2Runtime::isSpecialAddress(_a)) { \
        if (uint8_t* _p = rrvNative.spr(_a, 16u)) { std::memcpy(_p, &_value, 16u); } \
        else { rrvNative.sync(); runtime->Store128(rdram, ctx, _a, _value); rrvNative.reload(); } } \
    else { const uint64_t _lo = static_cast<uint64_t>(PS2_EXTRACT_EPI64_0(_value)); \
        const uint64_t _hi = static_cast<uint64_t>(PS2_EXTRACT_EPI64_1(_value)); \
        ps2TraceGuestWrite(rdram, _a, 16u, _lo, _hi, "WRITE128", ctx); FAST_WRITE128(_a, _value); } } while (0)
#include "rrv_ee_native.inc"  // game-derived native hot functions: generated/rr5/native (RRV_GENERATED_INCLUDE_DIR)
#undef RRV_NATIVE_READ
#undef RRV_NATIVE_WRITE
#pragma pop_macro("READ8")
#pragma pop_macro("READ16")
#pragma pop_macro("READ32")
#pragma pop_macro("READ64")
#pragma pop_macro("READ128")
#pragma pop_macro("WRITE8")
#pragma pop_macro("WRITE16")
#pragma pop_macro("WRITE32")
#pragma pop_macro("WRITE64")
#pragma pop_macro("WRITE128")
namespace rrv_native {
constexpr size_t kCount = sizeof(rrv_native_entries) / sizeof(rrv_native_entries[0]);
uint64_t g_calls[kCount] = {}, g_fallbacks = 0;
bool wordsMatch(const uint8_t* rdram, const Entry& e) {
    for (size_t i = 0; i < e.count; ++i) {
        const uint8_t* p = getMemPtr(const_cast<uint8_t*>(rdram), e.words[i].pc);
        uint32_t w = 0;
        if (!p) return false;
        std::memcpy(&w, p, 4);
        if (w != e.words[i].word) return false;
    }
    return true;
}
template <size_t I>
void thunk(uint8_t* rdram, R5900Context* ctx, PS2Runtime* runtime) {
    static int state = 0; // 0 unchecked, 1 native, 2 original
    const Entry& e = rrv_native_entries[I];
    if (__builtin_expect(state != 1, false)) {
        if (state == 0) {
            state = wordsMatch(rdram, e) ? 1 : 2;
            if (state == 2) {
                ++g_fallbacks;
                std::fprintf(stderr, "[native] %s: guest code differs from its generation words; original kept\n", e.name);
            }
        }
        if (state == 2) { e.original(rdram, ctx, runtime); return; }
    }
    ++g_calls[I];
    e.native(rdram, ctx, runtime);
}
template <size_t... I>
constexpr std::array<Fn, sizeof...(I)> thunks(std::index_sequence<I...>) { return {&thunk<I>...}; }
void registerAll(PS2Runtime& runtime) {
    static constexpr auto table = thunks(std::make_index_sequence<kCount>{});
    size_t n = 0;
    // RRV_RR5_NATIVE_COUNT=N (developer): only the first N functions of the list, to find the one behind
    // a difference by halving.
    size_t count = kCount;
    if (const char* v = std::getenv("RRV_RR5_NATIVE_COUNT"); v && v[0])
        count = std::min<size_t>(kCount, static_cast<size_t>(std::strtoull(v, nullptr, 10)));
    for (size_t i = 0; i < count; ++i) {
        const Entry& e = rrv_native_entries[i];
        if (!runtime.hasFunction(e.address)) continue;
        // Only replace the generated original, never another patch.
        if (runtime.lookupFunction(e.address) != e.original) continue;
        runtime.registerFunction(e.address, table[i]);
        ++n;
    }
    std::fprintf(stderr, "[native] native hot functions: %zu of %zu registered\n", n, kCount);
    static const bool atExit = [] { std::atexit([] {
        std::fprintf(stderr, "[native] calls:");
        for (size_t i = 0; i < kCount; ++i)
            std::fprintf(stderr, " %s=%llu", rrv_native_entries[i].name, (unsigned long long)g_calls[i]);
        std::fprintf(stderr, " fallbacks=%llu\n", (unsigned long long)g_fallbacks);
    }); return true; }();
    (void)atExit;
}
} // namespace rrv_native

// ── Registration entry point ──────────────────────────────────────────────
void registerPatches(PS2Runtime& runtime)
{
    { const char* trace = std::getenv("RRV_GATE3_SEMANTIC_TRACE"); runtime.gate3SetCdDigestV1(trace && trace[0]); }

    // WETRIX_WATCH=<hex addr>,...: print the 32-bit word (and as float) at each address every 5 s.
    if (const char* spec = std::getenv("WETRIX_WATCH"); spec && spec[0]) {
        static std::vector<uint32_t> addrs;
        for (const char* p = spec; *p;) {
            char* end = nullptr;
            const uint32_t a = static_cast<uint32_t>(std::strtoul(p, &end, 16));
            if (end == p) break;
            addrs.push_back(a);
            p = (*end == ',') ? end + 1 : end;
        }
        static PS2Runtime* rtw = &runtime;
        std::thread([] {
            for (int t = 5;; t += 5) {
                std::this_thread::sleep_for(std::chrono::seconds(5));
                std::fprintf(stderr, "[watch] t=%d", t);
                for (const uint32_t a : addrs) {
                    uint32_t w = 0;
                    if (const uint8_t* p = getConstMemPtr(rtw->memory().getRDRAM(), a)) std::memcpy(&w, p, 4);
                    float f; std::memcpy(&f, &w, 4);
                    std::fprintf(stderr, " %08x=%08x(%.2f)", a, w, f);
                }
                std::fputc('\n', stderr);
            }
        }).detach();
    }

    // WETRIX_QUIET_STATS=1: how many instruction checkpoints took the quiet fast path, every 10 s.
    if (const char* e = std::getenv("WETRIX_QUIET_STATS"); e && e[0] == '1') {
        static PS2Runtime* rt = &runtime;
        std::thread([] {
            uint64_t lastFast = 0, lastFull = 0;
            for (;;) {
                std::this_thread::sleep_for(std::chrono::seconds(10));
                const uint64_t fast = rt->gate3QuietFastV1(), full = rt->gate3QuietFullV1();
                extern uint64_t g_wetrixQuietMiss[8];
                std::fprintf(stderr, "[quiet] fast=%llu full=%llu (last 10 s); misses: unarmed=%llu ctx=%llu cop0=%llu waits=%llu gs=%llu intc=%llu deadline=%llu\n",
                             (unsigned long long)(fast - lastFast), (unsigned long long)(full - lastFull),
                             (unsigned long long)g_wetrixQuietMiss[0], (unsigned long long)g_wetrixQuietMiss[1],
                             (unsigned long long)g_wetrixQuietMiss[2], (unsigned long long)g_wetrixQuietMiss[3],
                             (unsigned long long)g_wetrixQuietMiss[4], (unsigned long long)g_wetrixQuietMiss[5],
                             (unsigned long long)g_wetrixQuietMiss[6]);
                lastFast = fast; lastFull = full;
            }
        }).detach();
    }

    // Aqua Aqua registers a guest INTC handler (AddIntcHandler) and may set alarms. AquaAqua's runtime
    // delivers both, but refuses them unless bound: Ridge Racer V uses neither, so the paths were only
    // exercised by its asset-free tests (ps2_runtime.h, gate3BindUnqualified*PolicyV1).
    runtime.gate3BindUnqualifiedIntcHandlerPolicyV1();
    runtime.gate3BindUnqualifiedAlarmPolicyV1();

    // sceGsResetGraph: keep a read circuit enabled (see above). The display calls themselves
    // (sceGsSetDefDispEnv, sceGsPutDispEnv, sceGsSetDefDBuffDc, sceGsSwapDBuffDc) run the game's own
    // libgraph code, which writes PMODE every frame (scripts/wetrix_generate.py, UNSTUBBED_SDK_FUNCTIONS).
    runtime.registerFunction(wetrix::sdk::k_sceGsResetGraph, patch_sceGsResetGraph);

    if (const char* e = std::getenv("WETRIX_MOVIES"); !(e && e[0] == '1'))
        for (const uint32_t address : wetrix::kMovieCalls)
            runtime.registerFunction(address, patch_playMovie);

    if (const char* e = std::getenv("WETRIX_PIPE_TRACE"), *f = std::getenv("WETRIX_FORCE_NOCLIP");
        ((e && e[0] == '1') || (f && f[0] == '1')) && runtime.hasFunction(wetrix::kPipeSelect)) {
        g_pipeSelectOrig = runtime.lookupFunction(wetrix::kPipeSelect);
        runtime.registerFunction(wetrix::kPipeSelect, patch_pipeSelectTrace);
    }

#if !defined(RRV_GATE8_SPU2)
    // sceSpu2Remote: the sound driver stand-in (see above), for builds without the SPU2 core.
    // With it (RRV_GATE8_SPU2), the game's own sceSpu2Remote reaches AquaAqua's host RSPU2DRV
    // (src/audio/rspu2_driver.cpp) and BGM.IRX's RPCs reach src/audio/wetrix_bgm.cpp.
    runtime.registerFunction(wetrix::sdk::k_sceSpu2Remote, patch_sceSpu2Remote);
#endif

    if (const char* e = std::getenv("RRV_RR5_NATIVE_HOT"); e && e[0] && e[0] != '0')
        rrv_native::registerAll(runtime);

    if (const char* w = std::getenv("WETRIX_WIDESCREEN"); w && w[0] && runtime.hasFunction(wetrix::kRwCameraSetViewWindow)) {
        float rw = 0.0f, rh = 0.0f;
        if (std::sscanf(w, "%f:%f", &rw, &rh) == 2 && rw > 0.0f && rh > 0.0f && rw / rh > 4.0f / 3.0f) {
            g_widescreenScale = (rw / rh) / (4.0f / 3.0f);
            g_setViewWindowOrig = runtime.lookupFunction(wetrix::kRwCameraSetViewWindow);
            runtime.registerFunction(wetrix::kRwCameraSetViewWindow, patch_setViewWindow);
            std::fprintf(stderr, "[wetrix] widescreen %s: view windows %.3fx wider\n", w, double(g_widescreenScale));
        }
    }

    if (const char* e = std::getenv("WETRIX_FN_TRACE"); e && e[0]) {
        for (const char* p = e; *p;) {
            char* end = nullptr;
            const uint32_t addr = uint32_t(std::strtoul(p, &end, 16));
            if (end == p) break;
            if (runtime.hasFunction(addr)) {
                fnTraceOrig()[addr] = runtime.lookupFunction(addr);
                runtime.registerFunction(addr, patch_fnTrace);
            }
            p = *end == ',' ? end + 1 : end;
        }
        const char* after = std::getenv("WETRIX_FN_TRACE_AFTER");
        const uint32_t a = after ? uint32_t(std::strtoul(after, nullptr, 16)) : 0;
        if (a && runtime.hasFunction(a)) {
            g_fnTraceAfterOrig = runtime.lookupFunction(a);
            runtime.registerFunction(a, patch_fnTraceAfter);
        } else {
            g_fnTraceOn = true;
        }
    }

    if (const char* e = std::getenv("WETRIX_DT_TRACE"); e && e[0] == '1' && runtime.hasFunction(0x110428u)) {
        g_dtOrig = runtime.lookupFunction(0x110428u);
        runtime.registerFunction(0x110428u, patch_dtTrace);
    }

    if (const char* e = std::getenv("WETRIX_CAM_TRACE"); e && e[0])
        for (const char* p = e; *p;) {
            char* end = nullptr;
            const uint32_t addr = uint32_t(std::strtoul(p, &end, 16));
            if (end == p) break;
            if (runtime.hasFunction(addr)) {
                camTraceOrig()[addr] = runtime.lookupFunction(addr);
                runtime.registerFunction(addr, patch_camTrace);
            }
            p = *end == ',' ? end + 1 : end;
        }

    // After the native functions, so the wrapper calls whichever version is registered.
    if (const char* e = std::getenv("WETRIX_FAST_LOADS"); e && e[0] == '1' && runtime.hasFunction(wetrix::kLoadWork)) {
        g_loadWorkOrig = runtime.lookupFunction(wetrix::kLoadWork);
        runtime.registerFunction(wetrix::kLoadWork, patch_loadWork);
    }

    if (const char* spec = std::getenv("RRV_FN_HITS"); spec && spec[0]) {
        static const bool dumpAtExit = [] { std::atexit([] { rrvDumpFnHits("exit"); }); return true; }();
        (void)dumpAtExit;
        // RRV_FN_HITS=all arms EVERY registered entry point. That is the
        // apples-to-apples counterpart of the scratch PCSX2 build's
        // RRV_GT_BLOCKS=1 block-entry profiler: diffing the two executed sets
        // for one scene names the guest code one engine runs and the other
        // does not, without having to guess a candidate list first.
        if (std::strcmp(spec, "all") == 0) {
            const std::vector<uint32_t> addrs = runtime.allFunctionAddresses();
            for (const uint32_t addr : addrs) {
                if (!addr) continue;
                rrvFnHitOrig()[addr] = runtime.lookupFunction(addr);
                (void)rrvFnHitCount()[addr];
                runtime.registerFunction(addr, rrvFnHitTrampoline);
            }
            std::fprintf(stderr, "[fn-hits] armed ALL %zu functions\n", addrs.size());
        }
        for (const char* p = (std::strcmp(spec, "all") == 0) ? "" : spec; *p;) {
            char* end = nullptr;
            const uint32_t addr = static_cast<uint32_t>(std::strtoul(p, &end, 16));
            if (end == p) break;
            if (addr) {
                rrvFnHitOrig()[addr] = runtime.hasFunction(addr) ? runtime.lookupFunction(addr) : nullptr;
                (void)rrvFnHitCount()[addr];
                runtime.registerFunction(addr, rrvFnHitTrampoline);
                std::fprintf(stderr, "[fn-hits] armed %08x (orig=%s)\n", addr,
                             rrvFnHitOrig()[addr] ? "yes" : "none");
            }
            p = (*end == ',') ? end + 1 : end;
        }
    }

    struct StubBind { uint32_t addr; const char* name; };
    static const StubBind kStubBinds[] = {
#include "rrv_stub_addrs.inc"
    };
    for (const auto& s : kStubBinds) {
        if (runtime.hasFunction(s.addr)) {
            continue; // generated body or an explicit override above wins
        }
        if (auto fn = rrvResolveStub(s.name)) {
            rrvStubMap()[s.addr] = {fn, s.name};
            runtime.registerFunction(s.addr, rrvStubTrampoline);
        }
    }
}
