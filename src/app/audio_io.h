// audio_io.h - audio sources: a file streamed in real time, or a microphone.
//
// The miniaudio device callback is the real-time clock. Every sample is
// converted to the INMP441 format (24-bit, left-aligned q31) and pushed into
// the SPSC ring, as the I2S DMA would on hardware. In file mode the same
// samples can also be played on the speakers ("monitor").
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "miniaudio.h"
#include "spsc_ring.h"

class AudioEngine {
public:
    enum class Source { File, Mic };

    explicit AudioEngine(SpscRing &ring) : ring_(ring) {}
    ~AudioEngine();

    bool init(std::string &err);
    void shutdown();

    // File source. The decoder outputs mono s32 at the selected sample rate.
    bool open_file(const std::wstring &path, uint32_t sample_rate, std::string &err);
    void close_file();
    bool has_file() const { return dec_ok_; }
    const std::wstring &file_path() const { return path_; }

    // Mic source.
    std::vector<std::string> capture_devices();

    // Start or stop streaming. mic_index < 0 selects the default device.
    bool start(Source src, uint32_t sample_rate, int mic_index, std::string &err);
    void stop();
    bool running() const { return dev_ok_; }
    Source source() const { return src_; }

    // Change the sample rate. A running stream is restarted; a file keeps its
    // position.
    bool set_sample_rate(uint32_t sample_rate, int mic_index, std::string &err);

    // Jump to a position in the file. Safe while playing: the audio callback
    // applies it at the start of its next period.
    void seek(double seconds);
    void rewind() { seek(0.0); }
    double position_s() const;
    double length_s() const;

    // Speaker output only; the DSP always gets the full-level signal, as the
    // strip's microphone does not depend on the PC volume.
    std::atomic<bool> monitor{true};     // false = muted
    std::atomic<float> volume{0.8f};     // 0..1, linear gain
    std::atomic<bool> loop{true};
    std::atomic<bool> at_end{false};

private:
    friend struct AudioEngineAccess;   // white-box unit tests (tests/support/access.h)

    static void data_cb(ma_device *dev, void *out, const void *in, ma_uint32 frames);
    void on_playback(int32_t *out, uint32_t frames);
    void on_capture(const int32_t *in, uint32_t frames);
    void push_quantised(const int32_t *src, uint32_t n);

    SpscRing &ring_;
    ma_context ctx_{};
    bool ctx_ok_ = false;
    ma_device dev_{};
    bool dev_ok_ = false;
    ma_decoder dec_{};
    bool dec_ok_ = false;
    std::wstring path_;
    uint32_t fs_ = 16000;
    Source src_ = Source::File;
    std::atomic<uint64_t> cursor_{0};
    std::atomic<int64_t> seek_req_{-1};   // pending seek (PCM frame), -1 none
    uint64_t length_ = 0;
    std::vector<ma_device_id> capture_ids_;
};
