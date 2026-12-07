#include "Leveler.h"

#include <algorithm>
#include <cmath>

namespace Dsp
{
namespace Detail
{
    namespace
    {
        constexpr double TargetLufs = -18.0;
        constexpr double MaxGainDb = 12.0;

        constexpr double BlockSeconds = 0.1;
        constexpr double SilenceGateLufs = -70.0;   // BS.1770's absolute gate: such blocks aren't measured
        constexpr double HoldGateLufs = -50.0;      // short-term loudness below this holds the estimate (pauses, fade-outs)
        constexpr int WarmupBlocks = 10;            // 1 s of sound before the first estimate

        // time constants of the program loudness estimate (from the 3 s short-term loudness)
        constexpr double RiseSeconds = 3.0;         // louder: follow soon, so it isn't too loud for long
        constexpr double FallSeconds = 20.0;        // quieter: follow slowly, so quiet passages stay quiet
        constexpr double FastFallSeconds = 4.0;     // much quieter for a while: another program
        constexpr double FarBelowLu = 10.0;
        constexpr int FarBelowHoldBlocks = 50;      // much quieter: hold 5 s first (fade-outs, breaks)
        constexpr double FastFallDoneLu = 2.0;

        // the momentary loudness (400 ms) far above the estimate: a much louder program
        // started, catch up within a second instead of blasting it
        constexpr int MomentaryBlocks = 4;
        constexpr double FarAboveLu = 8.0;
        constexpr double CatchUpSeconds = 0.4;

        // the gain glides at most this fast (linearly within each block)
        constexpr double SlewDownDbPerSecond = 20.0;
        constexpr double SlewUpDbPerSecond = 4.0;
        constexpr double FadeSeconds = 0.01;

        double Lufs(double meanSquare) noexcept
        {
            return meanSquare > 1e-30 ? -0.691 + 10.0 * std::log10(meanSquare) : -300.0;
        }

        double Coefficient(double timeConstant) noexcept
        {
            return 1.0 - std::exp(-BlockSeconds / timeConstant);
        }
    }

    bool Leveler::Configure(int sampleRate, int channels) noexcept
    {
        try
        {
            m_kState.assign(static_cast<size_t>(channels) * 2, BiquadState{});
        }
        catch (...)
        {
            return false;
        }
        if (!m_limiter.Configure(sampleRate, channels))
        {
            return false;
        }

        m_channels = channels;
        // BS.1770 weighs each front channel by 1; a mono stream counts as dual mono,
        // so it ends up as loud as the same content in stereo
        m_channelWeight = channels == 1 ? 2.0 : 1.0;
        KWeighting(sampleRate, m_shelf, m_highPass);

        m_blockLength = std::max<size_t>(1, static_cast<size_t>(std::lround(BlockSeconds * sampleRate)));
        m_riseCoef = Coefficient(RiseSeconds);
        m_fallCoef = Coefficient(FallSeconds);
        m_fastFallCoef = Coefficient(FastFallSeconds);
        m_catchUpCoef = Coefficient(CatchUpSeconds);
        m_slewDownDb = SlewDownDbPerSecond * BlockSeconds;
        m_slewUpDb = SlewUpDbPerSecond * BlockSeconds;
        m_fadeStep = 1.0 / (FadeSeconds * sampleRate);

        Restart();
        m_mix = m_mixTarget = 0.0;
        m_enabled = false;
        m_active = false;
        return true;
    }

    void Leveler::Restart() noexcept
    {
        ClearState();
        m_history.fill(0.0);
        m_historyCount = 0;
        m_historyPos = 0;
        m_haveEstimate = false;
        m_warmupBlocks = 0;
        m_heldBlocks = 0;
        m_fallingFast = false;
        m_estimateLufs = TargetLufs;
        m_gainDb = 0.0;
        m_gain = m_gainTarget = 1.0;
        m_gainStep = 0.0;
    }

    void Leveler::ClearState() noexcept
    {
        for (auto& state : m_kState)
        {
            state.Clear();
        }
        m_blockPos = 0;
        m_blockEnergy = 0.0;
        m_limiter.Reset();
    }

    void Leveler::SetEnabled(bool enabled) noexcept
    {
        m_enabled = enabled;
        if (enabled)
        {
            if (!m_active)
            {
                // a fresh measurement, faded in from the direct path
                Restart();
                m_mix = 0.0;
                m_active = true;
            }
            m_mixTarget = 1.0;
        }
        // when switched off, EndOfBlock() glides the gain back to 0 dB, then the limiter fades out
    }

    void Leveler::Snap() noexcept
    {
        if (m_enabled)
        {
            m_active = true;
            m_mix = m_mixTarget = 1.0;
        }
        else
        {
            m_gainDb = 0.0;
            m_gain = m_gainTarget = 1.0;
            m_gainStep = 0.0;
            m_mix = m_mixTarget = 0.0;
            m_active = false;
        }
    }

