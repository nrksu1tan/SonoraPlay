#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <future>
#include <random>
#include <vector>

#include "audio/AudioProcessing.h"
#include "audio/PlaySound.h"
#include "audio/Resampler.h"
#include "audio/WaveHeader.h"

using namespace std;
using namespace AudioOut;

namespace
{
    constexpr double Pi = 3.14159265358979323846;

    vector<uint8_t> Bytes(const void* p, size_t n)
    {
        const uint8_t* b = static_cast<const uint8_t*>(p);
        return vector<uint8_t>(b, b + n);
    }

    // least-squares fit of a sine of a known frequency: amplitude and the RMS of the rest relative to the sine (THD+N)
    struct SineFit
    {
        double amplitude;
        double residualDb;
    };

    SineFit FitSine(const vector<float>& y, size_t first, size_t last, int channels, int channel, double freq, double rate)
    {
        double s11 = 0, s22 = 0, s12 = 0, b1 = 0, b2 = 0;

        for (size_t n = first; n < last; ++n)
        {
            const double s = sin(2 * Pi * freq * n / rate);
            const double c = cos(2 * Pi * freq * n / rate);
            const double v = y[n * channels + channel];
            s11 += s * s;
            s22 += c * c;
            s12 += s * c;
            b1 += v * s;
            b2 += v * c;
        }
        const double det = s11 * s22 - s12 * s12;
        const double a = (b1 * s22 - b2 * s12) / det;
        const double b = (b2 * s11 - b1 * s12) / det;
        double residual = 0;

        for (size_t n = first; n < last; ++n)
        {
            const double fit = a * sin(2 * Pi * freq * n / rate) + b * cos(2 * Pi * freq * n / rate);
            const double e = y[n * channels + channel] - fit;
            residual += e * e;
        }
        const double amplitude = hypot(a, b);
        const double rmsResidual = sqrt(residual / static_cast<double>(last - first));
        return { amplitude, 20 * log10(rmsResidual / (amplitude / sqrt(2.0)) + 1e-300) };
    }

    vector<float> Sine(size_t frames, int channels, const vector<double>& freqs, double rate, double amplitude)
    {
        vector<float> x(frames * channels);

        for (size_t n = 0; n < frames; ++n)
        {
            for (int c = 0; c < channels; ++c)
            {
                x[n * channels + c] = static_cast<float>(amplitude * sin(2 * Pi * freqs[c] * n / rate));
            }
        }
        return x;
    }

    // pushes and pulls in uneven pieces, like the render thread
    vector<float> Resample(Resampler& r, const vector<float>& in, int channels, uint32_t seed = 1)
    {
        mt19937 rng(seed);
        uniform_int_distribution<size_t> pushSize(1, 1024);
        uniform_int_distribution<size_t> pullSize(1, 700);
        vector<float> out;
        vector<float> buf(1024 * channels);
        const size_t inFrames = in.size() / channels;
        size_t pos = 0;

        for (;;)
        {
            const size_t n = r.Pull(buf.data(), pullSize(rng));
            out.insert(out.end(), buf.begin(), buf.begin() + n * channels);

            if (n == 0)
            {
                if (pos >= inFrames)
                {
                    break;
                }
                const size_t k = min({ inFrames - pos, pushSize(rng), r.FreeInputFrames() });
                EXPECT_EQ(k, r.Push(in.data() + pos * channels, k));
                pos += k;
            }
        }
        return out;
    }
}

///////////////////////////////////////////////////////////////////
// sample formats

TEST(AudioOutput, Int16RoundTripIsExact)
{
    vector<int16_t> in;

    for (int v = -32768; v <= 32767; ++v)
    {
        in.push_back(static_cast<int16_t>(v));
    }
    vector<float> f(in.size());
    vector<int16_t> out(in.size());

    ToFloat(reinterpret_cast<const uint8_t*>(in.data()), SampleType::Int16, f.data(), in.size());
    FromFloat(f.data(), reinterpret_cast<uint8_t*>(out.data()), SampleType::Int16, 16, f.size(), nullptr);

    EXPECT_EQ(in, out);
    EXPECT_FLOAT_EQ(-1.f, f.front());
}

