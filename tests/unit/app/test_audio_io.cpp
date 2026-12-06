// test_audio_io.cpp - src/app/audio_io.cpp: file streaming and capture.
//
// Devices use miniaudio's null backend (AudioEngineAccess::use_null_backend),
// so start() works without hardware and nothing is played. The private
// callbacks are also called directly, which makes them deterministic.
#include <chrono>
#include <cstring>
#include <thread>

#include "access.h"
#include "test_util.h"
#include "wav_file.h"

using A = AudioEngineAccess;

namespace {

template <class Pred>
bool wait_until(Pred p, int ms = 5000)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        if (p()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return p();
}

std::vector<int32_t> drain(SpscRing &r)
{
    std::vector<int32_t> out(r.fill());
    out.resize(r.pop(out.data(), (uint32_t)out.size()));
    return out;
}

// A fresh engine with the null backend and, optionally, a ramp file loaded.
struct Fixture {
    SpscRing ring{ 1u << 16 };
    AudioEngine eng{ ring };
    std::wstring path;

    explicit Fixture(uint32_t frames = 0, uint32_t fs = 16000, const wchar_t *name = L"ramp.wav")
    {
        EXPECT_TRUE(A::use_null_backend(eng));
        eng.volume = 1.0f;   // speaker output equals the file unless a test changes it
        if (frames) {
            path = testwav::write_pcm16(name, fs, testwav::ramp(frames));
            std::string err;
            EXPECT_TRUE(eng.open_file(path, fs, err)) << err;
        }
    }
};

} // namespace

// ================================================================ init / shutdown

TEST(AudioEngineInit, RealContextOnceThenNoOp)
{
    SpscRing ring(64);
    AudioEngine eng(ring);
    std::string err;
    ASSERT_TRUE(eng.init(err)) << err;
    EXPECT_TRUE(A::ctx_ok(eng));
    EXPECT_TRUE(eng.init(err));             // already initialised: early return
    eng.shutdown();
    EXPECT_FALSE(A::ctx_ok(eng));
    eng.shutdown();                         // idempotent
}

TEST(AudioEngineShutdown, StopsAndClosesEverything)
{
    Fixture f(1600);
    std::string err;
    ASSERT_TRUE(f.eng.start(AudioEngine::Source::File, 16000, -1, err)) << err;
    f.eng.shutdown();
    EXPECT_FALSE(f.eng.running());
    EXPECT_FALSE(f.eng.has_file());
    EXPECT_FALSE(A::ctx_ok(f.eng));
}

TEST(AudioEngineShutdown, DestructorShutsDown)
{
    SpscRing ring(1u << 16);
    {
        AudioEngine eng(ring);
        ASSERT_TRUE(A::use_null_backend(eng));
        std::string err;
        ASSERT_TRUE(eng.start(AudioEngine::Source::Mic, 16000, -1, err)) << err;
    }   // ~AudioEngine must stop the device before the ring goes away
    SUCCEED();
}

// ================================================================ open_file / close_file

TEST(AudioEngineOpenFile, MissingFileFails)
{
    Fixture f;
    std::string err;
    EXPECT_FALSE(f.eng.open_file(testwav::temp_dir() + L"\\does_not_exist.wav", 16000, err));
    EXPECT_NE(err.find("cannot open file"), std::string::npos) << err;
    EXPECT_FALSE(f.eng.has_file());
}

TEST(AudioEngineOpenFile, LoadsAndResetsPosition)
{
    Fixture f(8000);
    EXPECT_TRUE(f.eng.has_file());
    EXPECT_EQ(f.eng.file_path(), f.path);
    EXPECT_DOUBLE_EQ(f.eng.length_s(), 0.5);
    EXPECT_DOUBLE_EQ(f.eng.position_s(), 0.0);
    EXPECT_FALSE(f.eng.at_end);
    EXPECT_EQ(A::length(f.eng), 8000u);
}

TEST(AudioEngineOpenFile, ResamplesToTheRequestedRate)
{
    Fixture f;
    const auto p = testwav::write_pcm16(L"rate8k.wav", 8000, testwav::ramp(8000));
    std::string err;
    ASSERT_TRUE(f.eng.open_file(p, 16000, err)) << err;
    EXPECT_NEAR(f.eng.length_s(), 1.0, 0.01);          // 1 s at either rate
    EXPECT_NEAR((double)A::length(f.eng), 16000.0, 160.0);
}

