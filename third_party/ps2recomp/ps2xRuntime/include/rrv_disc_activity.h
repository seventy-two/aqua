#pragma once
// Host-only count of the game's disc reads (sceCdRead, sceCdReadChain, file reads, sceSifLoadIopHeap).
// The real-time pacer reads it to let a loading game run unthrottled (WETRIX_FAST_LOADS,
// gate3_temporal_runtime.inc). Counting changes no guest state.
#include <atomic>
#include <cstdint>

namespace rrv
{
    inline std::atomic<uint32_t> g_discReads{0};
    inline void noteDiscRead() { g_discReads.fetch_add(1, std::memory_order_relaxed); }
}
