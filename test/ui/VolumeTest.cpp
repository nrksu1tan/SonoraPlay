#include <gtest/gtest.h>

#include "Volume.h"

#include <limits>

TEST(Volume, LevelOfTheLimits)
{
    EXPECT_DOUBLE_EQ(Volume::LevelFromVolume(0), 1.);
    EXPECT_DOUBLE_EQ(Volume::LevelFromVolume(-30000), 0.);
    EXPECT_DOUBLE_EQ(Volume::LevelFromVolume(-15000), 0.5);
}

TEST(Volume, MutedIsZero)
{
    EXPECT_DOUBLE_EQ(Volume::LevelFromVolume(Volume::Muted), 0.);
    EXPECT_DOUBLE_EQ(Volume::LevelFromVolume(Volume::Muted - 1), 0.);
}

TEST(Volume, OutOfRangeIsClamped)
{
    EXPECT_DOUBLE_EQ(Volume::LevelFromVolume(5000), 1.);
    EXPECT_DOUBLE_EQ(Volume::LevelFromVolume(-60000), 0.);
    EXPECT_EQ(Volume::VolumeFromLevel(-0.5), -30000);
    EXPECT_EQ(Volume::VolumeFromLevel(2.), 0);
}

TEST(Volume, NotANumberIsTheMinimum)
{
    EXPECT_EQ(Volume::VolumeFromLevel(std::numeric_limits<double>::quiet_NaN()), -30000);
    EXPECT_EQ(Volume::VolumeFromLevel(std::numeric_limits<double>::infinity()), -30000);
}

TEST(Volume, RoundTripForEveryPercent)
{
    for (int percent = 0; percent <= 100; ++percent)
    {
        const double level = percent / 100.;
        EXPECT_NEAR(Volume::LevelFromVolume(Volume::VolumeFromLevel(level)), level, 1e-4) << percent;
    }
}

TEST(Volume, LinearFactor)
{
    EXPECT_DOUBLE_EQ(Volume::LinearFromVolume(0), 1.);
    EXPECT_NEAR(Volume::LinearFromVolume(-30000), 0.0316227766, 1e-9);      // -30 dB
    EXPECT_GT(Volume::LinearFromVolume(Volume::Muted), 0.);
    EXPECT_LT(Volume::LinearFromVolume(Volume::Muted), 1e-6);
}

TEST(Volume, LinearGrowsWithTheLevel)
{
    double previous = -1.;

    for (int percent = 0; percent <= 100; percent += 5)
    {
        const double linear = Volume::LinearFromVolume(Volume::VolumeFromLevel(percent / 100.));
        EXPECT_GT(linear, previous) << percent;
        previous = linear;
    }
}
