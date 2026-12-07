#include <dsp/DspChain.h>

#include "Crossfeed.h"
#include "DspFilters.h"
#include "Equalizer.h"
#include "Leveler.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

namespace Dsp
{
    namespace
    {
        constexpr float MaxGainDb = 12.f;
        constexpr int MinSampleRate = 8000;
        constexpr int MaxSampleRate = 768000;

        // anything louder than +24 dBFS is garbage: clamped before it reaches a filter
        constexpr float SampleLimit = 16.f;

        std::mutex g_settingsMutex;
        Settings g_settings;
        std::atomic<uint64_t> g_settingsVersion{ 0 };

        float ClampDb(float db) noexcept
        {
            if (std::isnan(db))
            {
                return 0.f;
            }
            return std::min(MaxGainDb, std::max(-MaxGainDb, db));
        }

        Settings Clamped(const Settings& settings) noexcept
        {
            Settings result = settings;
            for (float& gain : result.eqGainDb)
            {
                gain = ClampDb(gain);
            }
            result.preampDb = ClampDb(result.preampDb);
            result.crossfeedLevel = std::min(2, std::max(0, result.crossfeedLevel));
            return result;
        }

        // NaN and infinity become silence, absurd values are clamped,
        // so nothing non-finite ever reaches a filter state
        void Sanitize(float* samples, size_t count) noexcept
        {
            for (size_t i = 0; i < count; ++i)
            {
                const float v = samples[i];
                if (!(v >= -SampleLimit && v <= SampleLimit))
                {
                    samples[i] = !std::isfinite(v) ? 0.f : v > 0.f ? SampleLimit : -SampleLimit;
                }
            }
        }
    }

    void SetSettings(const Settings& settings)
    {
        const Settings clamped = Clamped(settings);
        std::lock_guard<std::mutex> lock(g_settingsMutex);
        g_settings = clamped;
        g_settingsVersion.fetch_add(1, std::memory_order_release);
    }

    Settings GetSettings()
    {
        std::lock_guard<std::mutex> lock(g_settingsMutex);
        return g_settings;
    }

    uint64_t GetSettingsVersion() noexcept
    {
        return g_settingsVersion.load(std::memory_order_acquire);
    }

    struct Chain::Impl
    {
        int sampleRate{ 0 };
        int channels{ 0 };
        bool configured{ false };

        bool haveSettings{ false };
        uint64_t settingsVersion{ 0 };
        Settings settings;

        // frames processed since the last Update(): the time the smoothing advances by
        size_t framesSinceUpdate{ 0 };

        Detail::Equalizer equalizer;
        Detail::Crossfeed crossfeed;
        Detail::Leveler leveler;

        // takes a snapshot of the process-wide settings if they changed; on the audio
        // thread (wait == false) it never blocks, and simply tries again next time
        bool PullSettings(bool wait) noexcept
        {
            const uint64_t version = g_settingsVersion.load(std::memory_order_acquire);
            if (haveSettings && version == settingsVersion)
            {
                return false;
            }
            if (wait)
            {
                try
                {
                    std::lock_guard<std::mutex> lock(g_settingsMutex);
                    settings = g_settings;
                }
                catch (...)
                {
                    return false;
                }
            }
            else
            {
                if (!g_settingsMutex.try_lock())
                {
                    return false;
                }
                settings = g_settings;
                g_settingsMutex.unlock();
            }
            settingsVersion = version;
            haveSettings = true;
            return true;
        }

        void ApplySettings() noexcept
        {
            equalizer.SetTargets(settings);
            crossfeed.SetTargets(settings);
            leveler.SetEnabled(settings.levelerEnabled);
        }
    };

    Chain::Chain()
        : m_impl(std::make_unique<Impl>())
    {
    }

    Chain::~Chain() = default;

    void Chain::Configure(int sampleRate, int channels) noexcept
    {
        Impl& d = *m_impl;
        d.configured = false;
        d.framesSinceUpdate = 0;
        if (sampleRate < MinSampleRate || sampleRate > MaxSampleRate || channels < 1 || channels > Detail::MaxChannels)
        {
            return;
        }
        if (!d.equalizer.Configure(sampleRate, channels)
            || !d.crossfeed.Configure(sampleRate, channels)
            || !d.leveler.Configure(sampleRate, channels))
        {
            return;
        }
        d.sampleRate = sampleRate;
        d.channels = channels;

        d.PullSettings(true);
        d.ApplySettings();
        // a new stream starts with the settings in place, no fades
        d.equalizer.Snap();
        d.crossfeed.Snap();
        d.leveler.Snap();
        d.configured = true;
    }

    void Chain::Update() noexcept
    {
        Impl& d = *m_impl;
        if (!d.configured)
        {
            return;
        }
        if (d.PullSettings(false))
        {
            d.ApplySettings();
        }
        const size_t elapsed = d.framesSinceUpdate;
        d.framesSinceUpdate = 0;
        d.equalizer.Advance(elapsed);
        d.crossfeed.Advance(elapsed);
    }

    bool Chain::IsActive() const noexcept
    {
        const Impl& d = *m_impl;
        return d.configured && (d.equalizer.IsActive() || d.crossfeed.IsActive() || d.leveler.IsActive());
    }

    void Chain::Process(float* interleaved, size_t frames) noexcept
    {
        Impl& d = *m_impl;
        if (!d.configured || interleaved == nullptr || frames == 0)
        {
            return;
        }
        const bool equalizer = d.equalizer.IsActive();
        const bool crossfeed = d.crossfeed.IsActive();
        const bool leveler = d.leveler.IsActive();
        if (!equalizer && !crossfeed && !leveler)
        {
            // inactive: the samples stay untouched (bit-perfect)
            return;
        }

        Detail::DenormalGuard denormalGuard;
        Sanitize(interleaved, frames * static_cast<size_t>(d.channels));
        if (equalizer)
        {
            d.equalizer.Process(interleaved, frames);
        }
        if (crossfeed)
        {
            d.crossfeed.Process(interleaved, frames);
        }
        if (leveler)
        {
            d.leveler.Process(interleaved, frames);
        }
        d.framesSinceUpdate += frames;
    }

    void Chain::Reset() noexcept
    {
        Impl& d = *m_impl;
        if (!d.configured)
        {
            return;
        }
        d.equalizer.ClearState();
        d.equalizer.Snap();
        d.crossfeed.ClearState();
        d.crossfeed.Snap();
        d.leveler.ClearState();
        d.leveler.Snap();
        d.framesSinceUpdate = 0;
    }
}
