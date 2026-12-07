#pragma once

#include "DspFilters.h"
#include "PeakLimiter.h"

#include <array>
#include <cstddef>
#include <vector>

namespace Dsp
{
namespace Detail
{
    // Leveler ("normalize"): brings loud and quiet programs toward a common loudness.
    // - measures ITU-R BS.1770 loudness (K-weighted mean square, 100 ms blocks, 3 s short-term),
    // - follows the program loudness slowly (a few seconds when it gets louder, ~20 s when it
    //   gets quieter), holding through silence and fade-outs, so it doesn't pump within a song;
    //   a much louder or (for a while) much quieter program is caught up with faster,
    // - applies the gain toward -18 LUFS (+-12 dB at most, gliding down at most 20 dB/s and
    //   up at most 4 dB/s),
    // - followed by a look-ahead peak limiter at -1 dBFS.
    // Switching on or off fades over 10 ms between the direct path and the limiter's
    // (delayed) path; switching off first glides the gain back to 0 dB.
    class Leveler
    {
    public:
        // resets everything, including the loudness estimate; may allocate
        bool Configure(int sampleRate, int channels) noexcept;

        void SetEnabled(bool enabled) noexcept;

        // completes any fade at once (new stream, or after Reset)
        void Snap() noexcept;

        // forgets the filter states and the limiter's delay line, but keeps the loudness
        // estimate and the gain, so the level doesn't jump after a pause
        void ClearState() noexcept;

        bool IsActive() const noexcept
        {
            return m_active;
        }

        void Process(float* samples, size_t frames) noexcept;

    private:
        static constexpr int ShortTermBlocks = 30;

        void Restart() noexcept;
        void EndOfBlock() noexcept;

        int m_channels{ 0 };
        double m_channelWeight{ 1.0 };

        BiquadCoefs m_shelf;
        BiquadCoefs m_highPass;
        std::vector<BiquadState> m_kState;     // [channel * 2 + stage]

        // measurement
        size_t m_blockLength{ 1 };
        size_t m_blockPos{ 0 };
        double m_blockEnergy{ 0.0 };
        std::array<double, ShortTermBlocks> m_history{};
        int m_historyCount{ 0 };
        int m_historyPos{ 0 };
        bool m_haveEstimate{ false };
        int m_warmupBlocks{ 0 };
        double m_estimateLufs{ 0.0 };
        int m_heldBlocks{ 0 };
        bool m_fallingFast{ false };
        double m_riseCoef{ 0.0 };
        double m_fallCoef{ 0.0 };
        double m_fastFallCoef{ 0.0 };
        double m_catchUpCoef{ 0.0 };
        double m_slewDownDb{ 0.0 };
        double m_slewUpDb{ 0.0 };

        // gain, gliding linearly over each block
        double m_gainDb{ 0.0 };
        double m_gain{ 1.0 };
        double m_gainTarget{ 1.0 };
        double m_gainStep{ 0.0 };

        // fade between the direct path (0) and the limiter (1)
        double m_mix{ 0.0 };
        double m_mixTarget{ 0.0 };
        double m_fadeStep{ 1.0 };

        bool m_enabled{ false };
        bool m_active{ false };

        PeakLimiter m_limiter;
    };
}
}