TEST(AudioOutput, Int24RoundTripIsExact)
{
    vector<int32_t> values = { -8388608, -8388607, -1, 0, 1, 8388606, 8388607 };

    for (int32_t v = -8388608; v < 8388607; v += 4099)
    {
        values.push_back(v);
    }
    vector<uint8_t> packed(values.size() * 3);

    for (size_t i = 0; i < values.size(); ++i)
    {
        const uint32_t u = static_cast<uint32_t>(values[i]);
        packed[i * 3] = static_cast<uint8_t>(u);
        packed[i * 3 + 1] = static_cast<uint8_t>(u >> 8);
        packed[i * 3 + 2] = static_cast<uint8_t>(u >> 16);
    }
    vector<float> f(values.size());
    ToFloat(packed.data(), SampleType::Int24, f.data(), values.size());

    for (size_t i = 0; i < values.size(); ++i)
    {
        EXPECT_EQ(static_cast<double>(values[i]) / 8388608.0, f[i]);
    }
    // back to packed 24-bit, and to 24 bits in a 32-bit container
    vector<uint8_t> packedOut(packed.size());
    vector<int32_t> in32(values.size());

    FromFloat(f.data(), packedOut.data(), SampleType::Int24, 24, f.size(), nullptr);
    FromFloat(f.data(), reinterpret_cast<uint8_t*>(in32.data()), SampleType::Int32, 24, f.size(), nullptr);

    EXPECT_EQ(packed, packedOut);

    for (size_t i = 0; i < values.size(); ++i)
    {
        EXPECT_EQ(static_cast<int32_t>(static_cast<uint32_t>(values[i]) << 8), in32[i]);
    }
}

TEST(AudioOutput, UInt8RoundTripIsExact)
{
    vector<uint8_t> in(256);

    for (int i = 0; i < 256; ++i)
    {
        in[i] = static_cast<uint8_t>(i);
    }
    vector<float> f(256);
    vector<uint8_t> out(256);

    ToFloat(in.data(), SampleType::UInt8, f.data(), 256);
    FromFloat(f.data(), out.data(), SampleType::UInt8, 8, 256, nullptr);

    EXPECT_EQ(in, out);
    EXPECT_EQ(0.f, f[128]);
}

TEST(AudioOutput, ConversionClips)
{
    const float in[] = { 1.5f, -1.5f, 1.f, -1.f, NAN, INFINITY, -INFINITY, 0.5f };
    const size_t n = sizeof(in) / sizeof(in[0]);

    int16_t s16[n];
    FromFloat(in, reinterpret_cast<uint8_t*>(s16), SampleType::Int16, 16, n, nullptr);
    EXPECT_EQ(32767, s16[0]);
    EXPECT_EQ(-32768, s16[1]);
    EXPECT_EQ(32767, s16[2]);
    EXPECT_EQ(-32768, s16[3]);
    EXPECT_EQ(0, s16[4]);
    EXPECT_EQ(32767, s16[5]);
    EXPECT_EQ(-32768, s16[6]);
    EXPECT_EQ(16384, s16[7]);

    int32_t s32[n];
    FromFloat(in, reinterpret_cast<uint8_t*>(s32), SampleType::Int32, 32, n, nullptr);
    EXPECT_EQ(INT32_MAX, s32[0]);
    EXPECT_EQ(INT32_MIN, s32[1]);
    EXPECT_EQ(INT32_MAX, s32[2]);
    EXPECT_EQ(INT32_MIN, s32[3]);
    EXPECT_EQ(0, s32[4]);
    EXPECT_EQ(1 << 30, s32[7]);

    float f32[n];
    FromFloat(in, reinterpret_cast<uint8_t*>(f32), SampleType::Float32, 32, n, nullptr);
    EXPECT_EQ(1.f, f32[0]);
    EXPECT_EQ(-1.f, f32[1]);
    EXPECT_EQ(0.f, f32[4]);
    EXPECT_EQ(1.f, f32[5]);
    EXPECT_EQ(-1.f, f32[6]);
    EXPECT_EQ(0.5f, f32[7]);

    // float input which isn't finite is silenced
    float bad[] = { NAN, INFINITY, 0.25f };
    float clean[3];
    ToFloat(reinterpret_cast<const uint8_t*>(bad), SampleType::Float32, clean, 3);
    EXPECT_EQ(0.f, clean[0]);
    EXPECT_EQ(0.f, clean[1]);
    EXPECT_EQ(0.25f, clean[2]);
}

