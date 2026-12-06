// wav_file.h - test fixtures: write small PCM WAV files to a temp folder.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace testwav {

// A fresh, empty folder under %TEMP% for this test binary.
std::wstring temp_dir();

// Write a mono 16-bit PCM WAV. Returns its full path.
std::wstring write_pcm16(const std::wstring &name, uint32_t sample_rate,
                         const std::vector<int16_t> &samples);

// A ramp 0, 1, 2, ... (mod 2^15): every sample identifies its position.
std::vector<int16_t> ramp(uint32_t n);

// A sine at hz with amplitude amp (0..1).
std::vector<int16_t> sine(uint32_t n, uint32_t sample_rate, double hz, double amp);

} // namespace testwav
