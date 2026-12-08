#include "Equalizer.h"

#include <algorithm>
#include <cmath>

namespace Dsp
{
namespace Detail
{
    namespace
    {
        // Peaking sections for all ten bands, including the outer ones (rather than shelves):
        // - a slider then sets exactly the gain at its labeled frequency, which is what a
        //   graphic equalizer promises;
        // - a 31 Hz low shelf would also boost everything below it down to DC (infrasonic
        //   rumble that only eats headroom and drives excursion), and a 16 kHz high shelf
        //   would boost up to Nyquist, where codec noise lives; the peaking bands roll back
        //   to 0 dB about an octave beyond the outermost centers;
        // - adjacent octave-wide peaking bands at the same gain sum to a nearly flat plateau.
        constexpr double BandwidthOctaves = 1.0;

        // bands closer to Nyquist than this would be cramped by the bilinear transform
        constexpr double MinRateToCenter = 2.2;

        // settings glide exponentially with this time constant (no zipper noise)
        constexpr double SmoothingSeconds = 0.025;
        constexpr double SnapDb = 1e-3;

        // the combined response is checked on a 1/48 octave grid from 20 Hz to 20 kHz
        // (plus the band centers); the margin covers the error between the grid points
        constexpr double GridLowHz = 20.0;
        constexpr double GridHighHz = 20000.0;
        constexpr double GridStepsPerOctave = 48.0;
        constexpr double HeadroomMarginDb = 0.01;

        // coefficients glide in steps of this many frames
        constexpr size_t SubBlock = 32;
    }

    double Equalizer::BandFrequency(int band) noexcept
    {
        // 31.25, 62.5, 125, ... 16000 Hz
        return 1000.0 * std::pow(2.0, band - 5);
    }

    bool Equalizer::Configure(int sampleRate, int channels) noexcept
    {
        try
        {
            m_state.assign(static_cast<size_t>(channels) * EqBands, BiquadState{});
        }
        catch (...)
        {
            return false;
        }
        m_sampleRate = sampleRate;
        m_channels = channels;

        for (int band = 0; band < EqBands; ++band)
        {
            m_usable[band] = sampleRate >= MinRateToCenter * BandFrequency(band);
            m_targetDb[band] = m_currentDb[band] = 0.0;
            m_fromDb[band] = m_toDb[band] = 0.0;
            m_from[band] = m_to[band] = BiquadCoefs{};
        }
        m_targetPreampDb = m_currentPreampDb = 0.0;
        m_gainFrom = m_gainTo = 1.0;
        m_ramping = false;
        m_active = false;

        m_gridSize = 0;
        const auto addToGrid = [this](double freq) noexcept
        {
            if (m_gridSize < MaxGrid)
            {
                const double s = std::sin(Pi * freq / m_sampleRate);
                m_gridPhi[m_gridSize] = s * s;
                ++m_gridSize;
            }
        };
        const double top = std::min(GridHighHz, 0.49 * sampleRate);
        for (int i = 0;; ++i)
        {
            const double freq = GridLowHz * std::pow(2.0, i / GridStepsPerOctave);
            if (freq > top)
            {
                break;
            }
            addToGrid(freq);
        }
        for (int band = 0; band < EqBands; ++band)
        {
            if (m_usable[band])
            {
                // a single band peaks exactly at its center
                addToGrid(BandFrequency(band));
            }
        }
        return true;
    }

    void Equalizer::SetTargets(const Settings& settings) noexcept
    {
        for (int band = 0; band < EqBands; ++band)
        {
            m_targetDb[band] = settings.eqEnabled && m_usable[band] ? static_cast<double>(settings.eqGainDb[band]) : 0.0;
        }
        m_targetPreampDb = settings.eqEnabled ? static_cast<double>(settings.preampDb) : 0.0;
        UpdateActive();
    }

    void Equalizer::Snap() noexcept
    {
        for (int band = 0; band < EqBands; ++band)
        {
            m_currentDb[band] = m_targetDb[band];
        }
        m_currentPreampDb = m_targetPreampDb;
        UpdateFilters();
        for (int band = 0; band < EqBands; ++band)
        {
            m_from[band] = m_to[band];
            m_fromDb[band] = m_toDb[band];
        }
        m_gainFrom = m_gainTo;
        m_ramping = false;
        UpdateActive();
    }