    void Leveler::Process(float* samples, size_t frames) noexcept
    {
        const size_t channels = static_cast<size_t>(m_channels);
        double frame[MaxChannels];
        double direct[MaxChannels];

        if (!m_enabled && m_gainDb == 0.0 && m_gainStep == 0.0)
        {
            m_mixTarget = 0.0;
        }

        for (size_t n = 0; n < frames; ++n)
        {
            float* s = samples + n * channels;

            m_gain += m_gainStep;
            double energy = 0.0;
            for (size_t c = 0; c < channels; ++c)
            {
                const double x = static_cast<double>(s[c]);
                BiquadState* k = &m_kState[c * 2];
                const double y = Tick(m_highPass, k[1], Tick(m_shelf, k[0], x));
                energy += y * y;
                frame[c] = x * m_gain;
            }
            m_blockEnergy += energy;
            if (++m_blockPos >= m_blockLength)
            {
                EndOfBlock();
            }

            if (m_mix >= 1.0 && m_mixTarget >= 1.0)
            {
                m_limiter.ProcessFrame(frame);
                for (size_t c = 0; c < channels; ++c)
                {
                    s[c] = static_cast<float>(frame[c]);
                }
            }
            else
            {
                for (size_t c = 0; c < channels; ++c)
                {
                    direct[c] = frame[c];
                }
                m_limiter.ProcessFrame(frame);
                m_mix = m_mixTarget > m_mix ? std::min(1.0, m_mix + m_fadeStep) : std::max(0.0, m_mix - m_fadeStep);
                const double w = m_mix * m_mix * (3.0 - 2.0 * m_mix);
                for (size_t c = 0; c < channels; ++c)
                {
                    s[c] = static_cast<float>(direct[c] + (frame[c] - direct[c]) * w);
                }
            }
        }

        for (auto& state : m_kState)
        {
            if (!state.Sanitize())
            {
                state.Clear();
            }
        }
        if (!std::isfinite(m_blockEnergy))
        {
            m_blockEnergy = 0.0;
        }

        if (!m_enabled && m_mix <= 0.0 && m_mixTarget <= 0.0)
        {
            m_active = false;
        }
    }

    void Leveler::EndOfBlock() noexcept
    {
        m_gain = m_gainTarget;

        const double meanSquare = m_blockEnergy * m_channelWeight / static_cast<double>(m_blockLength);
        m_blockEnergy = 0.0;
        m_blockPos = 0;

        // silent blocks aren't measured: the estimate holds through pauses
        if (Lufs(meanSquare) > SilenceGateLufs)
        {
            m_history[m_historyPos] = meanSquare;
            m_historyPos = (m_historyPos + 1) % ShortTermBlocks;
            m_historyCount = std::min(m_historyCount + 1, ShortTermBlocks);

            double sum = 0.0;
            double momentarySum = 0.0;
            for (int i = 0; i < m_historyCount; ++i)
            {
                // newest first
                const double block = m_history[(m_historyPos + ShortTermBlocks - 1 - i) % ShortTermBlocks];
                sum += block;
                if (i < MomentaryBlocks)
                {
                    momentarySum += block;
                }
            }
            const double shortTerm = Lufs(sum / m_historyCount);
            const double momentary = Lufs(momentarySum / std::min(m_historyCount, MomentaryBlocks));

            if (shortTerm > HoldGateLufs)
            {
                if (!m_haveEstimate)
                {
                    if (++m_warmupBlocks >= WarmupBlocks)
                    {
                        m_estimateLufs = shortTerm;
                        m_haveEstimate = true;
                    }
                }
                else
                {
                    const double delta = shortTerm - m_estimateLufs;
                    if (delta > 0.0)
                    {
                        m_estimateLufs += delta * m_riseCoef;
                        m_heldBlocks = 0;
                        m_fallingFast = false;
                    }
                    else if (m_fallingFast)
                    {
                        // a quieter program was detected: follow it until close
                        m_estimateLufs += delta * m_fastFallCoef;
                        m_fallingFast = delta < -FastFallDoneLu;
                    }
                    else if (delta > -FarBelowLu)
                    {
                        m_estimateLufs += delta * m_fallCoef;
                        m_heldBlocks = 0;
                    }
                    else if (m_heldBlocks < FarBelowHoldBlocks)
                    {
                        // much quieter: a fade-out or a break, unless it lasts
                        ++m_heldBlocks;
                    }
                    else
                    {
                        m_estimateLufs += delta * m_fastFallCoef;
                        m_heldBlocks = 0;
                        m_fallingFast = true;
                    }
                }
            }
            if (m_haveEstimate && momentary - m_estimateLufs > FarAboveLu)
            {
                m_estimateLufs += (momentary - m_estimateLufs) * m_catchUpCoef;
                m_heldBlocks = 0;
                m_fallingFast = false;
            }
        }

        double targetDb = 0.0;
        if (m_enabled && m_haveEstimate)
        {
            targetDb = std::min(MaxGainDb, std::max(-MaxGainDb, TargetLufs - m_estimateLufs));
        }
        if (targetDb < m_gainDb)
        {
            m_gainDb = std::max(targetDb, m_gainDb - m_slewDownDb);
        }
        else if (targetDb > m_gainDb)
        {
            m_gainDb = std::min(targetDb, m_gainDb + m_slewUpDb);
        }
        m_gainTarget = m_gainDb == 0.0 ? 1.0 : DbToGain(m_gainDb);
        m_gainStep = (m_gainTarget - m_gain) / static_cast<double>(m_blockLength);

        // switched off: fade the limiter out once the gain is back at exactly 0 dB
        if (!m_enabled && m_gainDb == 0.0 && m_gainStep == 0.0)
        {
            m_mixTarget = 0.0;
        }
    }
}
}
