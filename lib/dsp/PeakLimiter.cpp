#include "PeakLimiter.h"

namespace Dsp
{
namespace Detail
{
    namespace
    {
        // 1.5 ms: smooth enough to avoid audible distortion on transients, short enough
        // to be irrelevant for AirPlay's synchronization
        constexpr double LookaheadSeconds = 0.0015;
        constexpr double ReleaseSeconds = 0.1;
    }

    bool PeakLimiter::Configure(int sampleRate, int channels) noexcept
    {
        const size_t length = std::max<size_t>(1, static_cast<size_t>(std::lround(LookaheadSeconds * sampleRate)));
        try
        {
            m_delay.assign(length * static_cast<size_t>(channels), 0.0);
            m_window.assign(length, 1.0);
            m_minTime.assign(length + 1, 0);
            m_minGain.assign(length + 1, 1.0);
        }
        catch (...)
        {
            return false;
        }
        m_channels = static_cast<size_t>(channels);
        m_length = length;
        m_invLength = 1.0 / static_cast<double>(length);
        m_release = 1.0 - std::exp(-1.0 / (ReleaseSeconds * sampleRate));
        Reset();
        return true;
    }

    void PeakLimiter::Reset() noexcept
    {
        std::fill(m_delay.begin(), m_delay.end(), 0.0);
        std::fill(m_window.begin(), m_window.end(), 1.0);
        m_windowSum = static_cast<double>(m_length);
        m_pos = 0;
        m_envelope = 1.0;
        m_minHead = 0;
        m_minCount = 0;
        m_time = 0;
    }
}
}
