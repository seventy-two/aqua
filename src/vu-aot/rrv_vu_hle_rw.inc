// rrv_vu_hle_rw.inc — hand-written SIMD versions of RenderWare's hot VU1 loops (RRV_VU_HLE).
//
// Included inside struct VU1Interpreter::Prog (rrv_vu_prog_engine.inc): the functions work on a generated
// program's Regs. tools/vu-aot/vu_prog_gen.py calls one at the head of a loop whose instruction words match
// the loop it was written for; it runs all but the last iteration from there, four at a time in SSE lanes, and
// leaves the registers the loop head reads exactly as those iterations would have left them, so the generated
// code runs the last iteration and everything after it as before. It returns the slots it stood in for (the
// program's slot count, its budget and its statistics are unchanged), or 0 when it declines, and then the
// generated code runs the whole loop.
//
// EXACTNESS. Every value is the interpreter's formula, lane for lane, in the same order (no FMA: the runtime's VU
// sources are built with -ffp-contract=off). What it leaves out is the operand clamp (exponent 255 to the largest
// float) and the result sanitize (denormal to signed zero, exponent 255 to the largest float) of each FMAC op. They
// are the identity here, or it declines:
//   * every operand that comes from memory or from before the loop is checked once to be finite, so no FMAC
//     operand has an exponent of 255, and VU code runs rounding toward zero (ScopedVuRounding), under which an
//     overflow gives the largest float, never infinity: no result has an exponent of 255 either;
//   * a result that is denormal is either inexact, which sets MXCSR's underflow flag, or exact; an exact one
//     that is used again sets the denormal-operand flag, and the ones that are only stored (STQ, and the
//     registers handed back) are checked. The flags are cleared before and read after; either one set, or a
//     denormal among the checked values, and nothing has been written: the generated code runs the loop.
// The kernel reads everything before it writes anything, so it also declines when any address it reads (the
// vertices, the data-dependent table reads) lies in the output it writes. tests/vu_prog_diff_tests.cpp and
// RRV_VU_PROG_VERIFY=1 check the programs, these loops included, against the interpreter.
//
// x86-64 only (the MXCSR flags); other builds run the generated loops.

#if (defined(__x86_64__) || defined(_M_X64)) && !defined(USE_SSE2NEON)
#define RRV_VU_HLE_X86 1
#else
#define RRV_VU_HLE_X86 0
#endif

// What a hand-written loop reads and writes, copied out of a program's Regs and back (hleIn / hleOut, constant
// indices) so that the Regs themselves never escape the generated function and stay in host registers.
struct HleIo
{
    f32x4 vf[32];
    int32_t vi[16];
    float q;
    uint32_t branchTarget;
};
// Constant indices only (template recursion, as loadVf / storeVf): an index the compiler cannot resolve would put
// the whole Regs in memory, which made the generated programs several times slower.
template <uint32_t VF, uint32_t VI, unsigned K = 0u>
static RRV_SIMD_INLINE void hleCopy(HleIo &io, Regs &r, bool in)
{
    if constexpr (K < 32u && ((VF >> K) & 1u) != 0u)
    {
        if (in)
            io.vf[K] = r.vf[K];
        else
            r.vf[K] = io.vf[K];
    }
    if constexpr (K < 16u && ((VI >> K) & 1u) != 0u)
    {
        if (in)
            io.vi[K] = r.vi[K];
        else
            r.vi[K] = io.vi[K];
    }
    if constexpr (K + 1u < 32u)
        hleCopy<VF, VI, K + 1u>(io, r, in);
}
template <uint32_t VF, uint32_t VI>
static RRV_SIMD_INLINE void hleIn(HleIo &io, Regs &r)
{
    hleCopy<VF, VI>(io, r, true);
    io.q = r.q;
    io.branchTarget = r.branchTarget;
}
template <uint32_t VF, uint32_t VI>
static RRV_SIMD_INLINE void hleOut(Regs &r, HleIo &io)
{
    hleCopy<VF, VI>(io, r, false);
    r.q = io.q;
    r.branchTarget = io.branchTarget;
}

// Tests (-DRRV_VU_HLE_COUNT) count the calls that reached a loop with work to do and the ones that ran it.
#if defined(RRV_VU_HLE_COUNT)
static inline uint64_t hleReached = 0, hleRan = 0, hleIters = 0;
#define RRV_VU_HLE_NOTE(field, v) (field += (v))
#else
#define RRV_VU_HLE_NOTE(field, v) ((void)0)
#endif