TEST(AudioOutput, CopyIntegerIsBitPerfect)
{
    // 16-bit stereo into 24-in-32, 32 and packed 24-bit
    const int16_t in[] = { -32768, 32767, -1, 1, 12345, -12345 };
    const size_t frames = 3;

    int32_t out32[6];
    CopyInteger(reinterpret_cast<const uint8_t*>(in), SampleType::Int16, 2, reinterpret_cast<uint8_t*>(out32), SampleType::Int32, 2, nullptr, frames);

    for (size_t i = 0; i < 6; ++i)
    {
        EXPECT_EQ(static_cast<int32_t>(static_cast<uint32_t>(static_cast<int32_t>(in[i])) << 16), out32[i]);
    }
    // and back
    int16_t back[6];
    CopyInteger(reinterpret_cast<const uint8_t*>(out32), SampleType::Int32, 2, reinterpret_cast<uint8_t*>(back), SampleType::Int16, 2, nullptr, frames);
    EXPECT_EQ(0, memcmp(in, back, sizeof(in)));

    uint8_t packed[18];
    CopyInteger(reinterpret_cast<const uint8_t*>(in), SampleType::Int16, 2, packed, SampleType::Int24, 2, nullptr, frames);
    EXPECT_EQ(0x00, packed[0]);
    EXPECT_EQ(0x00, packed[1]);
    EXPECT_EQ(0x80, packed[2]);

    // mono to both channels
    const int16_t mono[] = { 100, -200 };
    const int8_t map[] = { 0, 0 };
    int16_t stereo[4];
    CopyInteger(reinterpret_cast<const uint8_t*>(mono), SampleType::Int16, 1, reinterpret_cast<uint8_t*>(stereo), SampleType::Int16, 2, map, 2);
    EXPECT_EQ(100, stereo[0]);
    EXPECT_EQ(100, stereo[1]);
    EXPECT_EQ(-200, stereo[2]);
    EXPECT_EQ(-200, stereo[3]);
}

///////////////////////////////////////////////////////////////////
// dither

TEST(AudioOutput, TpdfDitherIsTriangularWithinOneLsb)
{
    TpdfDither dither(1234);
    const int n = 200000;
    double sum = 0, sum2 = 0;
    float lo = 0, hi = 0;

    for (int i = 0; i < n; ++i)
    {
        const float d = dither.Next();
        lo = min(lo, d);
        hi = max(hi, d);
        sum += d;
        sum2 += static_cast<double>(d) * d;
    }
    EXPECT_GT(lo, -1.f);
    EXPECT_LT(hi, 1.f);
    EXPECT_LT(lo, -0.95f);
    EXPECT_GT(hi, 0.95f);
    EXPECT_NEAR(0., sum / n, 0.01);
    // variance of the difference of two uniform values: 1/6 LSB^2
    EXPECT_NEAR(1. / 6., sum2 / n, 0.01);
}

TEST(AudioOutput, DitheredQuantizationIsUnbiasedAndSmall)
{
    // 1000.3 LSB of 16 bits: dithered output stays within one LSB and averages to the true value
    const float x = static_cast<float>(1000.3 / 32768.0);
    const size_t n = 100000;
    vector<float> in(n, x);
    vector<int16_t> out(n);
    TpdfDither dither(99);

    FromFloat(in.data(), reinterpret_cast<uint8_t*>(out.data()), SampleType::Int16, 16, n, &dither);

    double sum = 0;

    for (const int16_t v : out)
    {
        EXPECT_GE(v, 999);
        EXPECT_LE(v, 1001);
        sum += v;
    }
    EXPECT_NEAR(1000.3, sum / n, 0.02);

    // without dither: plain rounding
    FromFloat(in.data(), reinterpret_cast<uint8_t*>(out.data()), SampleType::Int16, 16, 1, nullptr);
    EXPECT_EQ(1000, out[0]);
}

///////////////////////////////////////////////////////////////////
// gain

TEST(AudioOutput, GainOfOneLeavesSamplesUntouched)
{
    GainRamp gain;
    gain.Configure(48000, 15.0);
    gain.Reset(1.f);
    EXPECT_TRUE(gain.IsUnity());

    vector<float> samples = { 0.1f, -0.7f, 1e-30f, 0.999999f, -1.f, 0.333333f };
    const vector<float> original = samples;
    gain.Apply(samples.data(), 3, 2);

    EXPECT_EQ(0, memcmp(samples.data(), original.data(), samples.size() * sizeof(float)));
}

