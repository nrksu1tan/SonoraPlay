#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace AudioOut
{
    // Band-limited sample rate converter for interleaved float audio.
    // Polyphase FIR from a Kaiser-windowed sinc: flat to 0.907 x the lower Nyquist frequency
    // (20 kHz for 44.1 kHz), at least 120 dB stopband from the lower Nyquist frequency, so there is
    // no aliasing and no imaging. Rational ratios with up to 1024 phases (every common rate pair)
    // use the exact phases; other ratios interpolate the coefficients between 512 phases.
    // Usage: Push() input as long as InputFramesFor() asks for it, then Pull() the output.
    // Configure() allocates; Push(), Pull() and Reset() don't.
    class Resampler
    {
    public:
        // maxPushFrames: the largest Push() the caller makes at once
        bool Configure(uint32_t inRate, uint32_t outRate, int channels, size_t maxPushFrames = 4096);

        // different rates: the converter has to run
        bool IsActive() const noexcept
        {
            return m_active;
        }
        uint32_t InputRate() const noexcept
        {
            return m_inRate;
        }
        uint32_t OutputRate() const noexcept
        {
            return m_outRate;
        }
        // filter length in input frames
        size_t Taps() const noexcept
        {
            return m_taps;
        }

        // forgets the input: the next output starts from silence
        void Reset() noexcept;

        // input frames still needed to Pull() outFrames
        size_t InputFramesFor(size_t outFrames) const noexcept;

        // input frames Push() accepts now
        size_t FreeInputFrames() const noexcept;

        // appends input frames; returns how many it took
        size_t Push(const float* interleaved, size_t frames) noexcept;

        // produces up to maxFrames output frames; returns how many
        size_t Pull(float* interleaved, size_t maxFrames) noexcept;

        // input which was pushed but hasn't reached the output yet (filter delay included), in input frames
        double BufferedInputFrames() const noexcept;

    private:
        void Compact() noexcept;

        bool                m_active{ false };
        uint32_t            m_inRate{ 0 };
        uint32_t            m_outRate{ 0 };
        int                 m_channels{ 0 };
        uint64_t            m_L{ 1 };           // output step: position advances by M/L input frames per output frame
        uint64_t            m_M{ 1 };
        uint64_t            m_phases{ 1 };      // rows of the coefficient table (+1)
        size_t              m_half{ 0 };        // H: taps on each side
        size_t              m_taps{ 0 };        // T = 2H
        size_t              m_stride{ 0 };      // T rounded up to 4 (zero padded)
        std::vector<float>  m_table;            // (m_phases + 1) rows of m_stride coefficients
        std::vector<float>  m_history;          // planar: channel c at c * m_capacity
        size_t              m_capacity{ 0 };    // frames per channel (plus padding for the padded taps)
        size_t              m_count{ 0 };       // frames in the history
        size_t              m_pos{ 0 };         // first history frame of the next output's window
        uint64_t            m_rem{ 0 };         // fractional position, in 1/L input frames
    };
}
