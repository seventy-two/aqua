#pragma once
// Host-only count of the game's loading work: disc reads (sceCdRead, sceCdReadChain, file reads,
// sceSifLoadIopHeap) and the game's own load-time processing (src/product/patches.cpp,
// kLoadWork). The real-time pacer reads it to let a loading game run unthrottled
// (WETRIX_FAST_LOADS, gate3_temporal_runtime.inc). Counting changes no guest state.
#include <atomic>
#include <cstdint>

namespace rrv
{
    inline std::atomic<uint32_t> g_loadActivity{0};
    inline void noteLoadActivity() { g_loadActivity.fetch_add(1, std::memory_order_relaxed); }
    // Guest calls of the load-time work in progress: one such call can last a whole LOADING
    // screen (its guest thread is switched out each frame and resumes inside it).
    inline std::atomic<int> g_loadWorkActive{0};
}