TEST(AudioEngineOpenFile, StopsARunningFileStreamFirst)
{
    Fixture f(1600);
    std::string err;
    ASSERT_TRUE(f.eng.start(AudioEngine::Source::File, 16000, -1, err)) << err;
    ASSERT_TRUE(f.eng.running());
    ASSERT_TRUE(f.eng.open_file(f.path, 16000, err)) << err;
    EXPECT_FALSE(f.eng.running());
}

TEST(AudioEngineOpenFile, KeepsAMicStreamRunning)
{
    Fixture f;
    std::string err;
    ASSERT_TRUE(f.eng.start(AudioEngine::Source::Mic, 16000, -1, err)) << err;
    const auto p = testwav::write_pcm16(L"mic_keep.wav", 16000, testwav::ramp(100));
    ASSERT_TRUE(f.eng.open_file(p, 16000, err)) << err;
    EXPECT_TRUE(f.eng.running());
    f.eng.stop();
}

TEST(AudioEngineCloseFile, ClearsState)
{
    Fixture f(1600);
    f.eng.seek(0.05);
    f.eng.close_file();
    EXPECT_FALSE(f.eng.has_file());
    EXPECT_EQ(A::length(f.eng), 0u);
    EXPECT_EQ(A::cursor(f.eng).load(), 0u);
    f.eng.close_file();                     // nothing open: no-op
    EXPECT_FALSE(f.eng.has_file());
}

// ================================================================ capture_devices

TEST(AudioEngineCaptureDevices, EmptyWithoutContext)
{
    SpscRing ring(64);
    AudioEngine eng(ring);
    EXPECT_TRUE(eng.capture_devices().empty());
    EXPECT_EQ(A::capture_id_count(eng), 0u);
}

TEST(AudioEngineCaptureDevices, ListsNamesAndIds)
{
    Fixture f;
    const auto names = f.eng.capture_devices();
    ASSERT_FALSE(names.empty());            // the null backend has one
    EXPECT_EQ(A::capture_id_count(f.eng), names.size());
    EXPECT_EQ(f.eng.capture_devices().size(), names.size());   // ids rebuilt, not appended
    EXPECT_EQ(A::capture_id_count(f.eng), names.size());
}

// ================================================================ start / stop

TEST(AudioEngineStart, NeedsAContext)
{
    SpscRing ring(64);
    AudioEngine eng(ring);
    std::string err;
    EXPECT_FALSE(eng.start(AudioEngine::Source::Mic, 16000, -1, err));
    EXPECT_EQ(err, "audio context not initialised");
}

TEST(AudioEngineStart, FileSourceNeedsAFile)
{
    Fixture f;
    std::string err;
    EXPECT_FALSE(f.eng.start(AudioEngine::Source::File, 16000, -1, err));
    EXPECT_EQ(err, "no file loaded");
    EXPECT_FALSE(f.eng.running());
}

TEST(AudioEngineStart, FileStreamsQuantisedSamplesIntoTheRing)
{
    Fixture f(16000);
    std::string err;
    ASSERT_TRUE(f.eng.start(AudioEngine::Source::File, 16000, -1, err)) << err;
    EXPECT_TRUE(f.eng.running());
    EXPECT_EQ(f.eng.source(), AudioEngine::Source::File);
    ASSERT_TRUE(wait_until([&] { return f.ring.fill() >= 400; }));
    f.eng.stop();
    const auto got = drain(f.ring);
    for (size_t i = 0; i < got.size(); i++) ASSERT_EQ(got[i], (int32_t)(i << 16)) << i;
    EXPECT_GT(f.eng.position_s(), 0.0);
}

TEST(AudioEngineStart, FileAtANewRateReopensAtTheSamePlace)
{
    Fixture f(16000);
    f.eng.seek(0.5);                        // frame 8000 at 16 kHz
    std::string err;
    ASSERT_TRUE(f.eng.start(AudioEngine::Source::File, 8000, -1, err)) << err;
    f.eng.stop();
    EXPECT_EQ(A::fs(f.eng), 8000u);
    EXPECT_NEAR(f.eng.position_s(), 0.5, 0.1);
}

TEST(AudioEngineStart, FileAtANewRateFailsIfTheFileVanished)
{
    Fixture f(1600, 16000, L"vanish_start.wav");
    A::path(f.eng) = testwav::temp_dir() + L"/vanished_start.wav";   // reopen will fail
    std::string err;
    EXPECT_FALSE(f.eng.start(AudioEngine::Source::File, 8000, -1, err));
    EXPECT_NE(err.find("cannot open file"), std::string::npos);
}

