#include <gtest/gtest.h>
#include <dsp/DspChain.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <string>
#include <utility>
#include <vector>

using namespace std;

namespace
{
    constexpr double TestPi = 3.14159265358979323846;
    constexpr float Ceiling = 0.8912509f;      // the leveler's limiter: -1 dBFS
    constexpr float CeilingTolerance = 1e-6f;
    const int TestRates[] = { 44100, 48000, 96000, 192000 };

    double BandCenter(int band)
    {
        return 1000.0 * pow(2.0, band - 5);
    }

    double Db(double ratio)
    {
        return 20.0 * log10(ratio);
    }

    // interleaved sine on the channels selected by the mask
    vector<float> Sine(int rate, int channels, double freq, double amplitude, double seconds, unsigned channelMask = ~0u)
    {
        const size_t frames = static_cast<size_t>(seconds * rate);
        vector<float> out(frames * channels);
        for (size_t n = 0; n < frames; ++n)
        {
            const float v = static_cast<float>(amplitude * sin(2.0 * TestPi * freq * static_cast<double>(n) / rate));
            for (int c = 0; c < channels; ++c)
            {
                out[n * channels + c] = (channelMask >> c) & 1u ? v : 0.f;
            }
        }
        return out;
    }

    // deterministic white noise in [-amplitude, amplitude]
    vector<float> Noise(int rate, int channels, double amplitude, double seconds, uint32_t seed = 12345)
    {
        const size_t count = static_cast<size_t>(seconds * rate) * channels;
        vector<float> out(count);
        for (auto& v : out)
        {
            seed = seed * 1664525u + 1013904223u;
            v = static_cast<float>(amplitude * (static_cast<double>(seed >> 8) / 8388608.0 - 1.0));
        }
        return out;
    }

    // feeds the chain the way the audio output does: Update() every 10 ms period,
    // Process() only while the chain is active
    void Feed(Dsp::Chain& chain, int rate, int channels, float* samples, size_t frames)
    {
        const size_t period = static_cast<size_t>(rate / 100);
        for (size_t pos = 0; pos < frames; pos += period)
        {
            chain.Update();
            if (chain.IsActive())
            {
                chain.Process(samples + pos * channels, min(period, frames - pos));
            }
        }
    }

    vector<float> Processed(Dsp::Chain& chain, int rate, int channels, vector<float> samples)
    {
        Feed(chain, rate, channels, samples.data(), samples.size() / channels);
        return samples;
    }

    double Rms(const vector<float>& samples, int channels, int channel, size_t firstFrame, size_t endFrame)
    {
        double sum = 0.0;
        for (size_t n = firstFrame; n < endFrame; ++n)
        {
            const double v = samples[n * channels + channel];
            sum += v * v;
        }
        return sqrt(sum / static_cast<double>(endFrame - firstFrame));
    }

    float MaxAbs(const vector<float>& samples, size_t first = 0)
    {
        float peak = 0.f;
        for (size_t i = first; i < samples.size(); ++i)
        {
            peak = max(peak, fabs(samples[i]));
        }
        return peak;
    }

    bool AllFinite(const vector<float>& samples)
    {
        return all_of(samples.begin(), samples.end(), [](float v) { return isfinite(v); });
    }

    // largest step between consecutive samples of a channel: a click shows up as a jump
    double MaxStep(const vector<float>& samples, int channels, int channel)
    {
        double step = 0.0;
        for (size_t n = 1; n < samples.size() / channels; ++n)
        {
            step = max(step, fabs(static_cast<double>(samples[n * channels + channel]) - samples[(n - 1) * channels + channel]));
        }
        return step;
    }

    // gain in dB of a sine through a fresh chain with the current settings,
    // measured over whole periods once the filters have settled
    double ToneGainDb(int rate, int channels, double freq, double amplitude = 0.25)
    {
        Dsp::Chain chain;
        chain.Configure(rate, channels);
        const auto in = Sine(rate, channels, freq, amplitude, 0.6);
        const auto out = Processed(chain, rate, channels, in);

        const size_t frames = in.size() / channels;
        const double periods = max(1.0, floor(0.3 * freq));
        const size_t window = static_cast<size_t>(periods * rate / freq + 0.5);
        return Db(Rms(out, channels, 0, frames - window, frames) / Rms(in, channels, 0, frames - window, frames));
    }

