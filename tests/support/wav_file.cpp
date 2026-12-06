// wav_file.cpp - see wav_file.h.
#include "wav_file.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

#include <windows.h>

namespace testwav {

namespace fs = std::filesystem;

std::wstring temp_dir()
{
    // One folder per process: deleting and re-creating a shared folder can
    // fail while Windows still holds the last run's files (a virus scanner
    // reading them, say), and then every fixture write would fail. Earlier
    // runs' folders are removed when nothing holds them any more.
    static const fs::path dir = [] {
        const fs::path base = fs::temp_directory_path() / L"ledsimtool_unit_app";
        std::error_code ec;
        for (const auto &old : fs::directory_iterator(base, ec)) fs::remove_all(old.path(), ec);
        fs::path d = base / std::to_wstring(GetCurrentProcessId());
        fs::create_directories(d, ec);
        return d;
    }();
    return dir.wstring();
}

static void put_u32(std::FILE *f, uint32_t v)
{
    const unsigned char b[4] = { (unsigned char)v, (unsigned char)(v >> 8),
                                 (unsigned char)(v >> 16), (unsigned char)(v >> 24) };
    std::fwrite(b, 1, 4, f);
}

static void put_u16(std::FILE *f, uint16_t v)
{
    const unsigned char b[2] = { (unsigned char)v, (unsigned char)(v >> 8) };
    std::fwrite(b, 1, 2, f);
}

std::wstring write_pcm16(const std::wstring &name, uint32_t sample_rate,
                         const std::vector<int16_t> &samples)
{
    const fs::path path = fs::path(temp_dir()) / name;
    std::FILE *f = _wfopen(path.c_str(), L"wb");
    if (!f) return L"";
    const uint32_t data_bytes = (uint32_t)(samples.size() * 2u);
    std::fwrite("RIFF", 1, 4, f);
    put_u32(f, 36u + data_bytes);
    std::fwrite("WAVEfmt ", 1, 8, f);
    put_u32(f, 16);               // fmt chunk size
    put_u16(f, 1);                // PCM
    put_u16(f, 1);                // mono
    put_u32(f, sample_rate);
    put_u32(f, sample_rate * 2u); // byte rate
    put_u16(f, 2);                // block align
    put_u16(f, 16);               // bits per sample
    std::fwrite("data", 1, 4, f);
    put_u32(f, data_bytes);
    for (int16_t s : samples) put_u16(f, (uint16_t)s);
    std::fclose(f);
    return path.wstring();
}

std::vector<int16_t> ramp(uint32_t n)
{
    std::vector<int16_t> v(n);
    for (uint32_t i = 0; i < n; i++) v[i] = (int16_t)(i & 0x7FFFu);
    return v;
}

std::vector<int16_t> sine(uint32_t n, uint32_t sample_rate, double hz, double amp)
{
    std::vector<int16_t> v(n);
    for (uint32_t i = 0; i < n; i++)
        v[i] = (int16_t)std::lround(amp * 32767.0 *
                                    std::sin(2.0 * 3.14159265358979323846 * hz * i / sample_rate));
    return v;
}

} // namespace testwav
