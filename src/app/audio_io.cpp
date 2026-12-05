// audio_io.cpp - miniaudio file streaming and microphone capture.
#include "audio_io.h"

#include <cstring>

#include "pipeline.h"

AudioEngine::~AudioEngine() { shutdown(); }

bool AudioEngine::init(std::string &err)
{
    if (ctx_ok_) return true;
    ma_result r = ma_context_init(nullptr, 0, nullptr, &ctx_);
    if (r != MA_SUCCESS) {
        err = std::string("audio context: ") + ma_result_description(r);
        return false;
    }
    ctx_ok_ = true;
    return true;
}

void AudioEngine::shutdown()
{
    stop();
    close_file();
    if (ctx_ok_) {
        ma_context_uninit(&ctx_);
        ctx_ok_ = false;
    }
}

bool AudioEngine::open_file(const std::wstring &path, uint32_t sample_rate, std::string &err)
{
    if (src_ == Source::File) stop();
    close_file();

    ma_decoder_config cfg = ma_decoder_config_init(ma_format_s32, 1, sample_rate);
    ma_result r = ma_decoder_init_file_w(path.c_str(), &cfg, &dec_);
    if (r != MA_SUCCESS) {
        err = std::string("cannot open file: ") + ma_result_description(r);
        return false;
    }
    dec_ok_ = true;
    path_ = path;
    fs_ = sample_rate;
    seek_req_ = -1;
    cursor_ = 0;
    at_end = false;
    ma_uint64 len = 0;
    length_ = (ma_decoder_get_length_in_pcm_frames(&dec_, &len) == MA_SUCCESS) ? len : 0;
    return true;
}

void AudioEngine::close_file()
{
    if (dec_ok_) {
        ma_decoder_uninit(&dec_);
        dec_ok_ = false;
    }
    length_ = 0;
    cursor_ = 0;
}

std::vector<std::string> AudioEngine::capture_devices()
{
    std::vector<std::string> names;
    capture_ids_.clear();
    if (!ctx_ok_) return names;
    ma_device_info *play = nullptr, *cap = nullptr;
    ma_uint32 n_play = 0, n_cap = 0;
    if (ma_context_get_devices(&ctx_, &play, &n_play, &cap, &n_cap) != MA_SUCCESS) return names;
    for (ma_uint32 i = 0; i < n_cap; i++) {
        names.emplace_back(cap[i].name);
        capture_ids_.push_back(cap[i].id);
    }
    return names;
}

bool AudioEngine::start(Source src, uint32_t sample_rate, int mic_index, std::string &err)
{
    stop();
    if (!ctx_ok_) {
        err = "audio context not initialised";
        return false;
    }
    if (src == Source::File && !dec_ok_) {
        err = "no file loaded";
        return false;
    }
    if (src == Source::File && fs_ != sample_rate) {
        std::wstring p = path_;
        uint64_t pos = cursor_.load();
        uint32_t old_fs = fs_;
        if (!open_file(p, sample_rate, err)) return false;
        uint64_t new_pos = pos * sample_rate / (old_fs ? old_fs : 1);
        ma_decoder_seek_to_pcm_frame(&dec_, new_pos);
        cursor_ = new_pos;
    }

    ma_device_config cfg;
    if (src == Source::File) {
        cfg = ma_device_config_init(ma_device_type_playback);
        cfg.playback.format = ma_format_s32;
        cfg.playback.channels = 1;
    } else {
        cfg = ma_device_config_init(ma_device_type_capture);
        cfg.capture.format = ma_format_s32;
        cfg.capture.channels = 1;
        if (mic_index >= 0 && (size_t)mic_index < capture_ids_.size())
            cfg.capture.pDeviceID = &capture_ids_[(size_t)mic_index];
    }
    cfg.sampleRate = sample_rate;
    cfg.periodSizeInMilliseconds = 10;
    cfg.dataCallback = &AudioEngine::data_cb;
    cfg.pUserData = this;

    ma_result r = ma_device_init(&ctx_, &cfg, &dev_);
    if (r != MA_SUCCESS) {
        err = std::string("audio device: ") + ma_result_description(r);
        return false;
    }
    src_ = src;
    fs_ = sample_rate;
    at_end = false;
    r = ma_device_start(&dev_);
    if (r != MA_SUCCESS) {
        ma_device_uninit(&dev_);
        err = std::string("audio start: ") + ma_result_description(r);
        return false;
    }
    dev_ok_ = true;
    return true;
}