    class DspTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            Dsp::SetSettings(Dsp::Settings{});
        }

        void TearDown() override
        {
            Dsp::SetSettings(Dsp::Settings{});
        }

        static Dsp::Settings Everything()
        {
            Dsp::Settings settings;
            settings.eqEnabled = true;
            for (int band = 0; band < Dsp::EqBands; ++band)
            {
                settings.eqGainDb[band] = band % 2 ? 12.f : -12.f;
            }
            settings.eqGainDb[0] = 12.f;
            settings.preampDb = 12.f;
            settings.crossfeedEnabled = true;
            settings.crossfeedLevel = 2;
            settings.levelerEnabled = true;
            return settings;
        }
    };
}

TEST_F(DspTest, SettingsAreClampedAndVersioned)
{
    const auto before = Dsp::GetSettingsVersion();

    Dsp::Settings settings;
    settings.eqEnabled = true;
    settings.eqGainDb[0] = 40.f;
    settings.eqGainDb[1] = -40.f;
    settings.eqGainDb[2] = numeric_limits<float>::quiet_NaN();
    settings.eqGainDb[3] = numeric_limits<float>::infinity();
    settings.eqGainDb[4] = 3.5f;
    settings.preampDb = -100.f;
    settings.crossfeedLevel = 7;
    Dsp::SetSettings(settings);

    EXPECT_EQ(Dsp::GetSettingsVersion(), before + 1);
    const auto stored = Dsp::GetSettings();
    EXPECT_TRUE(stored.eqEnabled);
    EXPECT_EQ(stored.eqGainDb[0], 12.f);
    EXPECT_EQ(stored.eqGainDb[1], -12.f);
    EXPECT_EQ(stored.eqGainDb[2], 0.f);
    EXPECT_EQ(stored.eqGainDb[3], 12.f);
    EXPECT_EQ(stored.eqGainDb[4], 3.5f);
    EXPECT_EQ(stored.preampDb, -12.f);
    EXPECT_EQ(stored.crossfeedLevel, 2);

    settings.crossfeedLevel = -3;
    Dsp::SetSettings(settings);
    EXPECT_EQ(Dsp::GetSettingsVersion(), before + 2);
    EXPECT_EQ(Dsp::GetSettings().crossfeedLevel, 0);
}

TEST_F(DspTest, InactiveChainIsBitExact)
{
    // all kinds of values, NaN and denormals included: an inactive chain must not touch any
    auto samples = Noise(48000, 2, 1.0, 0.5);
    samples[10] = numeric_limits<float>::quiet_NaN();
    samples[11] = numeric_limits<float>::infinity();
    samples[12] = numeric_limits<float>::denorm_min();
    samples[13] = 1e30f;
    samples[14] = -0.f;

    const auto check = [&samples](int channels, const char* what)
    {
        SCOPED_TRACE(what);
        Dsp::Chain chain;
        chain.Configure(48000, channels);
        chain.Update();
        EXPECT_FALSE(chain.IsActive());

        auto copy = samples;
        // even if called anyway
        chain.Process(copy.data(), copy.size() / channels);
        EXPECT_EQ(memcmp(copy.data(), samples.data(), samples.size() * sizeof(float)), 0);

        copy = samples;
        Feed(chain, 48000, channels, copy.data(), copy.size() / channels);
        EXPECT_EQ(memcmp(copy.data(), samples.data(), samples.size() * sizeof(float)), 0);
    };

    check(2, "defaults");

    Dsp::Settings settings;
    settings.eqEnabled = true;     // flat
    Dsp::SetSettings(settings);
    check(2, "flat equalizer");

    settings.preampDb = 6.f;        // nothing to make up for: the headroom cancels it
    Dsp::SetSettings(settings);
    check(2, "flat equalizer, positive preamp");

    settings = Dsp::Settings{};
    settings.eqGainDb[3] = 6.f;     // equalizer off
    settings.crossfeedLevel = 2;    // crossfeed off
    Dsp::SetSettings(settings);
    check(2, "gains set, everything off");

    settings = Dsp::Settings{};
    settings.crossfeedEnabled = true;
    Dsp::SetSettings(settings);
    check(1, "crossfeed on a mono stream");
}

