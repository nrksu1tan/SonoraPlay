#include "Crossfeed.h"

#include <algorithm>
#include <cmath>

namespace Dsp
{
namespace Detail
{
    namespace
    {
        struct Preset
        {
            double cutoffHz;
            double feedDb;      // low-frequency level difference between near and far ear
        };

        // The presets of bs2b, the Bauer stereophonic-to-binaural DSP by Boris Mikhaylov
        // (MIT license, http://bs2b.sourceforge.net): Jan Meier, Chu Moy, and the bs2b
        // default. Only the parameters are borrowed: the compensation here is the exact
        // mono-preserving one (see Crossfeed.h) instead of bs2b's high-boost filter, which
        // tilts mono content by 1 to 2 dB.
        constexpr Preset Presets[] = {
            { 650.0, 9.5 },     // light
            { 700.0, 6.0 },     // medium
            { 700.0, 4.5 },     // strong
        };

        constexpr double SmoothingSeconds = 0.025;
        constexpr double SnapFeed = 1e-6;
        constexpr double SnapCutoff = 0.01;

        // near ear: 1 - g, far ear: g (at low frequencies); their ratio is the feed level
        double FeedGain(double feedDb) noexcept
        {
            return 1.0 / (1.0 + std::pow(10.0, feedDb / 20.0));
        }
    }

    bool Crossfeed::Configure(int sampleRate, int channels) noexcept
    {
        m_sampleRate = sampleRate;
        m_stereo = channels == 2;
        m_targetFeed = m_currentFeed = 0.0;
        m_targetCutoff = m_currentCutoff = Presets[1].cutoffHz;
        m_feedFrom = m_feedTo = 0.0;
        m_coefFrom = m_coefTo = Coefficient(m_currentCutoff);
        m_ramping = false;
        m_active = false;
        m_lowpass = 0.0;
        return true;
    }

    double Crossfeed::Coefficient(double cutoff) const noexcept
    {
        // one-pole low-pass (impulse invariant, like bs2b)
        return 1.0 - std::exp(-2.0 * Pi * cutoff / m_sampleRate);
    }

    void Crossfeed::SetTargets(const Settings& settings) noexcept
    {
        if (settings.crossfeedEnabled && m_stereo)
        {
            const Preset& preset = Presets[std::min(2, std::max(0, settings.crossfeedLevel))];
            m_targetFeed = FeedGain(preset.feedDb);
            m_targetCutoff = preset.cutoffHz;
        }
        else
        {
            m_targetFeed = 0.0;
        }
        UpdateActive();
    }

    void Crossfeed::Snap() noexcept
    {
        m_currentFeed = m_targetFeed;
        m_currentCutoff = m_targetCutoff;
        m_feedFrom = m_feedTo = m_currentFeed;
        m_coefFrom = m_coefTo = Coefficient(m_currentCutoff);
        m_ramping = false;
        UpdateActive();
    }

    void Crossfeed::Advance(size_t elapsedFrames) noexcept
    {
        bool changed = false;
        if (elapsedFrames > 0 && m_sampleRate > 0)
        {
            const double k = 1.0 - std::exp(-static_cast<double>(elapsedFrames) / (SmoothingSeconds * m_sampleRate));
            const auto glide = [k, &changed](double& current, double target, double snap) noexcept
            {
                if (current != target)
                {
                    current += (target - current) * k;
                    if (std::fabs(target - current) < snap)
                    {
                        current = target;
                    }
                    changed = true;
                }
            };
            glide(m_currentFeed, m_targetFeed, SnapFeed);
            glide(m_currentCutoff, m_targetCutoff, SnapCutoff);
        }
        if (changed)
        {
            m_feedTo = m_currentFeed;
            m_coefTo = Coefficient(m_currentCutoff);
            m_ramping = true;
        }
        UpdateActive();
    }

    void Crossfeed::UpdateActive() noexcept
    {
        m_active = m_stereo
            && (m_ramping || m_currentFeed != 0.0 || m_targetFeed != 0.0 || m_feedFrom != 0.0 || m_feedTo != 0.0);
    }

    void Crossfeed::Process(float* samples, size_t frames) noexcept
    {
        double lowpass = m_lowpass;
        if (m_ramping)
        {
            const double invFrames = 1.0 / static_cast<double>(frames);
            const double feedDelta = m_feedTo - m_feedFrom;
            const double coefDelta = m_coefTo - m_coefFrom;
            for (size_t n = 0; n < frames; ++n)
            {
                const double t = static_cast<double>(n + 1) * invFrames;
                const double feed = m_feedFrom + feedDelta * t;
                const double coef = m_coefFrom + coefDelta * t;
                float* frame = samples + 2 * n;
                const double left = static_cast<double>(frame[0]);
                const double right = static_cast<double>(frame[1]);
                lowpass += (right - left - lowpass) * coef;
                frame[0] = static_cast<float>(left + feed * lowpass);
                frame[1] = static_cast<float>(right - feed * lowpass);
            }
        }
        else
        {
            const double feed = m_feedTo;
            const double coef = m_coefTo;
            for (size_t n = 0; n < frames; ++n)
            {
                float* frame = samples + 2 * n;
                const double left = static_cast<double>(frame[0]);
                const double right = static_cast<double>(frame[1]);
                lowpass += (right - left - lowpass) * coef;
                frame[0] = static_cast<float>(left + feed * lowpass);
                frame[1] = static_cast<float>(right - feed * lowpass);
            }
        }

        m_lowpass = std::isfinite(lowpass) ? Flushed(lowpass) : 0.0;
        m_feedFrom = m_feedTo;
        m_coefFrom = m_coefTo;
        m_ramping = false;
        UpdateActive();
        if (!m_active)
        {
            m_lowpass = 0.0;
        }
    }
}
}