void AudioEngine::stop()
{
    if (dev_ok_) {
        ma_device_uninit(&dev_);    // stops and waits for the callback to finish
        dev_ok_ = false;
    }
}

bool AudioEngine::set_sample_rate(uint32_t sample_rate, int mic_index, std::string &err)
{
    bool was_running = dev_ok_;
    Source s = src_;
    stop();
    if (dec_ok_ && fs_ != sample_rate) {
        std::wstring p = path_;
        uint64_t pos = cursor_.load();
        uint32_t old_fs = fs_;
        if (!open_file(p, sample_rate, err)) return false;
        uint64_t new_pos = pos * sample_rate / (old_fs ? old_fs : 1);
        ma_decoder_seek_to_pcm_frame(&dec_, new_pos);
        cursor_ = new_pos;
    }
    fs_ = sample_rate;
    if (was_running) return start(s, sample_rate, mic_index, err);
    return true;
}

void AudioEngine::seek(double seconds)
{
    if (!dec_ok_) return;
    double f = seconds * (double)fs_;
    if (f < 0.0) f = 0.0;
    uint64_t frame = (uint64_t)f;
    if (length_ > 0 && frame >= length_) frame = length_ - 1;

    if (dev_ok_ && src_ == Source::File) {
        // The callback owns the decoder while playing.
        seek_req_ = (int64_t)frame;
    } else {
        ma_decoder_seek_to_pcm_frame(&dec_, frame);
        at_end = false;
    }
    cursor_ = frame;   // show the new position immediately
}

double AudioEngine::position_s() const
{
    return fs_ ? (double)cursor_.load() / fs_ : 0.0;
}

double AudioEngine::length_s() const
{
    return fs_ ? (double)length_ / fs_ : 0.0;
}

void AudioEngine::data_cb(ma_device *dev, void *out, const void *in, ma_uint32 frames)
{
    auto *self = static_cast<AudioEngine *>(dev->pUserData);
    if (self->src_ == Source::File) self->on_playback(static_cast<int32_t *>(out), frames);
    else                            self->on_capture(static_cast<const int32_t *>(in), frames);
}

void AudioEngine::push_quantised(const int32_t *src, uint32_t n)
{
    int32_t tmp[512];
    while (n > 0) {
        uint32_t chunk = n < 512u ? n : 512u;
        for (uint32_t i = 0; i < chunk; i++) tmp[i] = pipeline_mic_quantise(src[i]);
        ring_.push(tmp, chunk);
        src += chunk;
        n -= chunk;
    }
}

void AudioEngine::on_playback(int32_t *out, uint32_t frames)
{
    int64_t req = seek_req_.exchange(-1);
    if (req >= 0 && dec_ok_) {
        ma_decoder_seek_to_pcm_frame(&dec_, (ma_uint64)req);
        cursor_ = (uint64_t)req;
        at_end = false;
    }

    uint32_t done = 0;
    while (done < frames && dec_ok_) {
        ma_uint64 got = 0;
        ma_decoder_read_pcm_frames(&dec_, out + done, frames - done, &got);
        done += (uint32_t)got;
        cursor_ += got;
        if (done < frames) {
            if (loop) {
                ma_decoder_seek_to_pcm_frame(&dec_, 0);
                cursor_ = 0;
                if (got == 0 && length_ == 0) break;    // empty file
            } else {
                at_end = true;
                break;
            }
        }
    }
    // After the end of a file the "mic" hears silence, as on hardware.
    if (done < frames) std::memset(out + done, 0, (frames - done) * sizeof(int32_t));
    push_quantised(out, frames);

    // Speaker output: mute / volume (after the DSP copy was taken).
    const float gain = monitor ? volume.load() : 0.0f;
    if (gain <= 0.0f) {
        std::memset(out, 0, frames * sizeof(int32_t));
    } else if (gain < 0.999f) {
        for (uint32_t i = 0; i < frames; i++) out[i] = (int32_t)((double)out[i] * gain);
    }
}

void AudioEngine::on_capture(const int32_t *in, uint32_t frames)
{
    if (in) push_quantised(in, frames);
}
