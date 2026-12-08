#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

// Optional sound processing the audio output applies to the decoded stream:
// a 10-band equalizer, headphone crossfeed and a loudness leveler.
// Everything is off by default, and an inactive chain leaves the samples untouched,
// so the bit-perfect path stays bit-perfect.
namespace Dsp
{
    // center frequencies: 31, 62, 125, 250, 500, 1k, 2k, 4k, 8k, 16k Hz
    constexpr int EqBands = 10;

    struct Settings
    {
        bool    eqEnabled{ false };
        float   eqGainDb[EqBands]{};        // each -12 .. +12 dB
        float   preampDb{ 0.f };            // -12 .. +12 dB, applied when the equalizer is on
        bool    crossfeedEnabled{ false };  // for headphones
        int     crossfeedLevel{ 1 };        // 0 = light, 1 = medium, 2 = strong
        bool    levelerEnabled{ false };    // evens out loud and quiet tracks, with a limiter
    };

    // Process-wide settings, set by the app (thread-safe). Values out of range are clamped.
    void SetSettings(const Settings& settings);
    Settings GetSettings();

    // The equalizer as it sounds, for a display (taken as switched on):
    // - responseDb[i]: the gain of the bands at frequenciesHz[i], without the level below;
    // - returns the level in dB which is applied to everything: the preamp, lowered automatically as far as the
    //   loudest point of the response would exceed 0 dB otherwise (so a full-scale tone can't clip).
    // count may be 0 (just the level). Not for the audio thread (it allocates).
    double EqResponse(const Settings& settings, const double* frequenciesHz, double* responseDb, size_t count,
        int sampleRate = 48000) noexcept;

    // changes with every SetSettings() call
    uint64_t GetSettingsVersion() noexcept;

    // One chain per playback stream, owned and called only by the audio output thread.
    class Chain
    {
    public:
        Chain();
        ~Chain();

        Chain(const Chain&) = delete;
        Chain& operator=(const Chain&) = delete;

        // (re)configures for a stream format and resets the filter state
        void Configure(int sampleRate, int channels) noexcept;

        // picks up SetSettings() changes; cheap when nothing changed
        void Update() noexcept;

        // true if Process() changes the samples
        bool IsActive() const noexcept;

        // in-place processing of interleaved float samples (nominally -1 .. 1);
        // realtime-safe: no locks, no allocations, no exceptions
        void Process(float* interleaved, size_t frames) noexcept;

        // forgets the filter state, after a discard or a pause
        void Reset() noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}