    void Equalizer::Advance(size_t elapsedFrames) noexcept
    {
        bool changed = false;
        if (elapsedFrames > 0 && m_sampleRate > 0)
        {
            const double k = 1.0 - std::exp(-static_cast<double>(elapsedFrames) / (SmoothingSeconds * m_sampleRate));
            const auto glide = [k, &changed](double& current, double target) noexcept
            {
                if (current != target)
                {
                    current += (target - current) * k;
                    if (std::fabs(target - current) < SnapDb)
                    {
                        current = target;
                    }
                    changed = true;
                }
            };
            for (int band = 0; band < EqBands; ++band)
            {
                glide(m_currentDb[band], m_targetDb[band]);
            }
            glide(m_currentPreampDb, m_targetPreampDb);
        }
        if (changed)
        {
            UpdateFilters();
            m_ramping = true;
        }
        UpdateActive();
    }

    void Equalizer::UpdateFilters() noexcept
    {
        bool anyBand = false;
        for (int band = 0; band < EqBands; ++band)
        {
            if (m_usable[band])
            {
                const double db = m_currentDb[band];
                m_toDb[band] = db;
                // at 0 dB this is an exact identity (b == a), and it glides smoothly into
                // and out of the boosted/cut shapes
                m_to[band] = Peaking(m_sampleRate, BandFrequency(band), db, BandwidthOctaves);
                anyBand = anyBand || db != 0.0;
            }
            else
            {
                m_toDb[band] = 0.0;
                m_to[band] = BiquadCoefs{};
            }
        }

        // Automatic headroom: the preamp may make up for cuts, but the peak of the combined
        // response never exceeds 0 dB, so a full-scale tone can't clip at any frequency.
        // A static gain is transparent (no dynamics, no latency), unlike a limiter.
        double totalDb = m_currentPreampDb;
        const double excessDb = (anyBand ? PeakResponseDb() : 0.0) + m_currentPreampDb;
        if (excessDb > 0.0)
        {
            totalDb -= excessDb + (anyBand ? HeadroomMarginDb : 0.0);
        }
        m_gainTo = totalDb == 0.0 ? 1.0 : DbToGain(totalDb);
    }

    double Equalizer::PeakResponseDb() const noexcept
    {
        double peak = 0.0;
        for (int i = 0; i < m_gridSize; ++i)
        {
            double power = 1.0;
            for (int band = 0; band < EqBands; ++band)
            {
                if (m_toDb[band] != 0.0)
                {
                    power *= MagnitudeSquared(m_to[band], m_gridPhi[i]);
                }
            }
            peak = std::max(peak, power);
        }
        return peak > 0.0 ? 10.0 * std::log10(peak) : -300.0;
    }

    void Equalizer::UpdateActive() noexcept
    {
        bool active = m_ramping || m_gainFrom != 1.0 || m_gainTo != 1.0 || m_currentPreampDb != m_targetPreampDb;
        for (int band = 0; band < EqBands && !active; ++band)
        {
            active = m_usable[band]
                && (m_currentDb[band] != 0.0 || m_targetDb[band] != 0.0 || m_fromDb[band] != 0.0 || m_toDb[band] != 0.0);
        }
        m_active = active;
    }

