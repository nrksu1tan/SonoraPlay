#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace Dsp
{
namespace Detail
{
    // Look-ahead peak limiter, stereo-linked. Its output never exceeds the ceiling:
    // - the gain each frame requires (ceiling / peak) goes through a moving minimum over
    //   the look-ahead window, then a release smoother that may only fall instantly,
    // - then a moving average over the same window, so the gain glides down over the
    //   look-ahead time instead of jumping,
    // - and is applied to the input delayed by (window - 1) frames: every gain averaged
    //   in is <= the gain that delayed frame requires, hence so is their mean.
    class PeakLimiter
    {
    public:
        static constexpr double Ceiling = 0.89125093813374556;    // -1 dBFS

        // may allocate
        bool Configure(int sampleRate, int channels) noexcept;

        // empties the delay line, back to unity gain
        void Reset() noexcept;

        // in: the current frame; out: the frame from Latency() frames ago, limited
        void ProcessFrame(double* frame) noexcept;

        size_t Latency() const noexcept
        {
            return m_length - 1;
        }

    private:
        size_t m_channels{ 0 };
        size_t m_length{ 1 };       // look-ahead window, in frames
        double m_invLength{ 1.0 };
        double m_release{ 1.0 };    // per-frame release coefficient

        std::vector<double> m_delay;    // [slot * channels + channel]
        std::vector<double> m_window;   // smoothed gains of the last m_length frames
        double m_windowSum{ 1.0 };
        size_t m_pos{ 0 };
        double m_envelope{ 1.0 };

        // monotonic queue for the moving minimum of the required gain
        std::vector<uint64_t> m_minTime;
        std::vector<double> m_minGain;
        size_t m_minHead{ 0 };
        size_t m_minCount{ 0 };
        uint64_t m_time{ 0 };
    };

    inline void PeakLimiter::ProcessFrame(double* frame) noexcept
    {
        double peak = 0.0;
        for (size_t c = 0; c < m_channels; ++c)
        {
            peak = std::max(peak, std::fabs(frame[c]));
        }
        const double required = peak > Ceiling ? Ceiling / peak : 1.0;

        // moving minimum over [now - length + 1, now]
        const size_t capacity = m_minTime.size();
        while (m_minCount > 0)
        {
            const size_t back = (m_minHead + m_minCount - 1) % capacity;
            if (m_minGain[back] < required)
            {
                break;
            }
            --m_minCount;
        }
        const size_t slot = (m_minHead + m_minCount) % capacity;
        m_minTime[slot] = m_time;
        m_minGain[slot] = required;
        ++m_minCount;
        if (m_minTime[m_minHead] + m_length <= m_time)
        {
            m_minHead = (m_minHead + 1) % capacity;
            --m_minCount;
        }
        const double hold = m_minGain[m_minHead];

        // falls at once, recovers smoothly; never above hold
        m_envelope = hold < m_envelope ? hold : m_envelope + (hold - m_envelope) * m_release;

        // moving average over the look-ahead window
        m_windowSum += m_envelope - m_window[m_pos];
        m_window[m_pos] = m_envelope;
        const double gain = m_windowSum * m_invLength;

        // delay line: store the current frame, then read the one (length - 1) frames old
        // (with a window of 1 frame, that's the same slot)
        double* current = &m_delay[m_pos * m_channels];
        for (size_t c = 0; c < m_channels; ++c)
        {
            current[c] = frame[c];
        }
        const size_t readPos = m_pos + 1 == m_length ? 0 : m_pos + 1;
        const double* delayed = &m_delay[readPos * m_channels];
        for (size_t c = 0; c < m_channels; ++c)
        {
            // the clamp only catches rounding errors
            frame[c] = std::min(Ceiling, std::max(-Ceiling, delayed[c] * gain));
        }

        if (++m_pos == m_length)
        {
            m_pos = 0;
            // the running sum is re-added from scratch once per window, so it can't drift
            double sum = 0.0;
            for (const double g : m_window)
            {
                sum += g;
            }
            m_windowSum = sum;
        }
        ++m_time;
    }
}
}
