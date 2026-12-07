#include <gtest/gtest.h>
#include "PcmTools.h"
#include <cmath>
#include <vector>

using namespace std;
using namespace PcmTools;

TEST(PcmTools, ConcealContinuesBackwardsAndFadesOut)
{
    const vector<int16_t> last = { 100, -100, 200, -200, 300, -300, 400, -400 };   // 4 stereo frames
    vector<int16_t> out(8 * 2, 1234);

    ConcealFrame(last.data(), 4, 2, out.data(), 8);

    // starts next to the last played frame, fades to silence, then stays silent
    EXPECT_NEAR(out[0], 400 * 0.75, 1);
    EXPECT_NEAR(out[1], -400 * 0.75, 1);
    EXPECT_EQ(0, out[3 * 2]);
    for (size_t i = 4 * 2; i < out.size(); ++i)
    {
        EXPECT_EQ(0, out[i]);
    }
}

TEST(PcmTools, ConcealWithoutHistoryIsSilence)
{
    vector<int16_t> out(16, 1234);
    ConcealFrame(nullptr, 0, 2, out.data(), 8);

    for (auto s : out)
    {
        EXPECT_EQ(0, s);
    }
}

TEST(PcmTools, FadeInStartsQuietAndEndsUntouched)
{
    vector<int16_t> samples(20, 10000);
    FadeIn(samples.data(), 10, 2, 4);

    EXPECT_LT(samples[0], 10000 / 4);
    EXPECT_LT(samples[0], samples[2]);
    EXPECT_EQ(10000, samples[4 * 2]);
    EXPECT_EQ(10000, samples[19]);
}

TEST(PcmTools, DropAndInsertFrame)
{
    vector<int16_t> samples = { 0, 0, 10, -10, 20, -20, 30, -30, 40, -40, 0, 0 };   // 5 frames + room for 1

    size_t frames = DropFrame(samples.data(), 5, 2, 2);
    ASSERT_EQ(4u, frames);
    EXPECT_EQ(0, samples[0]);
    EXPECT_EQ(10, samples[2]);
    EXPECT_EQ(25, samples[4]);      // frames 2 and 3 merged
    EXPECT_EQ(-25, samples[5]);
    EXPECT_EQ(40, samples[6]);

    frames = InsertFrame(samples.data(), frames, 2, 1);
    ASSERT_EQ(5u, frames);
    EXPECT_EQ(10, samples[2]);
    EXPECT_EQ(17, samples[4]);      // between 10 and 25
    EXPECT_EQ(25, samples[6]);
    EXPECT_EQ(40, samples[8]);
}

namespace
{
    // simulates an hour of playback where the sender's clock runs `ppm` faster than the sound card's
    struct DriftResult
    {
        double  finalDeviationMs;
        int     corrections;
    };

    DriftResult SimulateDrift(double ppm, double jitterMs)
    {
        constexpr double rate = 44100.;
        constexpr double packetFrames = 352.;
        const double packetMs = packetFrames * 1000. / rate;

        DriftCorrector drift;
        double level = 300.;
        int corrections = 0;
        unsigned noise = 1;

        for (double t = 0.; t < 3600. * 1000.; t += packetMs)
        {
            level += packetMs * ppm * 1e-6;

            noise = noise * 1103515245u + 12345u;
            const double jitter = jitterMs * ((noise >> 16) % 1000 / 500. - 1.);

            const int action = drift.Update(level + jitter, packetFrames, rate);

            if (action != 0)
            {
                // a dropped frame shortens the buffered audio by one frame, an inserted one lengthens it
                level += action * 1000. / rate;
                ++corrections;
            }
        }
        return { level - 300., corrections };
    }
}

TEST(PcmTools, DriftCorrectorLeavesAStableBufferAlone)
{
    const auto result = SimulateDrift(0., 5.);
    EXPECT_EQ(0, result.corrections);
}

TEST(PcmTools, DriftCorrectorCompensatesAFastSender)
{
    // uncorrected, 100 ppm would add 360 ms in an hour
    const auto result = SimulateDrift(100., 5.);
    EXPECT_LT(fabs(result.finalDeviationMs), DriftCorrector::StartMs + 5.);
    EXPECT_GT(result.corrections, 0);
}

TEST(PcmTools, DriftCorrectorCompensatesASlowSender)
{
    const auto result = SimulateDrift(-150., 5.);
    EXPECT_LT(fabs(result.finalDeviationMs), DriftCorrector::StartMs + 5.);
}

TEST(PcmTools, DriftCorrectorStartsOverAfterAJump)
{
    DriftCorrector drift;

    for (int i = 0; i < 2000; ++i)
    {
        drift.Update(300., 352., 44100.);
    }
    // a network outage, not drift: no correction storm
    int corrections = 0;

    for (int i = 0; i < 2000; ++i)
    {
        corrections += drift.Update(50., 352., 44100.) != 0;
    }
    EXPECT_LT(corrections, 10);
}