TEST(AudioEngineStart, MicDefaultAndChosenDevice)
{
    Fixture f;
    const auto names = f.eng.capture_devices();
    std::string err;
    for (int idx : { -1, 0, 99 }) {         // default, a listed device, out of range
        ASSERT_TRUE(f.eng.start(AudioEngine::Source::Mic, 16000, idx, err)) << err;
        EXPECT_TRUE(f.eng.running());
        EXPECT_EQ(f.eng.source(), AudioEngine::Source::Mic);
        f.ring.drain();
        EXPECT_TRUE(wait_until([&] { return f.ring.fill() > 0; })) << idx;
        f.eng.stop();
        EXPECT_FALSE(f.eng.running());
    }
}

// The real (WASAPI) context, asked for a capture device that does not exist:
// ma_device_init() fails and start() reports it. Nothing is opened.
TEST(AudioEngineStart, DeviceInitFailureIsReported)
{
    SpscRing ring(64);
    AudioEngine eng(ring);
    std::string err;
    ASSERT_TRUE(eng.init(err)) << err;
    ma_device_id bogus;
    std::memset(&bogus, 0, sizeof(bogus));
    const wchar_t name[] = L"{00000000-0000-0000-0000-000000000000}.{bogus}";
    std::memcpy(bogus.wasapi, name, sizeof(name));
    A::capture_ids(eng).assign(1, bogus);
    EXPECT_FALSE(eng.start(AudioEngine::Source::Mic, 16000, 0, err));
    EXPECT_EQ(err.rfind("audio device: ", 0), 0u) << err;
    EXPECT_FALSE(eng.running());
}

TEST(AudioEngineStop, IdempotentWhenStopped)
{
    Fixture f;
    f.eng.stop();
    f.eng.stop();
    EXPECT_FALSE(f.eng.running());
}

// ================================================================ set_sample_rate

TEST(AudioEngineSetSampleRate, IdleWithoutFileJustStoresTheRate)
{
    Fixture f;
    std::string err;
    EXPECT_TRUE(f.eng.set_sample_rate(4000, -1, err));
    EXPECT_EQ(A::fs(f.eng), 4000u);
    EXPECT_FALSE(f.eng.running());
}

TEST(AudioEngineSetSampleRate, FileKeepsItsPosition)
{
    Fixture f(16000);
    f.eng.seek(0.25);
    std::string err;
    ASSERT_TRUE(f.eng.set_sample_rate(32000, -1, err)) << err;
    EXPECT_EQ(A::fs(f.eng), 32000u);
    EXPECT_EQ(A::cursor(f.eng).load(), 8000u);   // 4000 * 32000 / 16000
    EXPECT_NEAR(f.eng.position_s(), 0.25, 1e-9);
    EXPECT_FALSE(f.eng.running());               // was not running
}

TEST(AudioEngineSetSampleRate, SameRateDoesNotReopen)
{
    Fixture f(16000);
    f.eng.seek(0.25);
    std::string err;
    ASSERT_TRUE(f.eng.set_sample_rate(16000, -1, err));
    EXPECT_EQ(A::cursor(f.eng).load(), 4000u);
}

TEST(AudioEngineSetSampleRate, RunningStreamIsRestarted)
{
    Fixture f;
    std::string err;
    ASSERT_TRUE(f.eng.start(AudioEngine::Source::Mic, 16000, -1, err)) << err;
    ASSERT_TRUE(f.eng.set_sample_rate(8000, -1, err)) << err;
    EXPECT_TRUE(f.eng.running());
    EXPECT_EQ(f.eng.source(), AudioEngine::Source::Mic);
    EXPECT_EQ(A::device(f.eng).sampleRate, 8000u);
    f.eng.stop();
}

TEST(AudioEngineSetSampleRate, FailsIfTheFileVanished)
{
    Fixture f(1600, 16000, L"vanish_rate.wav");
    A::path(f.eng) = testwav::temp_dir() + L"/vanished_rate.wav";    // reopen will fail
    std::string err;
    EXPECT_FALSE(f.eng.set_sample_rate(8000, -1, err));
    EXPECT_FALSE(err.empty());
}

// ================================================================ seek / rewind / position

TEST(AudioEngineSeek, NoFileIsANoOp)
{
    Fixture f;
    f.eng.seek(3.0);
    EXPECT_EQ(A::cursor(f.eng).load(), 0u);
}

