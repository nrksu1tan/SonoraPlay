#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

// Device-independent building blocks of the audio output: sample format conversion, dither,
// gain ramp, fades, channel mixing and the PCM FIFO between the stream reader and the render thread.
// No platform headers here, so everything can be unit-tested without an audio device.
namespace AudioOut
{
    enum class SampleType : uint8_t
    {
        UInt8,      // 8-bit unsigned PCM
        Int16,
        Int24,      // packed, 3 bytes per sample
        Int32,      // 32-bit container, PcmFormat::validBits says how many (upper) bits are significant
        Float32     // IEEE float, nominal range -1 .. 1
    };

    size_t BytesPerSample(SampleType type) noexcept;

    // significant bits of a sample type (validBits for integer containers, 24 for float)
    int SignificantBits(SampleType type, int validBits) noexcept;

    // speaker positions: the same bits as the Windows channel mask (SPEAKER_FRONT_LEFT, ...)
    namespace Speaker
    {
        constexpr uint32_t FrontLeft = 0x1;
        constexpr uint32_t FrontRight = 0x2;
        constexpr uint32_t FrontCenter = 0x4;
        constexpr uint32_t LowFrequency = 0x8;
        constexpr uint32_t BackLeft = 0x10;
        constexpr uint32_t BackRight = 0x20;
        constexpr uint32_t FrontLeftOfCenter = 0x40;
        constexpr uint32_t FrontRightOfCenter = 0x80;
        constexpr uint32_t BackCenter = 0x100;
        constexpr uint32_t SideLeft = 0x200;
        constexpr uint32_t SideRight = 0x400;
    }

    // the layout of a stream without a channel mask (WAVE default order): mono, stereo, 3.0, quad, 5.0, 5.1, 6.1, 7.1
    uint32_t DefaultChannelMask(int channels) noexcept;

    struct PcmFormat
    {
        uint32_t    sampleRate{ 0 };
        uint16_t    channels{ 0 };
        SampleType  type{ SampleType::Int16 };
        uint16_t    validBits{ 16 };
        uint32_t    channelMask{ 0 };       // 0: DefaultChannelMask(channels)

        size_t FrameBytes() const noexcept
        {
            return BytesPerSample(type) * channels;
        }
        bool IsInteger() const noexcept
        {
            return type != SampleType::Float32;
        }
        int Bits() const noexcept
        {
            return SignificantBits(type, validBits);
        }
        uint32_t Mask() const noexcept
        {
            return channelMask ? channelMask : DefaultChannelMask(channels);
        }
    };

    // Parses the payload of a RIFF "fmt " chunk (PCMWAVEFORMAT, WAVEFORMATEX or WAVEFORMATEXTENSIBLE):
    // 8/16/24/32-bit integer PCM or 32-bit float, 1 .. 32 channels, 1 kHz .. 768 kHz.
    // Also used for the device formats Windows reports.
    bool ParseFmtChunk(const uint8_t* data, size_t size, PcmFormat& format) noexcept;

    // Reads a RIFF/WAVE header up to the first byte of the "data" chunk.
    // read(buffer, n) returns the number of bytes it read (less than n only at the end of the stream).
    // Accepts the stream formats the output plays: 8 kHz .. 384 kHz, 1 .. 8 channels.
    // dataBytes: size of the data chunk, 0 if unknown (streamed WAV).
    bool ReadWaveHeader(const std::function<size_t(void*, size_t)>& read, PcmFormat& format, uint64_t& dataBytes);

    // TPDF dither: the difference of two uniform random values, triangular in (-1, 1) LSB
    class TpdfDither
    {
    public:
        explicit TpdfDither(uint32_t seed = 0x9e3779b9u) noexcept
            : m_state(seed ? seed : 1u)
        {
        }
        float Next() noexcept
        {
            return Uniform() - Uniform();
        }

    private:
        float Uniform() noexcept
        {
            // xorshift32
            m_state ^= m_state << 13;
            m_state ^= m_state >> 17;
            m_state ^= m_state << 5;
            return static_cast<float>(m_state >> 8) * (1.f / 16777216.f);
        }
        uint32_t m_state;
    };

    // interleaved samples -> float: exact for 8, 16 and 24-bit integers; 32-bit integers are rounded
    // to float precision; float input which isn't finite becomes 0
    void ToFloat(const uint8_t* src, SampleType type, float* dst, size_t samples) noexcept;

    // float -> output samples. Integers are rounded to `validBits` (left-aligned in an Int32 container),
    // with TPDF dither if `dither` isn't null, and clipped to the integer range. Float output is clipped to -1 .. 1.
    void FromFloat(const float* src, uint8_t* dst, SampleType type, int validBits, size_t samples, TpdfDither* dither) noexcept;

    // Bit-perfect copy of integer samples into an integer format with at least as many significant bits.
    // map[c] is the source channel of output channel c, or -1 for silence.
    void CopyInteger(const uint8_t* src, SampleType srcType, int srcChannels,
        uint8_t* dst, SampleType dstType, int dstChannels, const int8_t* map, size_t frames) noexcept;

    // Smooth gain changes: a linear ramp from the current to the target gain.
    // At exactly 1.0 the samples are left untouched.
    class GainRamp
    {
    public:
        void Configure(uint32_t sampleRate, double rampMs = 15.0) noexcept;

        // jumps to the gain without a ramp
        void Reset(float gain) noexcept;

        // ramps from the current gain to `gain`; values out of 0 .. 16 are clamped
        void SetTarget(float gain) noexcept;

        float Current() const noexcept
        {
            return m_current;
        }
        float Target() const noexcept
        {
            return m_target;
        }
        bool IsUnity() const noexcept
        {
            return m_remaining == 0 && m_current == 1.f;
        }
        void Apply(float* interleaved, size_t frames, int channels) noexcept;