TEST(AudioOutput, GainRampsSmoothlyToTheTarget)
{
    const uint32_t rate = 48000;
    GainRamp gain;
    gain.Configure(rate, 15.0);
    gain.Reset(1.f);
    gain.SetTarget(0.25f);
    EXPECT_FALSE(gain.IsUnity());

    const size_t rampFrames = rate * 15 / 1000;
    vector<float> samples(rampFrames * 2 * 2, 1.f);
    gain.Apply(samples.data(), rampFrames * 2, 2);

    // no jump at the start, monotonic, no step larger than the ramp step, exact at the end
    EXPECT_GT(samples[0], 0.99f);
    const float step = 0.75f / rampFrames;

    for (size_t f = 1; f < rampFrames * 2; ++f)
    {
        EXPECT_LE(samples[f * 2], samples[(f - 1) * 2]);
        EXPECT_LE(samples[(f - 1) * 2] - samples[f * 2], step * 1.01f);
        EXPECT_EQ(samples[f * 2], samples[f * 2 + 1]);
    }
    EXPECT_EQ(0.25f, samples[(rampFrames - 1) * 2]);
    EXPECT_EQ(0.25f, samples.back());
    EXPECT_EQ(0.25f, gain.Current());

    // back to 1: exactly unity again
    gain.SetTarget(1.f);
    vector<float> more(rampFrames * 2 * 2, 0.5f);
    gain.Apply(more.data(), rampFrames * 2, 2);
    EXPECT_TRUE(gain.IsUnity());
    EXPECT_EQ(0.5f, more.back());

    // out of range targets are clamped
    gain.SetTarget(-1.f);
    EXPECT_EQ(0.f, gain.Target());
    gain.SetTarget(NAN);
    EXPECT_EQ(0.f, gain.Target());
    gain.SetTarget(100.f);
    EXPECT_EQ(16.f, gain.Target());
}

///////////////////////////////////////////////////////////////////
// fades

TEST(AudioOutput, EnvelopeFadesInAndMirrorsTheFadeOut)
{
    const uint32_t rate = 48000;
    OutputEnvelope env;
    env.Configure(rate, 2, 5.0, 10.0);
    EXPECT_TRUE(env.IsSilent());

    // fade in over 10 ms
    vector<float> a(960 * 2, 0.5f);
    env.ProcessAudio(a.data(), 960);
    EXPECT_LT(a[0], 0.001f);
    EXPECT_TRUE(env.IsFadingIn() || env.IsOpen());

    vector<float> b(960 * 2);

    for (size_t f = 0; f < 960; ++f)
    {
        b[f * 2] = b[f * 2 + 1] = static_cast<float>(0.8 * sin(2 * Pi * 440 * f / rate));
    }
    env.ProcessAudio(b.data(), 960);
    EXPECT_TRUE(env.IsOpen());

    // the fade-out continues from the last frame played and ends in silence
    env.BeginFadeOut();
    EXPECT_TRUE(env.IsFadingOut());

    const size_t n = env.FadeOutFrames();
    vector<float> tail(n * 2);
    EXPECT_EQ(n - 10, env.RenderFadeOut(tail.data(), n - 10));
    EXPECT_EQ(10u, env.RenderFadeOut(tail.data() + (n - 10) * 2, 100));
    EXPECT_TRUE(env.IsSilent());

    EXPECT_NEAR(b[959 * 2], tail[0], 0.01f);
    EXPECT_NEAR(0.f, tail[(n - 1) * 2], 1e-6f);

    for (size_t f = 0; f < n; ++f)
    {
        EXPECT_LE(fabs(tail[f * 2]), 0.8f);
    }
    // nothing to fade when silent
    env.BeginFadeOut();
    EXPECT_TRUE(env.IsSilent());
}

///////////////////////////////////////////////////////////////////
// channels

