#pragma once

#include "DspFilters.h"
#include <dsp/DspChain.h>

#include <cstddef>

namespace Dsp
{
namespace Detail
{
    // Headphone crossfeed in the spirit of Bauer's stereophonic-to-binaural circuit:
    // each ear also gets the other channel, low-passed (the one-pole low-pass also
    // supplies a ~0.2 ms low-frequency delay, about the interaural time difference),
    // minus the same low-pass of its own channel as compensation:
    //
    //     L' = L + g * LP(R - L)        R' = R - g * LP(R - L)
    //
    // so L' + R' == L + R: mono content passes exactly unchanged in level and tone, and
    // only the difference (side) signal is narrowed, below the cutoff, by up to (1 - 2g).
    // For a hard-panned sound, the far ear gets the "feed level" less than the near ear
    // at low frequencies, and the amplitude sum of both ears stays flat.
    class Crossfeed
    {
    public:
        bool Configure(int sampleRate, int channels) noexcept;

        void SetTargets(const Settings& settings) noexcept;
        void Snap() noexcept;
        void Advance(size_t elapsedFrames) noexcept;

        bool IsActive() const noexcept
        {
            return m_active;
        }

        void Process(float* samples, size_t frames) noexcept;

        void ClearState() noexcept
        {
            m_lowpass = 0.0;
        }

    private:
        double Coefficient(double cutoff) const noexcept;
        void UpdateActive() noexcept;

        int m_sampleRate{ 0 };
        bool m_stereo{ false };

        double m_targetFeed{ 0.0 };     // g
        double m_currentFeed{ 0.0 };
        double m_targetCutoff{ 700.0 };
        double m_currentCutoff{ 700.0 };

        double m_feedFrom{ 0.0 };
        double m_feedTo{ 0.0 };
        double m_coefFrom{ 0.0 };
        double m_coefTo{ 0.0 };
        bool m_ramping{ false };
        bool m_active{ false };

        double m_lowpass{ 0.0 };        // LP(R - L)
    };
}
}