TEST_F(DspTest, UnconfiguredChainIsInactive)
{
    Dsp::SetSettings(Everything());
    for (const auto& format : { make_pair(0, 2), make_pair(48000, 0), make_pair(1000, 2), make_pair(48000, 1000) })
    {
        Dsp::Chain chain;
        chain.Configure(format.first, format.second);
        chain.Update();
        EXPECT_FALSE(chain.IsActive());
        float samples[4] = { 0.5f, -0.5f, 0.25f, -0.25f };
        chain.Process(samples, 2);
        chain.Reset();
        EXPECT_EQ(samples[0], 0.5f);
    }

    Dsp::Chain chain;
    chain.Update();
    chain.Reset();
    EXPECT_FALSE(chain.IsActive());
    chain.Configure(48000, 2);
    EXPECT_TRUE(chain.IsActive());
    chain.Process(nullptr, 100);
    float sample[2] = { 0.5f, 0.5f };
    chain.Process(sample, 0);
    EXPECT_EQ(sample[0], 0.5f);
}

TEST_F(DspTest, EqualizerBandsBoostTheirCenter)
{
    for (const int rate : TestRates)
    {
        for (int band = 0; band < Dsp::EqBands; ++band)
        {
            const double center = BandCenter(band);
            ASSERT_LE(2.2 * center, rate);
            const double farAway = center <= 500.0 ? center * 32.0 : center / 32.0;

            Dsp::Settings settings;
            settings.eqEnabled = true;
            settings.eqGainDb[band] = 6.f;
            Dsp::SetSettings(settings);

            SCOPED_TRACE("rate " + to_string(rate) + ", band " + to_string(band));
            const double atCenter = ToneGainDb(rate, 1, center);
            const double far = ToneGainDb(rate, 1, farAway);
            EXPECT_NEAR(atCenter - far, 6.0, 0.5);
            // the automatic headroom takes the boost off everything, the center stays at 0 dB
            EXPECT_NEAR(far, -6.0, 0.5);
            EXPECT_LE(atCenter, 0.0);
            EXPECT_GT(atCenter, -0.3);
        }
    }
}

TEST_F(DspTest, EqualizerBandsCutTheirCenter)
{
    for (const int rate : { 44100, 96000 })
    {
        for (int band = 0; band < Dsp::EqBands; ++band)
        {
            const double center = BandCenter(band);
            const double farAway = center <= 500.0 ? center * 32.0 : center / 32.0;

            Dsp::Settings settings;
            settings.eqEnabled = true;
            settings.eqGainDb[band] = -6.f;
            Dsp::SetSettings(settings);

            SCOPED_TRACE("rate " + to_string(rate) + ", band " + to_string(band));
            EXPECT_NEAR(ToneGainDb(rate, 2, center), -6.0, 0.3);
            // cuts need no headroom
            EXPECT_NEAR(ToneGainDb(rate, 2, farAway), 0.0, 0.3);
        }
    }
}

TEST_F(DspTest, EqualizerSkipsBandsNearNyquist)
{
    Dsp::Settings settings;
    settings.eqEnabled = true;
    settings.eqGainDb[9] = 12.f;    // 16 kHz: too close to Nyquist at 32 kHz
    Dsp::SetSettings(settings);

    Dsp::Chain chain;
    chain.Configure(32000, 2);
    chain.Update();
    EXPECT_FALSE(chain.IsActive());

    chain.Configure(44100, 2);
    EXPECT_TRUE(chain.IsActive());
}

