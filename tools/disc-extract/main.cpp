// disc-extract: CLI around aqua::disc, for testing the first-launch extraction path.
//   disc-extract probe <disc image>
//   disc-extract extract <disc image> <destDir>
// Exit code is the aqua::disc::Status value (0 = ok).
#include "disc_extract.h"

#include <chrono>
#include <cstdio>
#include <cstring>

namespace {
const char* statusName(aqua::disc::Status s)
{
    using S = aqua::disc::Status;
    switch (s) {
    case S::ok: return "ok";
    case S::cannotOpen: return "cannotOpen";
    case S::notChd: return "notChd";
    case S::notIso9660: return "notIso9660";
    case S::wrongDisc: return "wrongDisc";
    case S::damaged: return "damaged";
    case S::noSpace: return "noSpace";
    case S::writeFailed: return "writeFailed";
    case S::cancelled: return "cancelled";
    }
    return "?";
}

int report(const aqua::disc::Result& r)
{
    std::printf("%s: %s\n", statusName(r.status), r.message.c_str());
    return int(r.status);
}
}  // namespace

int main(int argc, char** argv)
{
    if (argc == 3 && !std::strcmp(argv[1], "probe"))
        return report(aqua::disc::probeAquaUsa(argv[2]));
    if (argc == 4 && !std::strcmp(argv[1], "extract")) {
        const auto t0 = std::chrono::steady_clock::now();
        std::string last;
        const auto r = aqua::disc::extractAquaUsa(argv[2], argv[3], [&](const aqua::disc::Progress& p) {
            if (p.currentFile != last) {
                last = p.currentFile;
                std::printf("\n%s ", last.c_str());
            }
            std::printf("\r%-14s %5.1f%%", last.c_str(), 100.0 * double(p.bytesDone) / double(p.bytesTotal));
            std::fflush(stdout);
            return true;
        });
        std::printf("\nrequired %llu bytes, took %.1f s\n", (unsigned long long)aqua::disc::requiredBytes(),
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        return report(r);
    }
    std::fprintf(stderr, "usage: disc-extract probe <disc image> | extract <disc image> <destDir>\n");
    return 64;
}