// RRV_VU_HLE=0 turns the hand-written loops off (the generated ones run).
static bool hleEnabled()
{
    static const bool on = [] {
        const char *v = std::getenv("RRV_VU_HLE");
        return !(v && v[0] == '0' && v[1] == '\0');
    }();
    return on;
}

#if RRV_VU_HLE_X86
// The C rule of max_c (rrv_simd.h): (a > b) ? a : b.
static RRV_SIMD_INLINE __m128 hleMaxC(__m128 a, __m128 b)
{
    const __m128 m = _mm_cmpgt_ps(a, b);
    return _mm_or_ps(_mm_and_ps(m, a), _mm_andnot_ps(m, b));
}
// Lanes whose exponent is 255 (Inf / NaN), as an all-ones mask.
static RRV_SIMD_INLINE __m128i hleNonFinite(__m128 v)
{
    const __m128i e = _mm_and_si128(_mm_castps_si128(v), _mm_set1_epi32(0x7F800000));
    return _mm_cmpeq_epi32(e, _mm_set1_epi32(0x7F800000));
}
// Lanes that are denormal (not zero), as an all-ones mask.
static RRV_SIMD_INLINE __m128i hleDenormal(__m128 v)
{
    const __m128i a = _mm_and_si128(_mm_castps_si128(v), _mm_set1_epi32(0x7FFFFFFF));
    const __m128i tiny = _mm_cmplt_epi32(a, _mm_set1_epi32(0x00800000));
    return _mm_andnot_si128(_mm_cmpeq_epi32(a, _mm_setzero_si128()), tiny);
}
static RRV_SIMD_INLINE __m128 hleSplatLane(const f32x4 &v, unsigned k)
{
    return _mm_set1_ps(lane(v, k));
}
static RRV_SIMD_INLINE uint32_t hleBits(__m128 v, unsigned k)
{
    alignas(16) uint32_t t[4];
    _mm_store_si128(reinterpret_cast<__m128i *>(t), _mm_castps_si128(v));
    return t[k];
}
static RRV_SIMD_INLINE void hleSetLane(HleIo &r, unsigned reg, unsigned k, uint32_t bits)
{
    alignas(16) uint32_t t[4];
    rrv::simd::storeu_u(t, rrv::simd::as_u(r.vf[reg]));
    t[k] = bits;
    r.vf[reg] = rrv::simd::as_f(rrv::simd::loadu_u(t));
}
#endif