TEST_F(DspTest, PreampAndGainsCombine)
{
    Dsp::Settings settings;
    settings.eqEnabled = true;
    settings.preampDb = -6.f;
    Dsp::SetSettings(settings);
    EXPECT_NEAR(ToneGainDb(48000, 2, 1000.0), -6.0, 0.05);

    // a boost within the preamp's reduction needs no further headroom
    settings.eqGainDb[5] = 4.f;
    Dsp::SetSettings(settings);
    EXPECT_NEAR(ToneGainDb(48000, 2, 1000.0), -2.0, 0.1);
    EXPECT_NEAR(ToneGainDb(48000, 2, 31.25), -6.0, 0.1);
}

TEST_F(DspTest, HeadroomPreventsClipping)
{
    const double freqs[] = { 20.0, 31.25, 45.0, 90.0, 177.0, 1000.0, 1414.0, 3000.0, 8000.0, 11300.0, 16000.0, 19000.0 };

    Dsp::Settings allUp;
    allUp.eqEnabled = true;
    for (auto& gain : allUp.eqGainDb)
    {
        gain = 12.f;
    }
    allUp.preampDb = 12.f;

    Dsp::Settings zigzag = allUp;
    for (int band = 0; band < Dsp::EqBands; band += 2)
    {
        zigzag.eqGainDb[band] = -12.f;
    }

    Dsp::Settings oneBand;
    oneBand.eqEnabled = true;
    oneBand.eqGainDb[2] = 12.f;

    for (const auto& settings : { allUp, zigzag, oneBand })
    {
        Dsp::SetSettings(settings);
        for (const int rate : { 44100, 48000, 96000 })
        {
            for (const double freq : freqs)
            {
                SCOPED_TRACE("rate " + to_string(rate) + ", " + to_string(freq) + " Hz");
                Dsp::Chain chain;
                chain.Configure(rate, 2);
                const auto out = Processed(chain, rate, 2, Sine(rate, 2, freq, 1.0, 0.4));
                EXPECT_TRUE(AllFinite(out));
                // once the filters have settled
                EXPECT_LE(MaxAbs(out, static_cast<size_t>(0.2 * rate) * 2), 1.0f);
            }
        }
    }

    // and the headroom isn't larger than needed: with all bands up, the loudest tone is near 0 dB
    Dsp::SetSettings(allUp);
    double loudest = -100.0;
    for (const double freq : freqs)
    {
        loudest = max(loudest, ToneGainDb(48000, 1, freq));
    }
    EXPECT_LE(loudest, 0.0);
    EXPECT_GT(loudest, -1.0);
}

TEST_F(DspTest, CrossfeedKeepsMonoUnchanged)
{
    for (const int rate : TestRates)
    {
        for (int level = 0; level <= 2; ++level)
        {
            Dsp::Settings settings;
            settings.crossfeedEnabled = true;
            settings.crossfeedLevel = level;
            Dsp::SetSettings(settings);

            for (const double freq : { 60.0, 300.0, 1000.0, 5000.0, 15000.0 })
            {
                SCOPED_TRACE("rate " + to_string(rate) + ", level " + to_string(level) + ", " + to_string(freq) + " Hz");
                Dsp::Chain chain;
                chain.Configure(rate, 2);
                EXPECT_TRUE(chain.IsActive());
                const auto in = Sine(rate, 2, freq, 0.5, 0.3);
                const auto out = Processed(chain, rate, 2, in);
                const size_t frames = in.size() / 2;
                for (int c = 0; c < 2; ++c)
                {
                    EXPECT_NEAR(Db(Rms(out, 2, c, frames / 2, frames) / Rms(in, 2, c, frames / 2, frames)), 0.0, 0.5);
                }
            }
        }
    }
}