TEST(AudioOutput, MonoGoesToBothSpeakers)
{
    ChannelMixer mixer;
    mixer.Configure(1, 0, 2, 0);
    EXPECT_TRUE(mixer.IsSelection());
    EXPECT_FALSE(mixer.IsIdentity());

    const float in[] = { 0.5f, -0.25f };
    float out[4];
    mixer.Process(in, out, 2);
    EXPECT_EQ(0.5f, out[0]);
    EXPECT_EQ(0.5f, out[1]);
    EXPECT_EQ(-0.25f, out[2]);
    EXPECT_EQ(-0.25f, out[3]);

    // also on a 7.1 device: front left and right only
    mixer.Configure(1, 0, 8, 0);
    EXPECT_EQ(1.f, mixer.Coefficient(0, 0));
    EXPECT_EQ(1.f, mixer.Coefficient(1, 0));

    for (int c = 2; c < 8; ++c)
    {
        EXPECT_EQ(0.f, mixer.Coefficient(c, 0));
    }
}

TEST(AudioOutput, StereoLayouts)
{
    ChannelMixer mixer;
    mixer.Configure(2, 0, 2, 0);
    EXPECT_TRUE(mixer.IsIdentity());

    // stereo on a mono device
    mixer.Configure(2, 0, 1, 0);
    EXPECT_FLOAT_EQ(0.5f, mixer.Coefficient(0, 0));
    EXPECT_FLOAT_EQ(0.5f, mixer.Coefficient(0, 1));

    // stereo on a 5.1 device: front left / right, the rest silent, lossless
    mixer.Configure(2, 0, 6, 0);
    EXPECT_TRUE(mixer.IsSelection());
    EXPECT_EQ(0, mixer.SelectionMap()[0]);
    EXPECT_EQ(1, mixer.SelectionMap()[1]);

    for (int c = 2; c < 6; ++c)
    {
        EXPECT_EQ(-1, mixer.SelectionMap()[c]);
    }
}

TEST(AudioOutput, SurroundDownmixCantClip)
{
    for (const int channels : { 3, 4, 5, 6, 7, 8 })
    {
        ChannelMixer mixer;
        mixer.Configure(channels, 0, 2, 0);

        // full scale on every channel at once stays within -1 .. 1
        vector<float> in(channels, 1.f);
        float out[2];
        mixer.Process(in.data(), out, 1);
        EXPECT_LE(out[0], 1.0001f) << channels;
        EXPECT_LE(out[1], 1.0001f) << channels;
        EXPECT_GT(out[0], 0.5f) << channels;

        // left stays left, right stays right
        EXPECT_GT(mixer.Coefficient(0, 0), 0.f);
        EXPECT_EQ(0.f, mixer.Coefficient(0, 1));
        EXPECT_EQ(0.f, mixer.Coefficient(1, 0));
        EXPECT_GT(mixer.Coefficient(1, 1), 0.f);
    }
    // 5.1: center in both, LFE dropped, surrounds on their side
    ChannelMixer mixer;
    mixer.Configure(6, 0, 2, 0);
    EXPECT_GT(mixer.Coefficient(0, 2), 0.f);
    EXPECT_FLOAT_EQ(mixer.Coefficient(0, 2), mixer.Coefficient(1, 2));
    EXPECT_EQ(0.f, mixer.Coefficient(0, 3));
    EXPECT_EQ(0.f, mixer.Coefficient(1, 3));
    EXPECT_GT(mixer.Coefficient(0, 4), 0.f);
    EXPECT_EQ(0.f, mixer.Coefficient(1, 4));
    EXPECT_GT(mixer.Coefficient(1, 5), 0.f);
}

///////////////////////////////////////////////////////////////////
// resampler