// Image 12 (RenderWare's unlit-or-lit triangle-list pipeline, program entry 0x1150), the output loop at 0x0f68:
// one triangle (vertices A, B, C) per iteration, 57 slots. Per vertex: transform by vf01..vf04, 1/z into Q,
// fog (max(vf14.w, z - vf21.z) * vf14.z, then a table read through vi14 / 1021.w), STQ = (u, v, 1) * q, RGBA =
// colour * vf28, XYZ = (xyz * q * vf30 + vf29) in 12.4; the triangle's back-face test sets the ADC bit of C.
// The loop is software pipelined: A and B of the next triangle are read and transformed in this one, so the loop
// head holds A's and B's values (Q, vf08, vf09, vf15, vf16, vf22, vf23, vf27, vf06) and the two pointers.
// Reads vf01-04, 14, 21, 28-30, vi07, 08, 10, 11, 14; writes Q, vf06, 08, 09, 15, 16, 22, 23, 27, vi10, 11 and the
// branch target (the hook in vu_prog_gen.py copies exactly these).
// Out of line: inlined, it made the generated programs around it several times slower (their registers spilled).
#if defined(_MSC_VER) && !defined(__clang__)
__declspec(noinline)
#else
__attribute__((noinline))
#endif
static uint32_t hleRwOut12(HleIo &r, uint8_t *vuData, uint32_t dm, uint32_t headPc, uint32_t budget)
{
#if RRV_VU_HLE_X86
    constexpr uint32_t kSlots = 57u;
    if (!hleEnabled())
        return 0u;
    const int32_t vi10 = r.vi[10], vi11 = r.vi[11], vi07 = r.vi[7];
    const int32_t span = vi07 - vi11;
    if (span < 8 || (span - 8) % 9 != 0)
        return 0u;
    const uint32_t iters = static_cast<uint32_t>((span - 8) / 9) + 1u; // from here to the loop's exit
    if (iters < 2u)
        return 0u;
    const uint32_t K = iters - 1u; // run here; the generated code runs the last one
    RRV_VU_HLE_NOTE(hleReached, 1u);
    const uint32_t qm = dm >> 4;
    if (qm != 0x3FFu || static_cast<uint64_t>(iters) * kSlots > budget || vi10 < 0 || vi11 < 0 ||
        vi10 + 12 * static_cast<int32_t>(iters) + 12 > 0x7FFF || vi07 > 0x7FFF || 9u * K > 1024u)
        return 0u;
    const uint32_t out0 = static_cast<uint32_t>(vi11);
    auto inOutput = [&](uint32_t q) { return ((q - out0) & qm) < 9u * K; };

    // Loop invariants: the matrix, the fog, colour, scale and offset vectors. All must be finite.
    __m128 m1[3], m2[3], m3[3], m4[3], s30[3], s29[3], s28[4];
    for (unsigned k = 0; k < 3u; ++k)
    {
        m1[k] = hleSplatLane(r.vf[1], k);
        m2[k] = hleSplatLane(r.vf[2], k);
        m3[k] = hleSplatLane(r.vf[3], k);
        m4[k] = hleSplatLane(r.vf[4], k);
        s30[k] = hleSplatLane(r.vf[30], k);
        s29[k] = hleSplatLane(r.vf[29], k);
    }
    for (unsigned k = 0; k < 4u; ++k)
        s28[k] = hleSplatLane(r.vf[28], k);
    const __m128 f14z = hleSplatLane(r.vf[14], 2), f14w = hleSplatLane(r.vf[14], 3), f21z = hleSplatLane(r.vf[21], 2);
    __m128i bad = _mm_setzero_si128();
    for (unsigned k = 0; k < 3u; ++k)
        bad = _mm_or_si128(bad, _mm_or_si128(_mm_or_si128(hleNonFinite(m1[k]), hleNonFinite(m2[k])),
                                             _mm_or_si128(_mm_or_si128(hleNonFinite(m3[k]), hleNonFinite(m4[k])),
                                                          _mm_or_si128(hleNonFinite(s30[k]), hleNonFinite(s29[k])))));
    for (unsigned k = 0; k < 4u; ++k)
        bad = _mm_or_si128(bad, hleNonFinite(s28[k]));
    bad = _mm_or_si128(bad, _mm_or_si128(hleNonFinite(f14z), _mm_or_si128(hleNonFinite(f14w), hleNonFinite(f21z))));
    if (_mm_movemask_epi8(bad) != 0)
        return 0u;

    const int32_t vi14 = r.vi[14], vi08 = r.vi[8];
    const __m128 one = _mm_set1_ps(1.0f), zero = _mm_setzero_ps(), sixteen = _mm_set1_ps(16.0f);
    const __m128 fmax = _mm_set1_ps(std::numeric_limits<float>::max());

    // Outputs for triangles 0..K-1, written only once the whole run has been checked.
    struct Tri
    {
        uint32_t q[9][4];
    };
    Tri out[114];
    // The handover: A's and B's values of triangle K.
    uint32_t hoQ = 0, hoPA[2] = {}, hoPB[3] = {}, hoR27[3] = {}, hoE1[3] = {}, hoUvA[2] = {}, hoFogiA = 0,
             hoUvB[2] = {}, hoFoginB = 0, hoCA[4] = {}, hoCB[4] = {};

    const unsigned csr = _mm_getcsr();
    _mm_setcsr(csr & ~0x3Fu); // status flags cleared; rounding (toward zero) and masks as they were
    bool declined = false;
    for (uint32_t g = 0; g <= K && !declined; g += 4u)
    {
        uint32_t tri[4];
        for (unsigned l = 0; l < 4u; ++l)
            tri[l] = std::min(g + l, K); // lanes past K repeat triangle K
        // Gather role R's attribute J (0 position, 1 UV, 2 colour) of the four lanes, transposed.
        auto gather = [&](unsigned role, unsigned attr, __m128 v[4]) {
            for (unsigned l = 0; l < 4u; ++l)
            {
                const uint32_t qw = static_cast<uint32_t>(vi10 + 12 * static_cast<int32_t>(tri[l]) +
                                                          static_cast<int32_t>(4u * role + attr)) & qm;
                if (inOutput(qw))
                    declined = true;
                v[l] = _mm_loadu_ps(reinterpret_cast<const float *>(vuData + qw * 16u));
            }
            _MM_TRANSPOSE4_PS(v[0], v[1], v[2], v[3]);
        };
        __m128 pos[3][4], uv[3][4], col[3][4];
        for (unsigned role = 0; role < 3u; ++role)
        {
            gather(role, 0, pos[role]);
            gather(role, 1, uv[role]);
            gather(role, 2, col[role]);
            for (unsigned k = 0; k < 3u; ++k)
                bad = _mm_or_si128(bad, hleNonFinite(pos[role][k]));
            for (unsigned k = 0; k < 2u; ++k)
                bad = _mm_or_si128(bad, hleNonFinite(uv[role][k]));
            for (unsigned k = 0; k < 4u; ++k)
                bad = _mm_or_si128(bad, hleNonFinite(col[role][k]));
        }

        __m128 P[3][3], Ps[3][3], stq[3][3], fogin[3], q[3];
        __m128i xyz[3][3], rgba[3][4], fogi[3];
        for (unsigned role = 0; role < 3u; ++role)
        {
            const __m128 *p = pos[role];
            for (unsigned k = 0; k < 3u; ++k)
            {
                // MULAw.xyz ACC, vf04, vf00w; MADDAx ACC, vf01, p.x; MADDAy ACC, vf02, p.y; MADDz P, vf03, p.z
                __m128 a = _mm_mul_ps(m4[k], one);
                a = _mm_add_ps(a, _mm_mul_ps(m1[k], p[0]));
                a = _mm_add_ps(a, _mm_mul_ps(m2[k], p[1]));
                P[role][k] = _mm_add_ps(a, _mm_mul_ps(m3[k], p[2]));
            }
            fogin[role] = _mm_sub_ps(P[role][2], f21z);                                  // SUB.z
            q[role] = _mm_or_ps(_mm_and_ps(_mm_cmpneq_ps(P[role][2], zero), _mm_div_ps(one, P[role][2])),
                                _mm_andnot_ps(_mm_cmpneq_ps(P[role][2], zero), fmax)); // DIV Q, vf00w, P.z
            const __m128 fogw = _mm_mul_ps(hleMaxC(f14w, fogin[role]), f14z);            // MAXz.w, MULz.w
            fogi[role] = _mm_cvttps_epi32(fogw);                                         // FTOI0.w
            Ps[role][0] = _mm_mul_ps(P[role][0], q[role]);                               // MULq.xyz (x, y, 1)
            Ps[role][1] = _mm_mul_ps(P[role][1], q[role]);
            Ps[role][2] = _mm_mul_ps(one, q[role]);
            stq[role][0] = _mm_mul_ps(uv[role][0], Ps[role][2]);                         // MULz.xyz (u, v, 1)
            stq[role][1] = _mm_mul_ps(uv[role][1], Ps[role][2]);
            stq[role][2] = _mm_mul_ps(one, Ps[role][2]);
            for (unsigned k = 0; k < 3u; ++k)
            {
                bad = _mm_or_si128(bad, hleDenormal(stq[role][k]));
                const __m128 s = _mm_add_ps(_mm_mul_ps(Ps[role][k], s30[k]), s29[k]);    // MUL vf30, ADD vf29
                xyz[role][k] = _mm_cvttps_epi32(_mm_mul_ps(s, sixteen));                // FTOI4.xyz
            }
            for (unsigned k = 0; k < 4u; ++k)
                rgba[role][k] = _mm_cvttps_epi32(_mm_mul_ps(col[role][k], s28[k]));     // MUL vf28, FTOI0
        }
        // Back-face test (C's ADC bit): e1 = B - A', e2 = C - A' (A' = A + 0), N = e2 (x) e1 - e1 (x) e2 via
        // OPMULA / OPMSUB, then (N * C).x + .z + .y; its sign is the MAC S flag FMAND reads.
        __m128 r27[3], e1[3], e2[3];
        for (unsigned k = 0; k < 3u; ++k)
        {
            r27[k] = _mm_add_ps(P[0][k], zero);
            e1[k] = _mm_sub_ps(P[1][k], r27[k]);
            e2[k] = _mm_sub_ps(P[2][k], r27[k]);
        }
        const __m128 ax = _mm_mul_ps(e2[1], e1[2]), ay = _mm_mul_ps(e2[2], e1[0]), az = _mm_mul_ps(e2[0], e1[1]);
        const __m128 nx = _mm_sub_ps(ax, _mm_mul_ps(e1[1], e2[2]));
        const __m128 ny = _mm_sub_ps(ay, _mm_mul_ps(e1[2], e2[0]));
        const __m128 nz = _mm_sub_ps(az, _mm_mul_ps(e1[0], e2[1]));
        const __m128 dx = _mm_mul_ps(nx, P[2][0]), dy = _mm_mul_ps(ny, P[2][1]), dz = _mm_mul_ps(nz, P[2][2]);
        const int backMask = _mm_movemask_ps(_mm_add_ps(_mm_add_ps(dx, dz), dy));
        bad = _mm_or_si128(bad, _mm_or_si128(hleDenormal(r27[0]), _mm_or_si128(hleDenormal(r27[1]), hleDenormal(r27[2]))));
        bad = _mm_or_si128(bad, _mm_or_si128(hleDenormal(e1[0]), _mm_or_si128(hleDenormal(e1[1]), hleDenormal(e1[2]))));
        bad = _mm_or_si128(bad, hleDenormal(fogin[1]));

        // Transpose the outputs back and do the table reads (data-dependent addresses, scalar).
        alignas(16) uint32_t lanes[3][14][4]; // per role: stq x y z, rgba x y z w, xyz x y z, fogi, unused...
        for (unsigned role = 0; role < 3u; ++role)
        {
            for (unsigned k = 0; k < 3u; ++k)
                _mm_store_ps(reinterpret_cast<float *>(lanes[role][k]), stq[role][k]);
            for (unsigned k = 0; k < 4u; ++k)
                _mm_store_si128(reinterpret_cast<__m128i *>(lanes[role][3 + k]), rgba[role][k]);
            for (unsigned k = 0; k < 3u; ++k)
                _mm_store_si128(reinterpret_cast<__m128i *>(lanes[role][7 + k]), xyz[role][k]);
            _mm_store_si128(reinterpret_cast<__m128i *>(lanes[role][10]), fogi[role]);
        }
        for (unsigned l = 0; l < 4u && g + l <= K; ++l)
        {
            const uint32_t t = g + l;
            uint32_t fw[3];
            for (unsigned role = 0; role < 3u; ++role)
            {
                // MTIR vi02, fog.w; IAND vi09, vi02, vi14; ILW.w vi09, 1021(vi09); IADD vi02, vi02, vi09;
                // then A, B: LQ.w vf.w, 1(vi02); C: ILW.w vi04, 1(vi02).
                const int32_t viF = static_cast<int16_t>(lanes[role][10][l] & 0xFFFFu);
                const uint32_t qa = static_cast<uint32_t>((viF & vi14) + 1021) & qm;
                uint32_t w;
                std::memcpy(&w, vuData + qa * 16u + 12u, 4);
                const int32_t vi02 = static_cast<int16_t>(viF + static_cast<int16_t>(w & 0xFFFFu));
                const uint32_t qb = static_cast<uint32_t>(vi02 + 1) & qm;
                std::memcpy(&fw[role], vuData + qb * 16u + 12u, 4);
                if (inOutput(qa) || inOutput(qb))
                    declined = true;
            }
            if (t == K)
                break; // C of triangle K is the generated code's
            Tri &o = out[t];
            for (unsigned role = 0; role < 3u; ++role)
            {
                uint32_t *const stqQ = o.q[3 * role], *const rgbaQ = o.q[3 * role + 1], *const xyzfQ = o.q[3 * role + 2];
                for (unsigned k = 0; k < 3u; ++k)
                    stqQ[k] = lanes[role][k][l];
                for (unsigned k = 0; k < 4u; ++k)
                    rgbaQ[k] = lanes[role][3 + k][l];
                for (unsigned k = 0; k < 3u; ++k)
                    xyzfQ[k] = lanes[role][7 + k][l];
                if (role < 2u)
                    xyzfQ[3] = fw[role];
                else
                {
                    // FMAND vi01 (128: the S flag of x); ISUB vi01, vi00, vi01; IAND vi01, vi01, vi08;
                    // IOR vi04, vi04, vi01; ISWR.w vi04: the low 16 bits, zero-extended.
                    const int32_t s = ((backMask >> l) & 1) ? 128 : 0;
                    const int32_t adc = static_cast<int16_t>(0 - s) & vi08;
                    const int32_t vi04 = static_cast<int16_t>(fw[2] & 0xFFFFu) | adc;
                    xyzfQ[3] = static_cast<uint32_t>(static_cast<uint16_t>(vi04 & 0xFFFF));
                }
            }
        }
        if (g + 3u >= K)
        {
            // Triangle K is in this group: keep A's and B's values for the loop head.
            const unsigned l = K - g;
            hoQ = hleBits(q[0], l);
            hoPA[0] = hleBits(P[0][0], l);
            hoPA[1] = hleBits(P[0][1], l);
            for (unsigned k = 0; k < 3u; ++k)
            {
                hoPB[k] = hleBits(P[1][k], l);
                hoR27[k] = hleBits(r27[k], l);
                hoE1[k] = hleBits(e1[k], l);
            }
            for (unsigned k = 0; k < 2u; ++k)
            {
                hoUvA[k] = hleBits(uv[0][k], l);
                hoUvB[k] = hleBits(uv[1][k], l);
            }
            hoFogiA = lanes[0][10][l];
            hoFoginB = hleBits(fogin[1], l);
            for (unsigned k = 0; k < 4u; ++k)
            {
                hoCA[k] = hleBits(col[0][k], l);
                hoCB[k] = hleBits(col[1][k], l);
            }
        }
    }
    const unsigned flags = _mm_getcsr() & 0x12u; // UE (underflow), DE (denormal operand)
    _mm_setcsr(csr);
    if (declined || flags != 0u || _mm_movemask_epi8(bad) != 0)
        return 0u;

    // Commit: the outputs in the loop's order of addresses (no read of this run was in them).
    for (uint32_t t = 0; t < K; ++t)
    {
        const Tri &o = out[t];
        for (unsigned j = 0; j < 9u; ++j)
        {
            uint8_t *const dst = vuData + ((out0 + 9u * t + j) & qm) * 16u;
            std::memcpy(dst, o.q[j], (j % 3u) == 0u ? 12u : 16u); // STQ is SQI.xyz
        }
    }
    // The loop head of triangle K.
    std::memcpy(&r.q, &hoQ, 4);
    hleSetLane(r, 8, 0, hoPA[0]);
    hleSetLane(r, 8, 1, hoPA[1]);
    hleSetLane(r, 8, 2, 0x3F800000u); // MR32.z from vf00.w
    for (unsigned k = 0; k < 3u; ++k)
    {
        hleSetLane(r, 9, k, hoPB[k]);
        hleSetLane(r, 27, k, hoR27[k]);
        hleSetLane(r, 6, k, hoE1[k]);
    }
    hleSetLane(r, 15, 0, hoUvA[0]);
    hleSetLane(r, 15, 1, hoUvA[1]);
    hleSetLane(r, 15, 2, 0x3F800000u);
    hleSetLane(r, 15, 3, hoFogiA);
    hleSetLane(r, 16, 0, hoUvB[0]);
    hleSetLane(r, 16, 1, hoUvB[1]);
    hleSetLane(r, 16, 2, hoFoginB);
    for (unsigned k = 0; k < 4u; ++k)
    {
        hleSetLane(r, 22, k, hoCA[k]);
        hleSetLane(r, 23, k, hoCB[k]);
    }
    r.vi[10] = static_cast<int16_t>(vi10 + 12 * static_cast<int32_t>(K));
    r.vi[11] = static_cast<int16_t>(vi11 + 9 * static_cast<int32_t>(K));
    r.branchTarget = headPc & 0x3FFFu; // the loop's IBNE was taken
    RRV_VU_HLE_NOTE(hleRan, 1u);
    RRV_VU_HLE_NOTE(hleIters, K);
    return K * kSlots;
#else
    (void)r;
    (void)vuData;
    (void)dm;
    (void)headPc;
    (void)budget;
    return 0u;
#endif
}