TEST(AudioEngineSeek, ClampsToTheFile)
{
    Fixture f(16000);
    f.eng.seek(-5.0);
    EXPECT_EQ(A::cursor(f.eng).load(), 0u);
    f.eng.seek(99.0);
    EXPECT_EQ(A::cursor(f.eng).load(), 15999u);   // last frame
    f.eng.seek(0.5);
    EXPECT_EQ(A::cursor(f.eng).load(), 8000u);
}

TEST(AudioEngineSeek, StoppedSeeksTheDecoderAndClearsEnd)
{
    Fixture f(1000);
    f.eng.at_end = true;
    f.eng.seek(0.01);                            // frame 160
    EXPECT_FALSE(f.eng.at_end);
    EXPECT_EQ(A::seek_req(f.eng).load(), -1);   // applied directly
    std::vector<int32_t> out(4);
    f.eng.loop = false;
    A::on_playback(f.eng, out.data(), 4);
    EXPECT_EQ(out[0], 160 << 16);
}

TEST(AudioEngineSeek, PlayingDefersToTheCallback)
{
    Fixture f(16000);
    std::string err;
    ASSERT_TRUE(f.eng.start(AudioEngine::Source::File, 16000, -1, err)) << err;
    // Stop the device but keep dev_ok_ semantics by checking the request
    // right after seek(): the callback may consume it at any moment.
    f.eng.seek(0.75);
    EXPECT_EQ(A::cursor(f.eng).load() >= 12000u, true);
    ASSERT_TRUE(wait_until([&] { return A::seek_req(f.eng).load() == -1; }));   // consumed
    f.eng.stop();
    EXPECT_GE(f.eng.position_s(), 0.75);
}

TEST(AudioEngineSeek, RewindGoesToZero)
{
    Fixture f(16000);
    f.eng.seek(0.5);
    f.eng.rewind();
    EXPECT_EQ(A::cursor(f.eng).load(), 0u);
}

TEST(AudioEnginePosition, ZeroRateGivesZero)
{
    Fixture f(1600);
    A::fs(f.eng) = 0;
    EXPECT_EQ(f.eng.position_s(), 0.0);
    EXPECT_EQ(f.eng.length_s(), 0.0);
}

RC_GTEST_PROP(AudioEngineSeek, CursorIsClampedFloorOfSecondsTimesRate, ())
{
    static Fixture f(4000, 16000, L"seek_prop.wav");
    const double s = *rc::gen::map(rc::gen::inRange(-200000, 600000), [](int v) { return v / 100000.0; });
    f.eng.seek(s);
    const uint64_t want = s <= 0 ? 0 : std::min<uint64_t>((uint64_t)(s * 16000.0), 3999u);
    RC_ASSERT(A::cursor(f.eng).load() == want);
    RC_ASSERT(f.eng.position_s() >= 0.0);
    RC_ASSERT(f.eng.position_s() < f.eng.length_s());
}

// ================================================================ data_cb

TEST(AudioEngineDataCb, DispatchesOnSource)
{
    Fixture f(100);
    ma_device dev{};
    dev.pUserData = &f.eng;
    int32_t out[10] = {};
    const int32_t in[10] = { 0x12345678, 0x12345678, 0x12345678, 0x12345678, 0x12345678,
                             0x12345678, 0x12345678, 0x12345678, 0x12345678, 0x12345678 };

    A::src(f.eng) = AudioEngine::Source::File;
    f.eng.monitor = true;
    f.eng.volume = 1.0f;
    A::data_cb(&dev, out, nullptr, 10);
    EXPECT_EQ(out[9], 9 << 16);                  // read from the file
    EXPECT_EQ(drain(f.ring).size(), 10u);

    A::src(f.eng) = AudioEngine::Source::Mic;
    A::data_cb(&dev, nullptr, in, 10);
    const auto got = drain(f.ring);
    ASSERT_EQ(got.size(), 10u);
    EXPECT_EQ(got[0], 0x12345600);               // quantised capture
}

// ================================================================ push_quantised

TEST(AudioEnginePushQuantised, SplitsIntoChunksOf512)
{
    Fixture f;
    std::vector<int32_t> src(1500);
    for (size_t i = 0; i < src.size(); i++) src[i] = (int32_t)(i * 0x01010101u);
    A::push_quantised(f.eng, src.data(), (uint32_t)src.size());
    const auto got = drain(f.ring);
    ASSERT_EQ(got.size(), src.size());
    for (size_t i = 0; i < src.size(); i++) ASSERT_EQ(got[i], pipeline_mic_quantise(src[i])) << i;
}

