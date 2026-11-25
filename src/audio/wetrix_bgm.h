// Host stand-in for Aqua Aqua's IOP music driver, BGM.IRX ("Aquaqua BGM driver version 1.65a",
// SIF RPC server 0x12345). The real module streams a .INT file from the disc into the SPU2's
// AutoDMA input: raw 16-bit PCM at 48 kHz, in 0x200-byte blocks alternating left and right.
// This one reads the same file and mixes it into the host output, frame for frame with the
// sound driver's output, so the music follows guest time.
//
// Protocol (from the module's own debug info and code):
//   fno 0 INIT, 1 QUIT, 2 SETQUIET, 3 SETVOLDIRECT(vol), 4 SETMASTERVOL(vol), 5 GETMODE,
//   6 SDINIT, 7 CMD(BgmCmd), 8 GETCMD, 9 GETFILEPOS. The reply's first word is the result.
//   BgmCmd: command (1 PREP_SONG, 2 RESUME, 3 PAUSE, 4 TERM), then for PREP a BgmDataPrep:
//   seek, vol, repeat, bPlay, path[32].
//   Mode: 0 idle (no file), 1 running, 2 stopped (prepared or paused). A PREP opens the file,
//   seeks (rounded down to 1 KB), stores vol and repeat, and starts playing if bPlay, else stops.
//   RESUME needs mode 2; PAUSE needs mode 1; TERM closes the file. A song without repeat plays
//   silence past its end (mode stays 1) until the game pauses or ends it; with repeat it wraps.
//   The real driver finishes a command on its worker thread and GETCMD shows it pending until
//   then; here commands finish at once.
//   Volume: vol goes to core 0's input volume (BVOL, a plain signed 16-bit value); the master
//   volume (MVOL, fixed mode) scales it too.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>

namespace wetrix::bgm
{
constexpr uint32_t kSid = 0x00012345u;

// The folder holding the disc's files (cdrom0:\ maps to it).
void setDiscRoot(const std::filesystem::path& root);

// A blocking RPC from the guest thread; fills `reply` (zeroed past the result word).
void rpc(uint32_t fno, const uint8_t* send, uint32_t sendSize, uint8_t* reply, uint32_t replySize);

// Adds `frames` 48 kHz stereo frames of music to `stereo` (float, interleaved). Any thread.
void mix(float* stereo, size_t frames);

// Host path for a guest path such as "cdrom0:\AUDIO\TITLE.INT;1" (exposed for tests).
std::filesystem::path hostPath(const std::filesystem::path& root, const char* guestPath);
} // namespace wetrix::bgm