    void Equalizer::Process(float* samples, size_t frames) noexcept
    {
        const size_t channels = static_cast<size_t>(m_channels);

        // bands at 0 dB for the whole block are skipped; their (identity) state restarts from zero
        int live[EqBands];
        int liveCount = 0;
        for (int band = 0; band < EqBands; ++band)
        {
            if (m_usable[band] && (m_fromDb[band] != 0.0 || m_toDb[band] != 0.0))
            {
                live[liveCount++] = band;
            }
            else
            {
                for (size_t c = 0; c < channels; ++c)
                {
                    m_state[c * EqBands + band].Clear();
                }
            }
        }

        const bool ramp = m_ramping;
        const double invFrames = 1.0 / static_cast<double>(frames);
        const double gainFrom = m_gainFrom;
        const double gainDelta = m_gainTo - m_gainFrom;

        BiquadCoefs coefs[EqBands];
        if (!ramp)
        {
            for (int l = 0; l < liveCount; ++l)
            {
                coefs[live[l]] = m_to[live[l]];
            }
        }

        double block[SubBlock];
        for (size_t start = 0; start < frames; start += SubBlock)
        {
            const size_t count = std::min(SubBlock, frames - start);
            if (ramp)
            {
                const double t = static_cast<double>(start + count) * invFrames;
                for (int l = 0; l < liveCount; ++l)
                {
                    const int band = live[l];
                    coefs[band] = Lerp(m_from[band], m_to[band], t);
                }
            }

            for (size_t c = 0; c < channels; ++c)
            {
                float* p = samples + start * channels + c;
                if (ramp)
                {
                    for (size_t i = 0; i < count; ++i)
                    {
                        const double gain = gainFrom + gainDelta * (static_cast<double>(start + i + 1) * invFrames);
                        block[i] = static_cast<double>(p[i * channels]) * gain;
                    }
                }
                else
                {
                    const double gain = m_gainTo;
                    for (size_t i = 0; i < count; ++i)
                    {
                        block[i] = static_cast<double>(p[i * channels]) * gain;
                    }
                }

                for (int l = 0; l < liveCount; ++l)
                {
                    const int band = live[l];
                    const BiquadCoefs k = coefs[band];
                    BiquadState s = m_state[c * EqBands + band];
                    for (size_t i = 0; i < count; ++i)
                    {
                        block[i] = Tick(k, s, block[i]);
                    }
                    m_state[c * EqBands + band] = s;
                }

                for (size_t i = 0; i < count; ++i)
                {
                    p[i * channels] = static_cast<float>(block[i]);
                }
            }
        }

        // the glide of this block is done
        for (int band = 0; band < EqBands; ++band)
        {
            m_from[band] = m_to[band];
            m_fromDb[band] = m_toDb[band];
        }
        m_gainFrom = m_gainTo;
        m_ramping = false;

        for (auto& state : m_state)
        {
            if (!state.Sanitize())
            {
                state.Clear();
            }
        }
        UpdateActive();
    }

    double Equalizer::ResponseDb(double frequencyHz) const noexcept
    {
        if (m_sampleRate <= 0 || !(frequencyHz > 0.0))
        {
            return 0.0;
        }
        const double s = std::sin(Pi * std::min(frequencyHz, 0.499 * m_sampleRate) / m_sampleRate);
        const double phi = s * s;
        double power = 1.0;

        for (int band = 0; band < EqBands; ++band)
        {
            if (m_toDb[band] != 0.0)
            {
                power *= MagnitudeSquared(m_to[band], phi);
            }
        }
        return power > 0.0 ? 10.0 * std::log10(power) : -300.0;
    }

    double Equalizer::LevelDb() const noexcept
    {
        return m_gainTo > 0.0 ? 20.0 * std::log10(m_gainTo) : -300.0;
    }

    void Equalizer::ClearState() noexcept
    {
        for (auto& state : m_state)
        {
            state.Clear();
        }
    }
}
}

namespace Dsp
{
    double EqResponse(const Settings& settings, const double* frequenciesHz, double* responseDb, size_t count, int sampleRate) noexcept
    {
        // (the same filters as the ones which play: the display can't differ from the sound)
        Settings shown = settings;
        shown.eqEnabled = true;

        const auto clamp = [](float db) noexcept
        {
            return std::isnan(db) ? 0.f : std::min(12.f, std::max(-12.f, db));
        };
        for (float& gain : shown.eqGainDb)
        {
            gain = clamp(gain);
        }
        shown.preampDb = clamp(shown.preampDb);

        Detail::Equalizer equalizer;

        if (sampleRate <= 0 || !equalizer.Configure(sampleRate, 1))
        {
            for (size_t i = 0; responseDb && i < count; ++i)
            {
                responseDb[i] = 0.0;
            }
            return 0.0;
        }
        equalizer.SetTargets(shown);
        equalizer.Snap();

        for (size_t i = 0; frequenciesHz && responseDb && i < count; ++i)
        {
            responseDb[i] = equalizer.ResponseDb(frequenciesHz[i]);
        }
        return equalizer.LevelDb();
    }
}