TEST(AudioOutput, ResamplerKeepsTheFrequencyWithLowDistortion)
{
    struct Case
    {
        uint32_t in;
        uint32_t out;
        double freq;
    };
    const Case cases[] = {
        { 44100, 48000, 1000 },
        { 48000, 44100, 1000 },
        { 44100, 48000, 19000 },
        { 44100, 96000, 1000 },
        { 96000, 48000, 1000 },
        { 22050, 48000, 1000 },
        { 44100, 47999, 1000 },     // not a small ratio: interpolated phases
    };
    for (const Case& c : cases)
    {
        Resampler r;
        ASSERT_TRUE(r.Configure(c.in, c.out, 2, 1024));
        ASSERT_TRUE(r.IsActive());

        const size_t inFrames = c.in / 4;
        const auto in = Sine(inFrames, 2, { c.freq, c.freq * 0.5 }, c.in, 0.5);
        const auto out = Resample(r, in, 2);
        const size_t outFrames = out.size() / 2;

        // all output except what's still in the filter
        const double expected = static_cast<double>(inFrames) * c.out / c.in;
        EXPECT_NEAR(expected, outFrames + r.BufferedInputFrames() * c.out / c.in, 2.0) << c.in << " -> " << c.out;

        const size_t skip = r.Taps() * 2;
        ASSERT_GT(outFrames, 4 * skip);

        for (int ch = 0; ch < 2; ++ch)
        {
            const double f = ch == 0 ? c.freq : c.freq * 0.5;
            const SineFit fit = FitSine(out, skip, outFrames - skip, 2, ch, f, c.out);
            EXPECT_NEAR(0.5, fit.amplitude, 0.0005) << c.in << " -> " << c.out << " ch " << ch;
            EXPECT_LT(fit.residualDb, -100.0) << c.in << " -> " << c.out << " ch " << ch;
        }
    }
}

TEST(AudioOutput, ResamplerSuppressesAliasing)
{
    // 23 kHz doesn't exist at 44.1 kHz: it must vanish instead of folding back to 21.1 kHz
    Resampler r;
    ASSERT_TRUE(r.Configure(48000, 44100, 1, 1024));
    const auto in = Sine(24000, 1, { 23000 }, 48000, 0.5);
    const auto out = Resample(r, in, 1);
    const size_t skip = r.Taps() * 2;
    ASSERT_GT(out.size(), 4 * skip);

    double sum = 0;

    for (size_t n = skip; n < out.size() - skip; ++n)
    {
        sum += static_cast<double>(out[n]) * out[n];
    }
    const double rms = sqrt(sum / (out.size() - 2 * skip));
    EXPECT_LT(20 * log10(rms / (0.5 / sqrt(2.0)) + 1e-300), -100.0);
}

TEST(AudioOutput, ResamplerIsIndependentOfTheBlockSizes)
{
    Resampler a, b;
    ASSERT_TRUE(a.Configure(44100, 48000, 2, 1024));
    ASSERT_TRUE(b.Configure(44100, 48000, 2, 1024));

    const auto in = Sine(20000, 2, { 997, 3001 }, 44100, 0.7);
    const auto outA = Resample(a, in, 2, 1);
    const auto outB = Resample(b, in, 2, 2);

    ASSERT_EQ(outA.size(), outB.size());
    EXPECT_EQ(0, memcmp(outA.data(), outB.data(), outA.size() * sizeof(float)));

    // the latency report: about half the filter
    EXPECT_NEAR(static_cast<double>(a.Taps()) / 2, a.BufferedInputFrames(), 2.0);

    // a reset starts from silence
    a.Reset();
    EXPECT_EQ(a.Taps(), a.InputFramesFor(1) + a.Taps() / 2 - 1);
}

TEST(AudioOutput, ResamplerSameRateIsInactive)
{
    Resampler r;
    ASSERT_TRUE(r.Configure(48000, 48000, 2));
    EXPECT_FALSE(r.IsActive());
    EXPECT_FALSE(r.Configure(0, 48000, 2));
}

///////////////////////////////////////////////////////////////////
// FIFO

TEST(AudioOutput, FifoKeepsOrderAndEpochs)
{
    PcmFifo fifo;
    ASSERT_TRUE(fifo.Init(4, 16));
    EXPECT_TRUE(fifo.Empty());

    for (uint8_t i = 0; i < 4; ++i)
    {
        PcmFifo::Block* b = fifo.BeginWrite();
        ASSERT_NE(nullptr, b);
        memset(b->data, i, 8);
        fifo.CommitWrite(8, i / 2);
    }
    EXPECT_EQ(nullptr, fifo.BeginWrite());
    EXPECT_EQ(32u, fifo.QueuedBytes());

    PcmFifo::Block* b = fifo.Front();
    ASSERT_NE(nullptr, b);
    EXPECT_EQ(0u, b->epoch);
    fifo.Consume(3);
    EXPECT_EQ(3u, fifo.Front()->offset);
    EXPECT_EQ(29u, fifo.QueuedBytes());
    fifo.Consume(5);

    b = fifo.Front();
    EXPECT_EQ(1, b->data[0]);
    fifo.PopFront();

    b = fifo.Front();
    EXPECT_EQ(2, b->data[0]);
    EXPECT_EQ(1u, b->epoch);
    EXPECT_EQ(16u, fifo.QueuedBytes());

    // freed blocks can be written again
    EXPECT_NE(nullptr, fifo.BeginWrite());
}