TEST_F(DspTest, CrossfeedNarrowsHardPannedSound)
{
    for (const int rate : TestRates)
    {
        double previousFarDb = -100.0;
        for (int level = 0; level <= 2; ++level)
        {
            Dsp::Settings settings;
            settings.crossfeedEnabled = true;
            settings.crossfeedLevel = level;
            Dsp::SetSettings(settings);
            SCOPED_TRACE("rate " + to_string(rate) + ", level " + to_string(level));

            // left only, low frequency: the right ear gets some of it
            {
                Dsp::Chain chain;
                chain.Configure(rate, 2);
                const auto in = Sine(rate, 2, 300.0, 0.5, 0.5, 1u);
                const auto out = Processed(chain, rate, 2, in);
                const size_t frames = in.size() / 2;
                const double inLeft = Rms(in, 2, 0, frames / 2, frames);
                const double nearDb = Db(Rms(out, 2, 0, frames / 2, frames) / inLeft);
                const double farDb = Db(Rms(out, 2, 1, frames / 2, frames) / inLeft);
                EXPECT_LT(nearDb - farDb, 12.0);
                EXPECT_GT(nearDb - farDb, 3.0);
                EXPECT_GT(farDb, previousFarDb);    // stronger levels feed more
                previousFarDb = farDb;

                // the sum of both ears (mono compatibility) is unchanged
                double sumIn = 0.0;
                double sumOut = 0.0;
                for (size_t n = frames / 2; n < frames; ++n)
                {
                    const double i = static_cast<double>(in[2 * n]) + in[2 * n + 1];
                    const double o = static_cast<double>(out[2 * n]) + out[2 * n + 1];
                    sumIn += i * i;
                    sumOut += o * o;
                }
                EXPECT_NEAR(10.0 * log10(sumOut / sumIn), 0.0, 0.1);
            }

            // left only, high frequency: barely crosses over (the head shadows it)
            {
                Dsp::Chain chain;
                chain.Configure(rate, 2);
                const auto in = Sine(rate, 2, 10000.0, 0.5, 0.3, 1u);
                const auto out = Processed(chain, rate, 2, in);
                const size_t frames = in.size() / 2;
                const double nearDb = Db(Rms(out, 2, 0, frames / 2, frames) / Rms(in, 2, 0, frames / 2, frames));
                const double farDb = Db(Rms(out, 2, 1, frames / 2, frames) / Rms(in, 2, 0, frames / 2, frames));
                EXPECT_NEAR(nearDb, 0.0, 0.5);
                EXPECT_LT(farDb, -20.0);
            }
        }
    }
}

TEST_F(DspTest, LevelerMovesTowardTheTarget)
{
    // a stereo 1 kHz sine of amplitude A measures about 20 * log10(A) LUFS
    struct Case
    {
        double amplitude;
        double expectedGainDb;
    };
    const Case cases[] = {
        { 0.01, 12.0 },             // -40 LUFS: +22 dB wanted, limited to +12
        { 0.05, -18.0 - Db(0.05) }, // -26 LUFS: +8 dB
        { 0.8, -12.0 },             // -2 LUFS: -16 dB wanted, limited to -12
    };

    Dsp::Settings settings;
    settings.levelerEnabled = true;
    Dsp::SetSettings(settings);

    for (const int channels : { 1, 2 })
    {
        for (const auto& test : cases)
        {
            SCOPED_TRACE("channels " + to_string(channels) + ", amplitude " + to_string(test.amplitude));
            const int rate = 48000;
            Dsp::Chain chain;
            chain.Configure(rate, channels);
            const auto in = Sine(rate, channels, 1000.0, test.amplitude, 8.0);
            const auto out = Processed(chain, rate, channels, in);
            const size_t frames = in.size() / channels;
            const double gain = Db(Rms(out, channels, 0, frames - rate, frames) / Rms(in, channels, 0, frames - rate, frames));
            EXPECT_NEAR(gain, test.expectedGainDb, 0.5);
            EXPECT_LE(MaxAbs(out), Ceiling + CeilingTolerance);
        }
    }
}