    private:
        float       m_current{ 1.f };
        float       m_start{ 1.f };
        float       m_target{ 1.f };
        uint32_t    m_pos{ 0 };             // frames into the ramp
        uint32_t    m_remaining{ 0 };
        uint32_t    m_rampFrames{ 1 };
    };

    // Click-free starts and stops of the output: fades in after silence, and when the audio stops
    // unexpectedly (underrun, discard, end of stream) it continues with the last frames played,
    // mirrored in time and faded out, so the waveform doesn't jump.
    class OutputEnvelope
    {
    public:
        void Configure(uint32_t sampleRate, int channels, double fadeOutMs = 5.0, double fadeInMs = 10.0);

        // silence from now on, without a fade-out (e.g. after the device buffer was dropped)
        void Close() noexcept;

        bool IsOpen() const noexcept
        {
            return m_state == State::open;
        }
        bool IsSilent() const noexcept
        {
            return m_state == State::silent;
        }
        bool IsFadingIn() const noexcept
        {
            return m_state == State::fadingIn;
        }
        bool IsFadingOut() const noexcept
        {
            return m_state == State::fadingOut;
        }
        size_t FadeOutFrames() const noexcept
        {
            return m_fadeOutFrames;
        }

        // real audio is about to be played: fades in after silence, records the frames for a later fade-out
        void ProcessAudio(float* interleaved, size_t frames) noexcept;

        // records frames which were played without ProcessAudio() (bit-perfect path)
        void Remember(const float* interleaved, size_t frames) noexcept;

        // starts the fade-out of what was played last (nothing happens when silent or already fading out)
        void BeginFadeOut() noexcept;

        // writes the next frames of the fade-out; returns fewer than maxFrames when it's complete (then: silent)
        size_t RenderFadeOut(float* interleaved, size_t maxFrames) noexcept;

    private:
        enum class State
        {
            silent,
            fadingIn,
            open,
            fadingOut
        };
        State               m_state{ State::silent };
        int                 m_channels{ 0 };
        size_t              m_fadeOutFrames{ 0 };
        size_t              m_fadeInFrames{ 0 };
        size_t              m_pos{ 0 };
        std::vector<float>  m_history;      // ring of the last m_fadeOutFrames frames played
        size_t              m_historyPos{ 0 };
        std::vector<float>  m_tail;         // the fade-out
    };

    // Channel layout conversion as a matrix: identity, mono to both front speakers, downmix with
    // -3 dB folds (normalized so it can't clip), upmix to the matching speakers (others silent).
    class ChannelMixer
    {
    public:
        // masks of 0 mean the default layout of the channel count
        void Configure(int srcChannels, uint32_t srcMask, int dstChannels, uint32_t dstMask);

        int SourceChannels() const noexcept
        {
            return m_src;
        }
        int DestinationChannels() const noexcept
        {
            return m_dst;
        }
        bool IsIdentity() const noexcept
        {
            return m_identity;
        }
        // each output channel is a copy of one input channel or silence: lossless
        bool IsSelection() const noexcept
        {
            return m_selection;
        }
        // for IsSelection(): source channel of each output channel, -1 = silence
        const int8_t* SelectionMap() const noexcept
        {
            return m_map.data();
        }
        float Coefficient(int out, int in) const noexcept
        {
            return m_matrix[static_cast<size_t>(out) * m_src + in];
        }

        // in: SourceChannels() interleaved, out: DestinationChannels() interleaved (different buffers)
        void Process(const float* in, float* out, size_t frames) const noexcept;

    private:
        int                 m_src{ 0 };
        int                 m_dst{ 0 };
        bool                m_identity{ false };
        bool                m_selection{ false };
        std::vector<float>  m_matrix;   // m_dst rows of m_src coefficients
        std::vector<int8_t> m_map;
    };

    // Lock-free single producer / single consumer queue of PCM blocks.
    // Each block carries the discard count ("epoch") of the stream at the time it was read,
    // so the consumer can drop audio the sender doesn't want played anymore.
    class PcmFifo
    {
    public:
        struct Block
        {
            uint8_t*    data{ nullptr };
            size_t      bytes{ 0 };     // valid bytes
            size_t      offset{ 0 };    // bytes the consumer has taken
            uint64_t    epoch{ 0 };
        };

        // allocates, call before the threads start
        bool Init(size_t blockCount, size_t blockBytes);

        size_t BlockCapacity() const noexcept
        {
            return m_blockBytes;
        }
        size_t Capacity() const noexcept
        {
            return m_blockBytes * m_blocks.size();
        }

        // producer: a free block (null if all are in use); fill block->data, then CommitWrite()
        Block* BeginWrite() noexcept;
        void CommitWrite(size_t bytes, uint64_t epoch) noexcept;

        // consumer: the oldest block (null if empty)
        Block* Front() noexcept;
        // takes bytes of the front block; the block is released when all its bytes are taken
        void Consume(size_t bytes) noexcept;
        // releases the front block with its remaining bytes
        void PopFront() noexcept;

        // bytes committed and not yet consumed (both threads)
        size_t QueuedBytes() const noexcept
        {
            return m_queued.load(std::memory_order_acquire);
        }
        bool Empty() const noexcept
        {
            return m_read.load(std::memory_order_acquire) == m_write.load(std::memory_order_acquire);
        }

    private:
        std::vector<uint8_t>    m_storage;
        std::vector<Block>      m_blocks;
        size_t                  m_blockBytes{ 0 };
        std::atomic<size_t>     m_write{ 0 };
        std::atomic<size_t>     m_read{ 0 };
        std::atomic<size_t>     m_queued{ 0 };
    };
}
