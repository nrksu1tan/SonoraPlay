#pragma once

#include "DspFilters.h"
#include <dsp/DspChain.h>

#include <array>
#include <cstddef>
#include <vector>

namespace Dsp
{
namespace Detail
{
    // 10-band graphic equalizer: RBJ peaking sections, one octave wide, centered on
    // 31.25 Hz * 2^n, with a preamp and an automatic headroom that keeps the peak of the
    // combined response (preamp included) at or below 0 dB.
    class Equalizer
    {
    public:
        static double BandFrequency(int band) noexcept;

        // resets everything; may allocate
        bool Configure(int sampleRate, int channels) noexcept;

        void SetTargets(const Settings& settings) noexcept;

        // jumps to the targets (no smoothing), for a new stream
        void Snap() noexcept;

        // glides toward the targets by the given time and recomputes the coefficients
        void Advance(size_t elapsedFrames) noexcept;

        bool IsActive() const noexcept
        {
            return m_active;
        }

        void Process(float* samples, size_t frames) noexcept;

        void ClearState() noexcept;

        // for a display, after Snap(): the gain of the bands at a frequency, and the level applied to everything
        // (preamp and automatic headroom), both in dB
        double ResponseDb(double frequencyHz) const noexcept;
        double LevelDb() const noexcept;

    private:
        void UpdateFilters() noexcept;
        double PeakResponseDb() const noexcept;
        void UpdateActive() noexcept;

        static constexpr int MaxGrid = 512;

        int m_sampleRate{ 0 };
        int m_channels{ 0 };
        bool m_usable[EqBands]{};

        double m_targetDb[EqBands]{};
        double m_currentDb[EqBands]{};
        double m_targetPreampDb{ 0.0 };
        double m_currentPreampDb{ 0.0 };

        // Process() glides from "from" to "to" over its block
        BiquadCoefs m_from[EqBands];
        BiquadCoefs m_to[EqBands];
        double m_fromDb[EqBands]{};
        double m_toDb[EqBands]{};
        double m_gainFrom{ 1.0 };   // preamp and headroom, linear
        double m_gainTo{ 1.0 };
        bool m_ramping{ false };
        bool m_active{ false };

        std::vector<BiquadState> m_state;   // [channel * EqBands + band]

        // frequencies (as sin^2(w / 2)) where the combined response is checked for headroom
        int m_gridSize{ 0 };
        std::array<double, MaxGrid> m_gridPhi{};
    };
}
}