TEST_F(DspTest, LimiterHoldsTheCeiling)
{
    Dsp::Settings settings;
    settings.levelerEnabled = true;
    Dsp::SetSettings(settings);

    for (const int rate : TestRates)
    {
        for (const int channels : { 1, 2 })
        {
            SCOPED_TRACE("rate " + to_string(rate) + ", channels " + to_string(channels));

            // a quiet tone (raised by +12 dB) with full-scale bursts
            auto in = Sine(rate, channels, 440.0, 0.02, 6.0);
            const auto burst = Sine(rate, channels, 3000.0, 1.0, 0.005);
            for (size_t at = static_cast<size_t>(rate) / 3; at + burst.size() / channels < in.size() / channels; at += rate / 2)
            {
                copy(burst.begin(), burst.end(), in.begin() + at * channels);
            }
            {
                Dsp::Chain chain;
                chain.Configure(rate, channels);
                const auto out = Processed(chain, rate, channels, in);
                EXPECT_TRUE(AllFinite(out));
                EXPECT_LE(MaxAbs(out), Ceiling + CeilingTolerance);
                // the bursts still come through near the ceiling
                EXPECT_GT(MaxAbs(out), 0.5f);
            }

            // full-scale noise, and beyond
            {
                Dsp::Chain chain;
                chain.Configure(rate, channels);
                const auto out = Processed(chain, rate, channels, Noise(rate, channels, 2.0, 2.0));
                EXPECT_TRUE(AllFinite(out));
                EXPECT_LE(MaxAbs(out), Ceiling + CeilingTolerance);
            }
        }
    }
}

TEST_F(DspTest, SurvivesNanAndInfinity)
{
    Dsp::SetSettings(Everything());

    for (const int channels : { 1, 2 })
    {
        const int rate = 48000;
        Dsp::Chain chain;
        chain.Configure(rate, channels);

        auto garbage = Sine(rate, channels, 100.0, 0.5, 1.0);
        const float specials[] = {
            numeric_limits<float>::quiet_NaN(), -numeric_limits<float>::quiet_NaN(),
            numeric_limits<float>::infinity(), -numeric_limits<float>::infinity(),
            numeric_limits<float>::max(), -numeric_limits<float>::max(),
            1e30f, -1e30f, numeric_limits<float>::denorm_min(), numeric_limits<float>::min(),
        };
        for (size_t i = 0; i < garbage.size(); i += 7)
        {
            garbage[i] = specials[(i / 7) % size(specials)];
        }
        // a stretch of pure garbage, then silence (denormal territory), then music again
        for (size_t i = garbage.size() / 2; i < garbage.size() / 2 + 4800; ++i)
        {
            garbage[i] = specials[i % size(specials)];
        }
        const auto out = Processed(chain, rate, channels, garbage);
        EXPECT_TRUE(AllFinite(out));
        EXPECT_LE(MaxAbs(out), Ceiling + CeilingTolerance);

        const auto silence = Processed(chain, rate, channels, vector<float>(rate * channels * 3, 0.f));
        EXPECT_TRUE(AllFinite(silence));

        const auto in = Sine(rate, channels, 1000.0, 0.25, 2.0);
        const auto after = Processed(chain, rate, channels, in);
        EXPECT_TRUE(AllFinite(after));
        EXPECT_GT(Rms(after, channels, 0, rate, 2 * rate), 0.01);
        EXPECT_LE(MaxAbs(after), Ceiling + CeilingTolerance);
    }
}

TEST_F(DspTest, AllRatesAndChannelLayouts)
{
    Dsp::SetSettings(Everything());
    for (const int rate : { 8000, 22050, 32000, 44100, 48000, 88200, 96000, 176400, 192000, 384000 })
    {
        for (const int channels : { 1, 2, 6 })
        {
            SCOPED_TRACE("rate " + to_string(rate) + ", channels " + to_string(channels));
            Dsp::Chain chain;
            chain.Configure(rate, channels);
            EXPECT_TRUE(chain.IsActive());
            const auto out = Processed(chain, rate, channels, Noise(rate, channels, 0.5, 1.0));
            EXPECT_TRUE(AllFinite(out));
            EXPECT_LE(MaxAbs(out), Ceiling + CeilingTolerance);
            EXPECT_GT(MaxAbs(out), 0.01f);
        }
    }
}

