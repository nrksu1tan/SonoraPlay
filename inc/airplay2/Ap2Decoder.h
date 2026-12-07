#pragma once

#include <cstdint>
#include <cstddef>
#include <memory>
#include <vector>

namespace AirPlay2
{
    enum class AudioCodec
    {
        ALAC,
        AAC,
    };

    struct AudioFormat
    {
        AudioCodec  codec{ AudioCodec::ALAC };
        int         sampleRate{ 44100 };
        int         channels{ 2 };
        int         bitDepth{ 16 };
        int         framesPerPacket{ 352 };
    };

    inline bool operator==(const AudioFormat& a, const AudioFormat& b) noexcept
    {
        return a.codec == b.codec && a.sampleRate == b.sampleRate && a.channels == b.channels &&
            a.bitDepth == b.bitDepth && a.framesPerPacket == b.framesPerPacket;
    }

    inline bool operator!=(const AudioFormat& a, const AudioFormat& b) noexcept
    {
        return !(a == b);
    }

    // AirPlay 2 "audioFormat" bit (SETUP) to an audio format, false if not supported
    bool AudioFormatFromAirPlayFormat(uint64_t audioFormatBit, AudioFormat& format) noexcept;

    // buffered audio packets are tagged with an SSRC which identifies the format
    bool AudioFormatFromSsrc(uint32_t ssrc, AudioFormat& format) noexcept;

    // Decodes compressed audio into interleaved 32-bit float stereo PCM in [-1, 1] at the sample rate
    // of the stream (no resampling: Format().sampleRate). 16 and 24 bit ALAC samples are converted
    // exactly, AAC keeps the decoder's float output. More than two channels are downmixed.
    // (implemented with FFmpeg; Create() returns nullptr if FFmpeg isn't available)
    class Ap2Decoder
    {
    public:
        static constexpr int OutputChannels = 2;

        virtual ~Ap2Decoder() = default;

        static bool IsAvailable() noexcept;
        static std::unique_ptr<Ap2Decoder> Create(const AudioFormat& format);

        // appends the decoded samples (interleaved float, OutputChannels, at Format().sampleRate) to "pcm"
        virtual bool Decode(const uint8_t* data, size_t len, std::vector<float>& pcm) = 0;

        // drops any internal state (e.g. after a flush)
        virtual void Reset() = 0;

        virtual const AudioFormat& Format() const noexcept = 0;
    };
}
