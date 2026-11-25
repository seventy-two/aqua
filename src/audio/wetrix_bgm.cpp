// Host stand-in for Aqua Aqua's BGM.IRX; see wetrix_bgm.h.
#include "wetrix_bgm.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace wetrix::bgm
{
namespace
{
enum Fno : uint32_t { kInit = 0, kQuit, kSetQuiet, kSetVolDirect, kSetMasterVol, kGetMode, kSdInit, kCmd, kGetCmd, kGetFilePos };
enum Req : uint32_t { kNone = 0, kPrep, kResume, kPause, kTerm };
enum Mode : uint32_t { kIdle = 0, kRunning = 1, kStopped = 2 };

constexpr uint32_t kBlock = 0x200;     // bytes of one channel's block
constexpr uint32_t kPair = 2 * kBlock; // a left block and a right block: 256 frames

struct Player
{
    std::mutex m;
    std::filesystem::path root;
    std::FILE* file = nullptr;
    uint32_t size = 0;  // bytes, rounded down to 1 KB
    uint32_t pos = 0;   // byte offset of the next frame's pair
    uint32_t frame = 0; // frame within the pair at pos (0..255)
    uint32_t mode = kIdle;
    bool repeat = false;
    int16_t vol = 0;      // BVOL as set by SETVOLDIRECT / PREP
    bool quiet = false;   // SETQUIET until the next volume change
    float master = 1.0f;  // MVOL
    std::vector<uint8_t> pair = std::vector<uint8_t>(kPair);
    bool pairValid = false;
    bool trace = [] { const char* v = std::getenv("WETRIX_BGM_TRACE"); return v && v[0] == '1'; }();

    void close()
    {
        if (file)
            std::fclose(file);
        file = nullptr;
        size = pos = frame = 0;
        pairValid = false;
    }

    void seek(uint32_t offset)
    {
        if (offset > size - std::min<uint32_t>(size, kPair))
            offset = 0;
        pos = offset & ~0x3FFu;
        frame = 0;
        pairValid = false;
    }

    // The pair at pos, or false when past the end of a song without repeat.
    bool loadPair()
    {
        if (pairValid)
            return true;
        if (!file || size < kPair)
            return false;
        if (pos + kPair > size)
        {
            if (!repeat)
                return false;
            pos = 0;
        }
        if (std::fseek(file, static_cast<long>(pos), SEEK_SET) != 0 || std::fread(pair.data(), 1, kPair, file) != kPair)
            return false;
        pairValid = true;
        return true;
    }
};

Player& player()
{
    static Player p;
    return p;
}

uint32_t word(const uint8_t* p, uint32_t size, uint32_t index)
{
    uint32_t v = 0;
    if (size >= (index + 1) * 4)
        std::memcpy(&v, p + index * 4, 4);
    return v;
}

// MVOL in fixed mode: a 15-bit signed value, doubled (PCSX2 V_VolumeSlide).
float fixedVolume(uint32_t v)
{
    if (v & 0x8000u)
        return 1.0f; // sweep mode: not used by this game
    return static_cast<float>(static_cast<int16_t>(static_cast<uint16_t>(v << 1))) / 32768.0f;
}
} // namespace

std::filesystem::path hostPath(const std::filesystem::path& root, const char* guestPath)
{
    std::string p = guestPath ? guestPath : "";
    if (const size_t colon = p.find(':'); colon != std::string::npos)
        p = p.substr(colon + 1);
    if (const size_t semi = p.find(';'); semi != std::string::npos)
        p = p.substr(0, semi);
    std::replace(p.begin(), p.end(), '\\', '/');
    while (!p.empty() && p.front() == '/')
        p.erase(p.begin());
    return root / p;
}

void setDiscRoot(const std::filesystem::path& root)
{
    std::lock_guard<std::mutex> lock(player().m);
    player().root = root;
}

void rpc(uint32_t fno, const uint8_t* send, uint32_t sendSize, uint8_t* reply, uint32_t replySize)
{
    auto& p = player();
    std::lock_guard<std::mutex> lock(p.m);
    uint32_t ret = 0;
    const uint32_t a0 = word(send, sendSize, 0);
    switch (fno)
    {
    case kInit:
    case kSdInit:
        break;
    case kQuit:
        p.close();
        p.mode = kIdle;
        break;
    case kSetQuiet:
        p.quiet = true;
        break;
    case kSetVolDirect:
        p.vol = static_cast<int16_t>(a0);
        p.quiet = false;
        break;
    case kSetMasterVol:
        p.master = fixedVolume(a0 & 0xFFFFu);
        break;
    case kGetMode:
        ret = p.mode;
        break;
    case kGetCmd: // commands finish at once
    case kGetFilePos:
        ret = fno == kGetFilePos ? p.pos : 0;
        break;
    case kCmd:
        switch (a0)
        {
        case kPrep:
        {
            // BgmDataPrep after the command word: seek, vol, repeat, bPlay, path[32].
            const uint32_t seek = word(send, sendSize, 1), vol = word(send, sendSize, 2);
            const uint32_t repeat = word(send, sendSize, 3), play = word(send, sendSize, 4);
            char path[33] = {};
            if (sendSize > 20)
                std::memcpy(path, send + 20, std::min<uint32_t>(32, sendSize - 20));
            p.close();
            const std::filesystem::path host = hostPath(p.root, path);
            p.file = std::fopen(host.string().c_str(), "rb");
            if (p.file)
            {
                std::fseek(p.file, 0, SEEK_END);
                p.size = static_cast<uint32_t>(std::ftell(p.file)) & ~0x3FFu;
                p.seek(seek);
            }
            else
                std::fprintf(stderr, "[wetrix-bgm] cannot open %s\n", host.string().c_str());
            p.vol = static_cast<int16_t>(vol);
            p.quiet = false;
            p.repeat = repeat != 0;
            p.mode = (p.file && play) ? kRunning : kStopped;
            if (p.trace)
                std::fprintf(stderr, "[wetrix-bgm] prep %s seek=%x vol=%x repeat=%u play=%u size=%u\n", path, seek, vol,
                             repeat, play, p.size);
            break;
        }
        case kResume:
            if (p.mode == kStopped && p.file)
                p.mode = kRunning;
            break;
        case kPause:
            if (p.mode == kRunning)
                p.mode = kStopped;
            break;
        case kTerm:
            p.close();
            p.mode = kIdle;
            break;
        default:
            break;
        }
        if (p.trace && a0 != kPrep)
            std::fprintf(stderr, "[wetrix-bgm] cmd %u -> mode %u\n", a0, p.mode);
        break;
    default:
        std::fprintf(stderr, "[wetrix-bgm] unknown function %u\n", fno);
        break;
    }
    if (reply && replySize)
    {
        std::memset(reply, 0, replySize);
        std::memcpy(reply, &ret, std::min<uint32_t>(4, replySize));
    }
}

void mix(float* stereo, size_t frames)
{
    // WETRIX_BGM_OFF=1: leave the music out (to hear or measure the sound effects alone).
    static const bool off = [] { const char* v = std::getenv("WETRIX_BGM_OFF"); return v && v[0] == '1'; }();
    auto& p = player();
    std::lock_guard<std::mutex> lock(p.m);
    if (off || p.mode != kRunning || !p.file)
        return;
    const float gain = p.quiet ? 0.0f : (static_cast<float>(p.vol) / 32768.0f) * p.master / 32768.0f;
    for (size_t i = 0; i < frames; ++i)
    {
        if (!p.loadPair())
            return; // past the end without repeat: silence
        int16_t l, r;
        std::memcpy(&l, p.pair.data() + p.frame * 2, 2);
        std::memcpy(&r, p.pair.data() + kBlock + p.frame * 2, 2);
        stereo[i * 2] += l * gain;
        stereo[i * 2 + 1] += r * gain;
        if (++p.frame == kBlock / 2)
        {
            p.frame = 0;
            p.pos += kPair;
            p.pairValid = false;
        }
    }
}
} // namespace wetrix::bgm