TEST(AudioEnginePushQuantised, ZeroSamples)
{
    Fixture f;
    A::push_quantised(f.eng, nullptr, 0);
    EXPECT_EQ(f.ring.fill(), 0u);
}

RC_GTEST_PROP(AudioEnginePushQuantised, RingGetsEverySampleQuantisedInOrder, (std::vector<int32_t> src))
{
    SpscRing ring(1u << 16);
    AudioEngine eng(ring);
    if (src.size() < 2000 && *rc::gen::arbitrary<bool>()) src.resize(src.size() + 1300, 0x7FFFFFFF);
    A::push_quantised(eng, src.data(), (uint32_t)src.size());
    const auto got = drain(ring);
    RC_ASSERT(got.size() == src.size());
    for (size_t i = 0; i < src.size(); i++) RC_ASSERT(got[i] == pipeline_mic_quantise(src[i]));
}

// ================================================================ on_capture

TEST(AudioEngineOnCapture, NullInputIsIgnored)
{
    Fixture f;
    A::on_capture(f.eng, nullptr, 100);
    EXPECT_EQ(f.ring.fill(), 0u);
    const int32_t in[3] = { 0x7FFFFFFF, -1, 0x1FF };
    A::on_capture(f.eng, in, 3);
    const auto got = drain(f.ring);
    ASSERT_EQ(got.size(), 3u);
    EXPECT_EQ(got[0], 0x7FFFFF00);
    EXPECT_EQ(got[1], (int32_t)0xFFFFFF00u);
    EXPECT_EQ(got[2], 0x100);
}

// ================================================================ on_playback

TEST(AudioEngineOnPlayback, AppliesAPendingSeekFirst)
{
    Fixture f(1000);
    A::seek_req(f.eng) = 500;
    f.eng.at_end = true;
    std::vector<int32_t> out(3);
    A::on_playback(f.eng, out.data(), 3);
    EXPECT_EQ(out[0], 500 << 16);
    EXPECT_EQ(A::seek_req(f.eng).load(), -1);
    EXPECT_FALSE(f.eng.at_end);
    EXPECT_EQ(A::cursor(f.eng).load(), 503u);
}

TEST(AudioEngineOnPlayback, LoopWrapsToTheStart)
{
    Fixture f(10);
    f.eng.loop = true;
    std::vector<int32_t> out(25);
    A::on_playback(f.eng, out.data(), 25);
    for (int i = 0; i < 25; i++) EXPECT_EQ(out[i], (i % 10) << 16) << i;
    EXPECT_FALSE(f.eng.at_end);
    EXPECT_EQ(A::cursor(f.eng).load(), 5u);
}

TEST(AudioEngineOnPlayback, WithoutLoopEndsInSilence)
{
    Fixture f(10);
    f.eng.loop = false;
    std::vector<int32_t> out(16, -7);
    A::on_playback(f.eng, out.data(), 16);
    EXPECT_TRUE(f.eng.at_end);
    for (int i = 0; i < 10; i++) EXPECT_EQ(out[i], i << 16);
    for (int i = 10; i < 16; i++) EXPECT_EQ(out[i], 0) << i;
    const auto dsp = drain(f.ring);              // the DSP hears the silence too
    ASSERT_EQ(dsp.size(), 16u);
    EXPECT_EQ(dsp[15], 0);
}

TEST(AudioEngineOnPlayback, EmptyLoopingFileDoesNotSpin)
{
    Fixture f;
    const auto p = testwav::write_pcm16(L"empty.wav", 16000, {});
    std::string err;
    if (!f.eng.open_file(p, 16000, err)) GTEST_SKIP() << "decoder rejects empty WAV: " << err;
    f.eng.loop = true;
    std::vector<int32_t> out(8, 5);
    A::on_playback(f.eng, out.data(), 8);        // must return
    for (int32_t v : out) EXPECT_EQ(v, 0);
}

TEST(AudioEngineOnPlayback, NoDecoderPlaysSilence)
{
    Fixture f;
    std::vector<int32_t> out(8, 5);
    A::on_playback(f.eng, out.data(), 8);
    for (int32_t v : out) EXPECT_EQ(v, 0);
    EXPECT_EQ(drain(f.ring).size(), 8u);
}