TEST(AudioOutput, FifoAcrossThreads)
{
    PcmFifo fifo;
    ASSERT_TRUE(fifo.Init(8, 64));
    const uint32_t total = 200000;

    auto producer = async(launch::async, [&fifo, total]()
        {
            uint32_t next = 0;

            while (next < total)
            {
                PcmFifo::Block* b = fifo.BeginWrite();

                if (!b)
                {
                    this_thread::yield();
                    continue;
                }
                const uint32_t n = min<uint32_t>(16, total - next);

                for (uint32_t i = 0; i < n; ++i, ++next)
                {
                    memcpy(b->data + i * 4, &next, 4);
                }
                fifo.CommitWrite(n * 4, 0);
            }
        });
    uint32_t expected = 0;

    while (expected < total)
    {
        PcmFifo::Block* b = fifo.Front();

        if (!b)
        {
            this_thread::yield();
            continue;
        }
        uint32_t v;
        memcpy(&v, b->data + b->offset, 4);
        ASSERT_EQ(expected, v);
        fifo.Consume(4);
        ++expected;
    }
    producer.get();
    EXPECT_TRUE(fifo.Empty());
    EXPECT_EQ(0u, fifo.QueuedBytes());
}

///////////////////////////////////////////////////////////////////
// WAV header

namespace
{
    struct MemoryReader
    {
        vector<uint8_t> data;
        size_t pos = 0;

        size_t operator()(void* buf, size_t n)
        {
            n = min(n, data.size() - pos);
            memcpy(buf, data.data() + pos, n);
            pos += n;
            return n;
        }
    };
}

TEST(AudioOutput, ReadsThePipeHeader)
{
    for (const bool isFloat : { false, true })
    {
        Audio::WaveHeader hdr;
        hdr.init(44100, isFloat ? 32 : 16, 2, isFloat);

        MemoryReader reader{ Bytes(&hdr, hdr.mySize()) };
        reader.data.push_back(0x12);

        PcmFormat f;
        uint64_t dataBytes = 1;
        ASSERT_TRUE(ReadWaveHeader(ref(reader), f, dataBytes));
        EXPECT_EQ(44100u, f.sampleRate);
        EXPECT_EQ(2u, f.channels);
        EXPECT_EQ(isFloat ? SampleType::Float32 : SampleType::Int16, f.type);
        EXPECT_EQ(0u, dataBytes);
        EXPECT_EQ(44u, reader.pos);
    }
}

TEST(AudioOutput, ReadsExtensibleHeadersAndSkipsChunks)
{
    vector<uint8_t> wav;
    const auto put = [&wav](const void* p, size_t n)
        {
            const uint8_t* b = static_cast<const uint8_t*>(p);
            wav.insert(wav.end(), b, b + n);
        };
    const auto u16 = [&put](uint16_t v) { put(&v, 2); };
    const auto u32 = [&put](uint32_t v) { put(&v, 4); };

    put("RIFF", 4);
    u32(0);
    put("WAVE", 4);
    put("LIST", 4);
    u32(3);
    put("abc\0", 4);    // odd size + pad byte
    put("fmt ", 4);
    u32(40);
    u16(0xfffe);        // extensible
    u16(6);
    u32(96000);
    u32(96000 * 24);
    u16(24);
    u16(32);
    u16(22);
    u16(24);            // valid bits
    u32(0x60f);         // 5.1 with side speakers
    const uint8_t pcm[16] = { 1, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 };
    put(pcm, 16);
    put("data", 4);
    u32(4800);

    MemoryReader reader{ wav };
    PcmFormat f;
    uint64_t dataBytes = 0;
    ASSERT_TRUE(ReadWaveHeader(ref(reader), f, dataBytes));
    EXPECT_EQ(96000u, f.sampleRate);
    EXPECT_EQ(6u, f.channels);
    EXPECT_EQ(SampleType::Int32, f.type);
    EXPECT_EQ(24, f.Bits());
    EXPECT_EQ(0x60fu, f.Mask());
    EXPECT_EQ(4800u, dataBytes);
    EXPECT_EQ(24u, f.FrameBytes());
}

