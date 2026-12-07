#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

// Small helpers for interleaved 16-bit PCM used by the AirPlay 1 playback queue:
// packet-loss concealment, click-free fades and clock-drift correction.
namespace PcmTools
{
    inline int16_t Average(int16_t a, int16_t b) noexcept
    {
        return static_cast<int16_t>((static_cast<int32_t>(a) + static_cast<int32_t>(b)) / 2);
    }

    // Fills `frames` frames for a lost packet from the last frame that was played:
    // the last frame backwards (so the waveform continues without a jump), faded out to silence.
    // Without a last frame the output is silence.
    inline void ConcealFrame(const int16_t* last, size_t lastFrames, int channels, int16_t* out, size_t frames) noexcept
    {
        const size_t n = (std::min)(lastFrames, frames);

        for (size_t i = 0; i < frames; ++i)
        {
            for (int c = 0; c < channels; ++c)
            {
                int16_t sample = 0;

                if (last && i < n)
                {
                    const double gain = 1.0 - double(i + 1) / double(n);
                    sample = static_cast<int16_t>(std::lround(last[(lastFrames - 1 - i) * channels + c] * gain));
                }
                out[i * channels + c] = sample;
            }
        }
    }

    // linear fade from silence over the first `fadeFrames` frames
    inline void FadeIn(int16_t* samples, size_t frames, int channels, size_t fadeFrames) noexcept
    {
        fadeFrames = (std::min)(fadeFrames, frames);

        for (size_t i = 0; i < fadeFrames; ++i)
        {
            const double gain = double(i + 1) / double(fadeFrames + 1);

            for (int c = 0; c < channels; ++c)
            {
                int16_t& s = samples[i * channels + c];
                s = static_cast<int16_t>(std::lround(s * gain));
            }
        }
    }

    // Removes one frame at `pos` by merging it with its neighbour (no audible click).
    // `samples` holds `frames` frames; returns the new frame count.
    inline size_t DropFrame(int16_t* samples, size_t frames, int channels, size_t pos) noexcept
    {
        if (frames < 3)
        {
            return frames;
        }
        pos = (std::min)((std::max)(pos, size_t{ 1 }), frames - 2);

        for (int c = 0; c < channels; ++c)
        {
            samples[pos * channels + c] = Average(samples[pos * channels + c], samples[(pos + 1) * channels + c]);
        }
        std::copy(samples + (pos + 2) * channels, samples + frames * channels, samples + (pos + 1) * channels);
        return frames - 1;
    }

    // Inserts one interpolated frame after `pos`. `samples` must have room for frames + 1 frames.
    // Returns the new frame count.
    inline size_t InsertFrame(int16_t* samples, size_t frames, int channels, size_t pos) noexcept
    {
        if (frames < 2)
        {
            return frames;
        }
        pos = (std::min)(pos, frames - 2);

        std::copy_backward(samples + (pos + 1) * channels, samples + frames * channels, samples + (frames + 1) * channels);

        for (int c = 0; c < channels; ++c)
        {
            samples[(pos + 1) * channels + c] = Average(samples[pos * channels + c], samples[(pos + 2) * channels + c]);
        }
        return frames + 1;
    }

    // Keeps the amount of buffered audio steady although the sender's clock and the sound card's clock
    // run at slightly different speeds (typically up to ±100 ppm, which is ~0.4 s per hour).
    // Without this the buffer slowly runs empty (dropouts) or fills up (growing latency).
    class DriftCorrector
    {
    public:
        // smoothing of the measured buffer level
        static constexpr double AverageMs = 5000.;
        // the baseline is taken after the buffer settled
        static constexpr double SettleMs = 5000.;
        // start correcting beyond this deviation, stop below StopMs
        static constexpr double StartMs = 15.;
        static constexpr double StopMs = 3.;
        // bigger jumps aren't drift (network outage, flush): start over
        static constexpr double ResetMs = 120.;
        // at most one frame per this many frames (~244 ppm)
        static constexpr double MinFramesPerCorrection = 4096.;

        void Reset() noexcept
        {
            m_elapsedMs = 0.;
            m_average = 0.;
            m_baseline = 0.;
            m_hasBaseline = false;
            m_correcting = false;
            m_framesSinceCorrection = 0.;
        }

        // Call once per packet with the audio buffered from arrival to output.
        // Returns +1 to insert a frame, -1 to drop a frame, 0 to leave the packet alone.
        int Update(double bufferedMs, double packetFrames, double sampleRate) noexcept
        {
            if (sampleRate <= 0. || packetFrames <= 0. || !std::isfinite(bufferedMs))
            {
                return 0;
            }
            const double packetMs = packetFrames * 1000. / sampleRate;

            if (m_elapsedMs == 0.)
            {
                m_average = bufferedMs;
            }
            else
            {
                const double alpha = packetMs / (AverageMs + packetMs);
                m_average += alpha * (bufferedMs - m_average);
            }
            m_elapsedMs += packetMs;
            m_framesSinceCorrection += packetFrames;

            if (!m_hasBaseline)
            {
                if (m_elapsedMs >= SettleMs)
                {
                    m_baseline = m_average;
                    m_hasBaseline = true;
                }
                return 0;
            }
            const double deviation = m_average - m_baseline;

            // a sudden jump or a large deviation isn't clock drift (network outage, flush): start over
            if (std::fabs(deviation) > ResetMs || std::fabs(bufferedMs - m_average) > ResetMs)
            {
                Reset();
                return 0;
            }
            if (!m_correcting)
            {
                m_correcting = std::fabs(deviation) > StartMs;
            }
            else if (std::fabs(deviation) < StopMs)
            {
                m_correcting = false;
            }
            if (!m_correcting || m_framesSinceCorrection < MinFramesPerCorrection)
            {
                return 0;
            }
            m_framesSinceCorrection = 0.;

            // more buffered than at the start: the sender is faster, drop a frame
            return deviation > 0. ? -1 : +1;
        }

        double Deviation() const noexcept
        {
            return m_hasBaseline ? m_average - m_baseline : 0.;
        }

    private:
        double  m_elapsedMs{ 0. };
        double  m_average{ 0. };
        double  m_baseline{ 0. };
        bool    m_hasBaseline{ false };
        bool    m_correcting{ false };
        double  m_framesSinceCorrection{ 0. };
    };
}
