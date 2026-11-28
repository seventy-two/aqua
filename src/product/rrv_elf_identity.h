// Runtime identity of the game ELF the recompiled game code belongs to.
//
// generated/rr5/output is the C++ extraction of exactly one executable (SLUS_201.62, Aqua Aqua, USA).
// Running it against any other ELF is undefined behaviour at best, so the product refuses to start: it
// hashes the ELF it was asked to load and compares it with the SHA-256 recorded in
// generated/rr5/source-manifest.json (game_input.sha256), embedded at configure time as
// RRV_GAME_ELF_SHA256.
//
// The game also reads the other files on its disc by name and offset, so the folder the ELF sits in must
// hold every file of the unmodified disc: verifyWetrixDisc checks names, sizes and SHA-256 against
// wetrix_disc_manifest.inc (from config/aquaaqua-disc.json; hashes only). Hashing ~570 MB takes a second
// or two, so a passing result is remembered in <disc>/.verified (each file's size and modification time)
// and later launches only re-check sizes and times. wetrix-scripts/verify_disc.py does the same check
// from Python and unpacks a disc image.
#pragma once

#include "disc_extract.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace rrv::product
{
// Returns true when the file's SHA-256 equals expectedSha256 (lowercase hex). Otherwise writes a clear
// message to `log` and returns false.
inline bool verifyGameElfIdentity(const std::filesystem::path &elf, std::string_view expectedSha256,
                                  std::ostream &log)
{
    std::ifstream in(elf, std::ios::binary);
    if (!in)
    {
        log << "[rrv-product] cannot open the game ELF: " << elf.string() << '\n';
        return false;
    }
    fukami::disc::detail::Sha256 hash;
    char buffer[1 << 16];
    while (in)
    {
        in.read(buffer, sizeof buffer);
        if (in.gcount() > 0)
            hash.update(buffer, static_cast<size_t>(in.gcount()));
    }
    if (in.bad())
    {
        log << "[rrv-product] error while reading the game ELF: " << elf.string() << '\n';
        return false;
    }
    const std::string actual = hash.finishHex();
    if (actual != expectedSha256)
    {
        log << "[rrv-product] this is not the game ELF this build was made from.\n"
            << "  file:     " << elf.string() << "\n"
            << "  SHA-256:  " << actual << "\n"
            << "  expected: " << expectedSha256 << "  (SLUS_201.62, Aqua Aqua, USA, SLUS-20162)\n"
            << "The recompiled game code only works with an unmodified SLUS_201.62 from your own copy of that disc.\n";
        return false;
    }
    log << "[rrv-product] game ELF verified sha256=" << actual << '\n';
    return true;
}

struct WetrixDiscFile
{
    std::string_view path;  // relative to the disc folder, '/'-separated, as on the disc
    uint64_t size;
    std::string_view sha256;  // lowercase hex
};

inline constexpr WetrixDiscFile kWetrixDisc[] = {
#include "wetrix_disc_manifest.inc"
};

namespace detail
{
inline std::string fileSha256(const std::filesystem::path &path, bool &ok)
{
    std::ifstream in(path, std::ios::binary);
    ok = static_cast<bool>(in);
    fukami::disc::detail::Sha256 hash;
    std::vector<char> buffer(1 << 20);
    while (ok && in)
    {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        if (in.gcount() > 0)
            hash.update(buffer.data(), static_cast<size_t>(in.gcount()));
    }
    ok = ok && !in.bad();
    return hash.finishHex();
}
} // namespace detail

// Returns true when `disc` holds every file of the Aqua Aqua (USA) disc unmodified. Otherwise writes the
// details to `log`, puts a short explanation for the player in `problem`, and returns false.
inline bool verifyWetrixDisc(const std::filesystem::path &disc, std::ostream &log, std::string &problem)
{
    namespace fs = std::filesystem;
    std::string stamp;  // "<path> <size> <mtime>\n" per file: what .verified records
    for (const WetrixDiscFile &f : kWetrixDisc)
    {
        const fs::path path = disc / fs::path(std::string(f.path));
        std::error_code ec;
        const auto size = fs::file_size(path, ec);
        if (ec)
        {
            problem = "A file of the disc is missing: " + std::string(f.path);
            log << "[rrv-product] disc check: missing " << path.string() << '\n';
            return false;
        }
        if (size != f.size)
        {
            problem = "A file of the disc has the wrong size: " + std::string(f.path);
            log << "[rrv-product] disc check: " << path.string() << " is " << size << " bytes, expected " << f.size << '\n';
            return false;
        }
        const auto time = fs::last_write_time(path, ec).time_since_epoch().count();
        stamp += std::string(f.path) + ' ' + std::to_string(size) + ' ' + std::to_string(static_cast<long long>(time)) + '\n';
    }
    const fs::path remembered = disc / ".verified";
    {
        std::ifstream in(remembered, std::ios::binary);
        const std::string previous((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (in.good() || in.eof())
            if (previous == stamp)
            {
                log << "[rrv-product] disc verified earlier (" << std::size(kWetrixDisc) << " files, sizes and times unchanged)\n";
                return true;
            }
    }
    for (const WetrixDiscFile &f : kWetrixDisc)
    {
        bool ok = false;
        const std::string actual = detail::fileSha256(disc / fs::path(std::string(f.path)), ok);
        if (!ok || actual != f.sha256)
        {
            problem = "A file of the disc is not the original: " + std::string(f.path);
            log << "[rrv-product] disc check: " << f.path << " SHA-256 " << (ok ? actual : "unreadable") << ", expected " << f.sha256 << '\n';
            return false;
        }
    }
    std::ofstream out(remembered, std::ios::binary | std::ios::trunc);
    if (out)
        out << stamp;  // best effort: a read-only disc folder only means hashing again next time
    log << "[rrv-product] disc verified: all " << std::size(kWetrixDisc) << " files of Aqua Aqua (USA, SLUS-20162) match\n";
    return true;
}
} // namespace rrv::product