TEST(AudioOutput, RejectsUnsupportedStreams)
{
    Audio::WaveHeader hdr;

    hdr.init(4000, 16, 2);   // too slow
    MemoryReader slow{ Bytes(&hdr, hdr.mySize()) };
    PcmFormat f;
    uint64_t dataBytes = 0;
    EXPECT_FALSE(ReadWaveHeader(ref(slow), f, dataBytes));

    hdr.init(48000, 16, 9);  // too many channels
    MemoryReader wide{ Bytes(&hdr, hdr.mySize()) };
    EXPECT_FALSE(ReadWaveHeader(ref(wide), f, dataBytes));

    hdr.init(48000, 12, 2);  // odd bit depth
    MemoryReader odd{ Bytes(&hdr, hdr.mySize()) };
    EXPECT_FALSE(ReadWaveHeader(ref(odd), f, dataBytes));

    MemoryReader truncated{ Bytes(&hdr, 20) };
    EXPECT_FALSE(ReadWaveHeader(ref(truncated), f, dataBytes));
}

///////////////////////////////////////////////////////////////////
// options and devices

TEST(AudioOutput, OptionsAreClamped)
{
    const Audio::OutputOptions saved = Audio::GetOutputOptions();

    Audio::OutputOptions o;
    o.exclusive = true;
    o.bufferMs = 1;
    Audio::SetOutputOptions(o);
    EXPECT_TRUE(Audio::GetOutputOptions().exclusive);
    EXPECT_EQ(3, Audio::GetOutputOptions().bufferMs);

    o.bufferMs = 100000;
    Audio::SetOutputOptions(o);
    EXPECT_EQ(500, Audio::GetOutputOptions().bufferMs);

    Audio::SetOutputOptions(saved);
}

TEST(AudioOutput, ARefusedExclusiveDeviceIsToldOnce)
{
    const auto saved = Audio::GetExclusiveRefused();
    Audio::SetExclusiveRefused({});

    vector<string> told;
    Audio::SetExclusiveRefusedHandler([&told](const string& id, const string& name) { told.push_back(id + "|" + name); });

    EXPECT_FALSE(Audio::IsExclusiveRefused("device-a"));
    Audio::AddExclusiveRefused("device-a", "Device A");
    Audio::AddExclusiveRefused("device-a", "Device A");
    Audio::AddExclusiveRefused("", "no id");
    EXPECT_TRUE(Audio::IsExclusiveRefused("device-a"));
    EXPECT_FALSE(Audio::IsExclusiveRefused("device-b"));
    ASSERT_EQ(1u, told.size());
    EXPECT_EQ("device-a|Device A", told.front());

    // (of the settings: known already, not told again)
    Audio::SetExclusiveRefused({ "device-b" });
    EXPECT_FALSE(Audio::IsExclusiveRefused("device-a"));
    EXPECT_TRUE(Audio::IsExclusiveRefused("device-b"));
    Audio::AddExclusiveRefused("device-b", "Device B");
    EXPECT_EQ(1u, told.size());

    // without a handler it's still remembered
    Audio::SetExclusiveRefusedHandler(nullptr);
    Audio::AddExclusiveRefused("device-c", "Device C");
    EXPECT_TRUE(Audio::IsExclusiveRefused("device-c"));
    EXPECT_EQ(1u, told.size());

    Audio::SetExclusiveRefused(saved);
}

TEST(AudioOutput, PlaysOnTheDefaultDevice)
{
    if (Audio::ListDevices().empty())
    {
        GTEST_SKIP() << "no audio output device";
    }
    // 200 ms of silence, 44.1 kHz (most devices resample it in shared mode)
    Audio::WaveHeader hdr;
    hdr.init(44100, 16, 2);
    const size_t pcmBytes = 44100 / 5 * 4;
    hdr.update(static_cast<uint32_t>(pcmBytes));

    vector<uint8_t> wav = Bytes(&hdr, hdr.mySize());
    wav.resize(wav.size() + pcmBytes, 0);

    auto done = Audio::Play(wav.data(), wav.size(), "default");
    ASSERT_TRUE(done.valid());
    ASSERT_EQ(future_status::ready, done.wait_for(chrono::seconds(10)));
    EXPECT_EQ(0, done.get());
}