TEST_F(DspTest, SettingChangesAreSmooth)
{
    const int rate = 48000;
    const double amplitude = 0.5;
    // the largest step of the clean sine; a click would be a much larger jump
    const double sineStep = amplitude * 2.0 * TestPi * 100.0 / rate;

    const auto runWithChange = [&](const Dsp::Settings& before, const Dsp::Settings& after, unsigned channelMask,
        double secondsBefore = 0.25, double secondsAfter = 0.75)
    {
        Dsp::SetSettings(before);
        Dsp::Chain chain;
        chain.Configure(rate, 2);
        auto samples = Sine(rate, 2, 100.0, amplitude, secondsBefore + secondsAfter, channelMask);
        const size_t frames = samples.size() / 2;
        const size_t change = static_cast<size_t>(secondsBefore * rate);
        Feed(chain, rate, 2, samples.data(), change);
        Dsp::SetSettings(after);
        Feed(chain, rate, 2, samples.data() + change * 2, frames - change);
        return samples;
    };

    Dsp::Settings off;
    Dsp::Settings eqOn;
    eqOn.eqEnabled = true;
    eqOn.eqGainDb[1] = 12.f;    // 62.5 Hz: the 100 Hz tone gets louder, the headroom lowers everything
    eqOn.eqGainDb[5] = 12.f;
    Dsp::Settings crossfeedOn;
    crossfeedOn.crossfeedEnabled = true;
    crossfeedOn.crossfeedLevel = 2;
    Dsp::Settings levelerOn;
    levelerOn.levelerEnabled = true;

    {
        SCOPED_TRACE("equalizer on");
        const auto out = runWithChange(off, eqOn, 3u);
        EXPECT_LT(MaxStep(out, 2, 0), 1.5 * sineStep);
    }
    {
        SCOPED_TRACE("equalizer off");
        const auto out = runWithChange(eqOn, off, 3u);
        EXPECT_LT(MaxStep(out, 2, 0), 1.5 * sineStep);
    }
    {
        SCOPED_TRACE("crossfeed on, hard-panned sound");
        const auto out = runWithChange(off, crossfeedOn, 1u);
        EXPECT_LT(MaxStep(out, 2, 0), 1.5 * sineStep);
        EXPECT_LT(MaxStep(out, 2, 1), 1.5 * sineStep);
    }
    {
        SCOPED_TRACE("leveler on");
        const auto out = runWithChange(off, levelerOn, 3u);
        EXPECT_LT(MaxStep(out, 2, 0), 1.5 * sineStep);
    }
    {
        SCOPED_TRACE("leveler off");
        // once it has settled at about -12 dB: glides back up (4 dB/s), then fades the limiter out
        const auto out = runWithChange(levelerOn, off, 3u, 3.0, 4.0);
        EXPECT_LT(MaxStep(out, 2, 0), 1.5 * sineStep);
    }
}

TEST_F(DspTest, ChainGoesInactiveAfterDisable)
{
    const int rate = 48000;
    Dsp::SetSettings(Everything());
    Dsp::Chain chain;
    chain.Configure(rate, 2);
    EXPECT_TRUE(chain.IsActive());

    auto music = Sine(rate, 2, 440.0, 0.3, 3.0);
    Feed(chain, rate, 2, music.data(), music.size() / 2);

    Dsp::SetSettings(Dsp::Settings{});
    // the gains glide back (the leveler up to 3 s), then the chain bows out
    music = Sine(rate, 2, 440.0, 0.3, 5.0);
    Feed(chain, rate, 2, music.data(), music.size() / 2);
    chain.Update();
    EXPECT_FALSE(chain.IsActive());

    // and comes back
    Dsp::Settings settings;
    settings.crossfeedEnabled = true;
    Dsp::SetSettings(settings);
    chain.Update();
    EXPECT_TRUE(chain.IsActive());
}

TEST_F(DspTest, ResetKeepsWorking)
{
    const int rate = 44100;
    Dsp::SetSettings(Everything());
    Dsp::Chain chain;
    chain.Configure(rate, 2);
    const auto first = Processed(chain, rate, 2, Sine(rate, 2, 440.0, 0.3, 6.0));
    chain.Reset();
    EXPECT_TRUE(chain.IsActive());
    const auto second = Processed(chain, rate, 2, Sine(rate, 2, 440.0, 0.3, 2.0));
    EXPECT_TRUE(AllFinite(second));
    // the leveler keeps its estimate across a pause: the level doesn't jump
    const size_t frames = second.size() / 2;
    const size_t firstFrames = first.size() / 2;
    EXPECT_NEAR(Db(Rms(second, 2, 0, frames / 2, frames) / Rms(first, 2, 0, firstFrames - frames / 2, firstFrames)), 0.0, 1.0);

    // reconfiguring for another format works too
    chain.Configure(96000, 1);
    const auto mono = Processed(chain, 96000, 1, Sine(96000, 1, 440.0, 0.3, 1.0));
    EXPECT_TRUE(AllFinite(mono));
    EXPECT_GT(Rms(mono, 1, 0, 48000, 96000), 0.01);
}