TEST(AudioEngineOnPlayback, MuteVolumeAndFullGain)
{
    Fixture f(1000);
    std::vector<int32_t> out(4);

    f.eng.monitor = false;                       // muted: speakers silent
    f.eng.volume = 1.0f;
    A::on_playback(f.eng, out.data(), 4);
    for (int32_t v : out) EXPECT_EQ(v, 0);

    f.eng.monitor = true;
    f.eng.volume = 0.0f;                         // zero volume
    A::on_playback(f.eng, out.data(), 4);
    for (int32_t v : out) EXPECT_EQ(v, 0);

    f.eng.volume = 0.5f;                         // scaled
    A::on_playback(f.eng, out.data(), 4);
    EXPECT_EQ(out[0], (int32_t)((8 << 16) * 0.5));
    EXPECT_EQ(out[3], (int32_t)((11 << 16) * 0.5));

    f.eng.volume = 1.0f;                         // >= 0.999: untouched
    A::on_playback(f.eng, out.data(), 4);
    EXPECT_EQ(out[0], 12 << 16);

    // The DSP always got the full-level signal.
    const auto dsp = drain(f.ring);
    ASSERT_EQ(dsp.size(), 16u);
    for (int i = 0; i < 16; i++) EXPECT_EQ(dsp[i], i << 16) << i;
}

RC_GTEST_PROP(AudioEngineOnPlayback, SpeakerGainNeverAffectsTheDsp, ())
{
    static Fixture f(5000, 16000, L"gain_prop.wav");
    f.eng.rewind();
    f.ring.drain();
    f.eng.loop = true;
    f.eng.monitor = *rc::gen::arbitrary<bool>();
    const float vol = *rc::gen::map(rc::gen::inRange(0, 1001), [](int v) { return v / 1000.0f; });
    f.eng.volume = vol;
    const uint32_t start = *rc::gen::inRange<uint32_t>(0, 5000);
    A::seek_req(f.eng) = start;              // exact frame, applied by on_playback
    const uint32_t n = *rc::gen::inRange<uint32_t>(1, 3000);
    std::vector<int32_t> out(n);
    A::on_playback(f.eng, out.data(), n);
    const auto dsp = drain(f.ring);
    RC_ASSERT(dsp.size() == n);
    const float gain = f.eng.monitor ? vol : 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        const int32_t full = (int32_t)(((start + i) % 5000u) << 16);
        RC_ASSERT(dsp[i] == full);
        int32_t want = full;
        if (gain <= 0.0f) want = 0;
        else if (gain < 0.999f) want = (int32_t)((double)full * gain);
        RC_ASSERT(out[i] == want);
    }
}

RC_GTEST_PROP(AudioEngineOnPlayback, ChunkedReadsEqualOneLongRead, ())
{
    // Any split of the callback periods yields the same stream (loop on/off).
    static Fixture f(700, 16000, L"chunk_prop.wav");
    f.eng.rewind();
    f.ring.drain();
    const bool loop = *rc::gen::arbitrary<bool>();
    f.eng.loop = loop;
    f.eng.monitor = true;
    f.eng.volume = 1.0f;
    const auto chunks = *rc::gen::container<std::vector<uint32_t>>(rc::gen::inRange<uint32_t>(1, 400));
    uint64_t total = 0;
    std::vector<int32_t> out;
    for (uint32_t c : chunks) {
        std::vector<int32_t> buf(c);
        A::on_playback(f.eng, buf.data(), c);
        out.insert(out.end(), buf.begin(), buf.end());
        total += c;
    }
    for (uint64_t i = 0; i < total; i++) {
        const int32_t want = loop ? (int32_t)((i % 700u) << 16) : (i < 700 ? (int32_t)(i << 16) : 0);
        RC_ASSERT(out[i] == want);
    }
    RC_ASSERT(f.eng.at_end == (!loop && total > 700));
}

RC_GTEST_PROP(AudioEngineSetSampleRate, CursorScalesWithTheRate, ())
{
    static Fixture f(16000, 16000, L"rate_prop.wav");
    std::string err;
    const auto rate = rc::gen::element<uint32_t>(2000u, 4000u, 8000u, 16000u, 32000u);
    const uint32_t from = *rate, to = *rate;
    RC_ASSERT(f.eng.set_sample_rate(from, -1, err));
    const double t = *rc::gen::inRange(0, 900) / 1000.0;
    f.eng.seek(t);
    const uint64_t pos = A::cursor(f.eng).load();
    RC_ASSERT(f.eng.set_sample_rate(to, -1, err));
    RC_ASSERT(A::fs(f.eng) == to);
    if (from != to) RC_ASSERT(A::cursor(f.eng).load() == pos * to / from);
    RC_ASSERT(std::fabs(f.eng.position_s() - t) <= 1.0 / std::min(from, to) + 1e-9);
}
