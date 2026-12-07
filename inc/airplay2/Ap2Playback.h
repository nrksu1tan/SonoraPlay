#pragma once

// Pure (network and device independent) building blocks of the AirPlay 2 player:
// output format selection, sample conversion, timed playback arithmetic, drift correction,
// packet loss concealment and the realtime control packets. Kept apart from the session so
// that they can be unit tested.

#include "airplay2/Ap2Decoder.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace AirPlay2
{
    constexpr int64_t NsPerSecond = 1'000'000'000LL;

    // PCM written to the audio output (interleaved, little endian; 24 bit samples are packed)
    struct PcmFormat
    {
        int     sampleRate{ 44100 };
        int     channels{ 2 };
        int     bitsPerSample{ 32 };
        bool    isFloat{ true };

        int BytesPerFrame() const noexcept { return channels * bitsPerSample / 8; }
    };

    inline bool operator==(const PcmFormat& a, const PcmFormat& b) noexcept
    {
        return a.sampleRate == b.sampleRate && a.channels == b.channels && a.bitsPerSample == b.bitsPerSample && a.isFloat == b.isFloat;
    }

    inline bool operator!=(const PcmFormat& a, const PcmFormat& b) noexcept
    {
        return !(a == b);
    }

    // The output keeps the sample rate of the stream (no resampling) and its sample format:
    // ALAC as 16 or 24 bit integer PCM (bit-perfect: the audio output passes integer PCM at the
    // device's rate unchanged in exclusive mode with a gain of 1), AAC as 32-bit float, the
    // decoder's native output. The player itself works with float samples (they hold 16 and 24 bit
    // values exactly), see ConvertToOutput.
    PcmFormat OutputFormatFor(const AudioFormat& format) noexcept;

    // short description of an output format ("16-bit", "24-bit", "32-bit float")
    const char* DescribeSampleFormat(const PcmFormat& format) noexcept;

    // Appends interleaved float samples in the output format to "out". Values which came from
    // 16 / 24 bit integers are converted back exactly; others are rounded and clipped.
    void ConvertToOutput(const float* samples, size_t count, const PcmFormat& format, std::vector<uint8_t>& out);

    // AirPlay volume [dB * 1000] (-144 dB and below = mute) to a linear gain
    float VolumeToGain(int64_t milliDb) noexcept;

    int64_t FramesToNs(int64_t frames, int sampleRate) noexcept;
    // rounded to the nearest frame
    int64_t NsToFrames(int64_t ns, int sampleRate) noexcept;

    // signed distance a - b of two (wrapping) 32-bit RTP timestamps
    inline int32_t RtpDiff(uint32_t a, uint32_t b) noexcept
    {
        return static_cast<int32_t>(a - b);
    }

    // local time [ns] at which the sample with the RTP timestamp "rtp" is due to be heard,
    // given that the sample "anchorRtp" is due at "anchorLocalNs"
    int64_t RtpToLocalNs(int64_t anchorLocalNs, uint32_t anchorRtp, uint32_t rtp, int sampleRate) noexcept;

    // sample types of decoded audio (FFmpeg's sample formats, without the dependency)
    enum class SampleType
    {
        U8,
        S16,
        S32,
        Float,
        Double,
    };

    // appends "frames" frames of mono or stereo audio as interleaved stereo float in [-1, 1]
    // (mono is duplicated); "planes" holds one pointer per channel if "planar", else one pointer to
    // the interleaved samples. Integer samples are converted exactly (a 16 or 24 bit value fits into
    // the mantissa). Returns false for more than two channels (which have to be downmixed).
    bool AppendStereoFloat(const uint8_t* const* planes, SampleType type, bool planar, int channels, int frames,
        std::vector<float>& out);

    // Keeps the playback on the anchor's schedule. It's fed with measurements of the timing error
    // (when the next sample written will be heard minus when it is due; positive = late) and decides
    // how many frames to drop (late) or to insert (early) per block. This corrects the drift of the
    // sender's clock (via PTP) against the local clock and the drift of the audio device's clock,
    // which shows as a slowly changing error.
    // The audio output takes the PCM in chunks (one per render period) and its latency report is
    // accurate to about half a period, so the measurements scatter by up to +- half a period (a
    // sawtooth, measured with the WASAPI output): the middle of their range over a short window is
    // the error, which is smoothed then. Small errors are corrected slowly by single frames (the
    // tempo changes by at most 0.1 %, inaudible), larger ones faster; an error which is too large to
    // be corrected inaudibly (e.g. the device has been stalled) asks for a resynchronization.
    // (The same filter estimates the output's delay before the playback starts.)
    class DriftController
    {
    public:
        static constexpr int64_t WindowNs = 100'000'000;            // range filter window
        static constexpr double  Smoothing = 0.3;                   // per window (time constant ~0.3 s)
        static constexpr int64_t StartBandNs = 400'000;             // start correcting above 0.4 ms
        static constexpr int64_t DeadBandNs = 150'000;              // ... and stop below 0.15 ms
        static constexpr double  TimeConstantS = 2.;                // corrected rate = error / 2 s
        static constexpr double  MaxPpm = 1000.;                    // up to a 5 ms error
        static constexpr int64_t FastBandNs = 5'000'000;
        static constexpr double  MaxFastPpm = 4000.;                // above
        static constexpr int     MinFramesPerCorrection = 128;      // in one block
        static constexpr int64_t ResyncThresholdNs = 30'000'000;    // resynchronize if the error is
        static constexpr int     ResyncWindows = 3;                 // larger than 30 ms for 300 ms

        explicit DriftController(int sampleRate = 44100) noexcept;

        void Reset() noexcept;
        void SetSampleRate(int sampleRate) noexcept;

        void AddMeasurement(int64_t nowNs, int64_t errorNs) noexcept;

        bool HasEstimate() const noexcept { return m_hasEstimate; }
        // smoothed timing error [ns], positive = late
        int64_t ErrorNs() const noexcept;
        // current correction rate [ppm], positive = dropping frames
        double CorrectionPpm() const noexcept;
        bool NeedsResync() const noexcept { return m_largeErrorWindows >= ResyncWindows; }

        // frames to drop (> 0) or to insert (< 0) in the next block of "blockFrames" frames;
        // the correction is accounted for in the error estimate at once
        int TakeCorrection(int blockFrames) noexcept;

    private:
        void CloseWindow() noexcept;

        int         m_sampleRate;
        bool        m_windowActive{ false };
        int64_t     m_windowStartNs{ 0 };
        int64_t     m_windowMinNs{ 0 };
        int64_t     m_windowMaxNs{ 0 };
        bool        m_hasEstimate{ false };
        double      m_errorNs{ 0. };
        bool        m_correcting{ false };
        double      m_credit{ 0. };
        int         m_largeErrorWindows{ 0 };
    };

    // Drops (correction > 0) or inserts (correction < 0) |correction| frames of interleaved audio,
    // spread evenly over the block. Each one is a smooth slip by one sample: over a short window the
    // signal is interpolated from its position to the neighbouring one, so there is no discontinuity.
    // Returns the number of frames actually dropped / inserted (the block may be too short).
    int ApplyDriftCorrection(std::vector<float>& block, int channels, int correction);

    // raised cosine fade-in of the first "fadeFrames" frames
    void FadeIn(float* samples, int channels, int frames, int fadeFrames) noexcept;

    // Replaces missing audio ("frames" frames, appended to "out"): the previous audio continues
    // backwards in time (mirrored at its end, so there's no jump) and fades out within "fadeFrames",
    // then there's silence. The audio after the gap should be faded in (FadeIn).
    void ConcealGap(const std::vector<float>& previous, int channels, int frames, int fadeFrames, std::vector<float>& out);

    // detects gaps in the 16-bit sequence numbers of a realtime stream
    class SequenceGapDetector
    {
    public:
        struct Gap
        {
            uint16_t    first{ 0 };
            uint16_t    count{ 0 };
        };
        // larger jumps are a new stream position, not lost packets
        static constexpr uint16_t MaxGap = 128;

        // returns the missing packets before "seq" (if any)
        std::optional<Gap> OnPacket(uint16_t seq) noexcept;
        void Reset() noexcept { m_highest.reset(); }

    private:
        std::optional<uint16_t> m_highest;
    };

    // realtime streams: resend request for "count" packets from "first" on (sent to the sender's control port)
    std::array<uint8_t, 8> BuildResendRequest(uint16_t first, uint16_t count) noexcept;

    // realtime streams: timing announcement on the control port (type 0xD7), see shairport-sync's rtp.c
    struct RealtimeSync
    {
        uint32_t    rtpTime{ 0 };       // the frame due at "networkNs" (still including the stream latency)
        uint32_t    currentRtp{ 0 };    // the frame being sent at "networkNs"
        int64_t     networkNs{ 0 };     // PTP time
        uint64_t    clockId{ 0 };       // PTP clock (timeline)
    };
    bool ParseRealtimeSync(const uint8_t* data, size_t len, RealtimeSync& sync) noexcept;
}