TEST_F(DspTest, TheResponseForADisplayIsTheSound)
{
    Dsp::Settings settings;
    settings.eqEnabled = true;
    const float gains[Dsp::EqBands] = { 6.f, 4.f, 2.f, 0.f, -1.f, -1.f, 0.f, 2.f, 4.f, 5.f };
    copy(begin(gains), end(gains), begin(settings.eqGainDb));
    settings.preampDb = -2.f;
    Dsp::SetSettings(settings);

    const double freqs[] = { 31.25, 45.0, 125.0, 700.0, 1000.0, 3000.0, 8000.0, 16000.0 };
    double response[size(freqs)]{};

    for (const int rate : { 44100, 48000, 96000 })
    {
        const double level = Dsp::EqResponse(settings, freqs, response, size(freqs), rate);

        // lowered automatically: by more than the preamp, since the bands go up to 6 dB
        EXPECT_LT(level, -2.0);
        EXPECT_GT(level, -9.0);

        for (size_t i = 0; i < size(freqs); ++i)
        {
            SCOPED_TRACE("rate " + to_string(rate) + ", " + to_string(freqs[i]) + " Hz");
            EXPECT_NEAR(ToneGainDb(rate, 1, freqs[i]), response[i] + level, 0.3);
            // nothing above full scale
            EXPECT_LE(response[i] + level, 0.0);
        }
    }
}

TEST_F(DspTest, TheResponseForADisplayOfSimpleSettings)
{
    // flat: nothing
    Dsp::Settings settings;
    const double center[] = { 31.25, 1000.0, 16000.0 };
    double response[3] = { 1.0, 1.0, 1.0 };
    EXPECT_DOUBLE_EQ(Dsp::EqResponse(settings, center, response, 3), 0.0);
    EXPECT_DOUBLE_EQ(response[0], 0.0);
    EXPECT_DOUBLE_EQ(response[1], 0.0);
    EXPECT_DOUBLE_EQ(response[2], 0.0);

    // one band: its gain at its center, everything lowered by it (also while the equalizer is off: it's shown as on)
    settings.eqGainDb[5] = 6.f;
    const double level = Dsp::EqResponse(settings, center, response, 3);
    EXPECT_NEAR(response[1], 6.0, 0.01);
    EXPECT_NEAR(response[0], 0.0, 0.1);
    EXPECT_NEAR(level, -6.0, 0.05);

    // a cut needs no headroom, the preamp alone is the level
    settings.eqGainDb[5] = -6.f;
    settings.preampDb = -3.f;
    EXPECT_NEAR(Dsp::EqResponse(settings, center, response, 3), -3.0, 1e-9);
    EXPECT_NEAR(response[1], -6.0, 0.01);

    // a preamp above 0 is taken back as far as it would clip
    settings.preampDb = 6.f;
    EXPECT_NEAR(Dsp::EqResponse(settings, nullptr, nullptr, 0), 0.0, 0.05);

    // values out of range, no buffers, a bad rate: no harm
    settings.eqGainDb[0] = 1000.f;
    settings.eqGainDb[1] = numeric_limits<float>::quiet_NaN();
    EXPECT_TRUE(isfinite(Dsp::EqResponse(settings, center, response, 3)));
    EXPECT_NEAR(response[0], 12.0, 0.5);
    EXPECT_DOUBLE_EQ(Dsp::EqResponse(settings, center, response, 3, 0), 0.0);
    EXPECT_DOUBLE_EQ(response[0], 0.0);
}
