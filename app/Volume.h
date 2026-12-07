#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

//
// The sender's volume, as AirPlay tells it ("Volume" in the settings): -30000 (-30 dB) .. 0 (0 dB), -144000: muted.
// The slider shows it as a level 0..1, SetVolume takes it as a linear factor.
//
namespace Volume
{
    constexpr int64_t Minimum = -30000;
    constexpr int64_t Maximum = 0;
    constexpr int64_t Muted = -144000;

    // the slider's level: 0 (muted or -30 dB) .. 1 (0 dB)
    inline double LevelFromVolume(int64_t volume) noexcept
    {
        if (volume <= Muted)
        {
            return 0.;
        }
        return std::clamp((static_cast<double>(volume) - Minimum) / static_cast<double>(Maximum - Minimum), 0., 1.);
    }

    // the level of the slider as a volume of AirPlay
    inline int64_t VolumeFromLevel(double level) noexcept
    {
        const double clamped = std::isfinite(level) ? std::clamp(level, 0., 1.) : 0.;
        return static_cast<int64_t>(std::llround(Minimum + clamped * static_cast<double>(Maximum - Minimum)));
    }

    // the linear factor of a volume (0 dB: 1)
    inline double LinearFromVolume(int64_t volume) noexcept
    {
        return std::pow(10.0, static_cast<double>(volume) * 0.00005);
    }
}
