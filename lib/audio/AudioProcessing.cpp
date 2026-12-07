#include "audio/AudioProcessing.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace std;

namespace AudioOut
{
    namespace
    {
        inline uint16_t Le16(const uint8_t* p) noexcept
        {
            return static_cast<uint16_t>(p[0] | (p[1] << 8));
        }

        inline uint32_t Le32(const uint8_t* p) noexcept
        {
            return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
        }

        inline int PopCount(uint32_t v) noexcept
        {
            int n = 0;

            for (; v; v &= v - 1)
            {
                ++n;
            }
            return n;
        }

        // smooth 0 .. 1 curve
        inline float SmoothStep(float t) noexcept
        {
            t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
            return t * t * (3.f - 2.f * t);
        }

        // integer sample, left-aligned in 32 bits
        inline int32_t LoadLeftAligned(const uint8_t* p, SampleType type) noexcept
        {
            switch (type)
            {
            case SampleType::UInt8:
                return static_cast<int32_t>(static_cast<uint32_t>(p[0] ^ 0x80u) << 24);

            case SampleType::Int16:
            {
                int16_t v;
                memcpy(&v, p, sizeof(v));
                return static_cast<int32_t>(static_cast<uint32_t>(static_cast<int32_t>(v)) << 16);
            }
            case SampleType::Int24:
                return static_cast<int32_t>((static_cast<uint32_t>(p[0]) << 8) | (static_cast<uint32_t>(p[1]) << 16) |
                    (static_cast<uint32_t>(p[2]) << 24));

            case SampleType::Int32:
            {
                int32_t v;
                memcpy(&v, p, sizeof(v));
                return v;
            }
            default:
                return 0;
            }
        }

        inline void StoreLeftAligned(uint8_t* p, SampleType type, int32_t v) noexcept
        {
            const uint32_t u = static_cast<uint32_t>(v);

            switch (type)
            {
            case SampleType::UInt8:
                p[0] = static_cast<uint8_t>((u >> 24) ^ 0x80u);
                break;

            case SampleType::Int16:
            {
                const int16_t s = static_cast<int16_t>(u >> 16);
                memcpy(p, &s, sizeof(s));
            }
            break;

            case SampleType::Int24:
                p[0] = static_cast<uint8_t>(u >> 8);
                p[1] = static_cast<uint8_t>(u >> 16);
                p[2] = static_cast<uint8_t>(u >> 24);
                break;

            case SampleType::Int32:
                memcpy(p, &v, sizeof(v));
                break;

            default:
                break;
            }
        }
    }

    size_t BytesPerSample(SampleType type) noexcept
    {
        switch (type)
        {
        case SampleType::UInt8:
            return 1;
        case SampleType::Int16:
            return 2;
        case SampleType::Int24:
            return 3;
        case SampleType::Int32:
        case SampleType::Float32:
            return 4;
        }
        return 0;
    }

    int SignificantBits(SampleType type, int validBits) noexcept
    {
        if (type == SampleType::Float32)
        {
            return 24;
        }
        const int container = static_cast<int>(BytesPerSample(type)) * 8;
        return validBits > 0 && validBits < container ? validBits : container;
    }

    uint32_t DefaultChannelMask(int channels) noexcept
    {
        using namespace Speaker;

        switch (channels)
        {
        case 1:
            return FrontCenter;
        case 2:
            return FrontLeft | FrontRight;
        case 3:
            return FrontLeft | FrontRight | FrontCenter;
        case 4:
            return FrontLeft | FrontRight | BackLeft | BackRight;
        case 5:
            return FrontLeft | FrontRight | FrontCenter | BackLeft | BackRight;
        case 6:
            return FrontLeft | FrontRight | FrontCenter | LowFrequency | BackLeft | BackRight;
        case 7:
            return FrontLeft | FrontRight | FrontCenter | LowFrequency | BackCenter | SideLeft | SideRight;
        case 8:
            return FrontLeft | FrontRight | FrontCenter | LowFrequency | BackLeft | BackRight | SideLeft | SideRight;
        default:
            return 0;
        }
    }

    bool ParseFmtChunk(const uint8_t* data, size_t size, PcmFormat& format) noexcept
    {
        if (!data || size < 16)
        {
            return false;
        }
        uint16_t tag = Le16(data);
        const uint16_t channels = Le16(data + 2);
        const uint32_t rate = Le32(data + 4);
        const uint16_t blockAlign = Le16(data + 12);
        const uint16_t bits = Le16(data + 14);
        uint16_t validBits = bits;
        uint32_t mask = 0;

        if (tag == 0xfffe)
        {
            // WAVEFORMATEXTENSIBLE: cbSize, wValidBitsPerSample, dwChannelMask, SubFormat
            // (the first two bytes of the SubFormat GUID are the format tag)
            if (size < 40)
            {
                return false;
            }
            validBits = Le16(data + 18);
            mask = Le32(data + 20);
            tag = Le16(data + 24);
        }
        if (channels < 1 || channels > 32 || rate < 1000 || rate > 768000)
        {
            return false;
        }
        PcmFormat f;

        if (tag == 1)
        {
            switch (bits)
            {
            case 8:
                f.type = SampleType::UInt8;
                break;
            case 16:
                f.type = SampleType::Int16;
                break;
            case 24:
                f.type = SampleType::Int24;
                break;
            case 32:
                f.type = SampleType::Int32;
                break;
            default:
                return false;
            }
        }
        else if (tag == 3 && bits == 32)
        {
            f.type = SampleType::Float32;
            validBits = 32;
        }
        else
        {
            return false;
        }
        if (blockAlign != channels * (bits / 8))
        {
            return false;
        }
        if (validBits == 0 || validBits > bits)
        {
            validBits = bits;
        }
        if (validBits < 8)
        {
            validBits = 8;
        }
        if (PopCount(mask) < channels)
        {
            // no mask or an incomplete one: the default layout
            mask = 0;
        }
        f.sampleRate = rate;
        f.channels = channels;
        f.validBits = validBits;
        f.channelMask = mask;
        format = f;
        return true;
    }

    bool ReadWaveHeader(const function<size_t(void*, size_t)>& read, PcmFormat& format, uint64_t& dataBytes)
    {
        uint8_t riff[12];

        if (read(riff, sizeof(riff)) != sizeof(riff))
        {
            return false;
        }
        if ((memcmp(riff, "RIFF", 4) != 0 && memcmp(riff, "RF64", 4) != 0) || memcmp(riff + 8, "WAVE", 4) != 0)
        {
            return false;
        }
        bool haveFormat = false;

        for (int chunk = 0; chunk < 64; ++chunk)
        {
            uint8_t hdr[8];

            if (read(hdr, sizeof(hdr)) != sizeof(hdr))
            {
                return false;
            }
            const uint32_t size = Le32(hdr + 4);

            if (memcmp(hdr, "fmt ", 4) == 0)
            {
                uint8_t fmt[256];

                if (size < 16 || size > sizeof(fmt))
                {
                    return false;
                }
                const size_t padded = size + (size & 1);

                if (read(fmt, padded) != padded)
                {
                    return false;
                }
                PcmFormat f;

                if (!ParseFmtChunk(fmt, size, f) || f.channels > 8 || f.sampleRate < 8000 || f.sampleRate > 384000)
                {
                    return false;
                }
                format = f;
                haveFormat = true;
            }
            else if (memcmp(hdr, "data", 4) == 0)
            {
                if (!haveFormat)
                {
                    return false;
                }
                // RF64 and streamed WAV files don't know their size
                dataBytes = size == 0xffffffffu || memcmp(riff, "RF64", 4) == 0 ? 0 : size;
                return true;
            }
            else
            {
                // skip LIST, fact, ds64, ...
                uint64_t skip = static_cast<uint64_t>(size) + (size & 1);

                if (skip > 16 * 1024 * 1024)
                {
                    return false;
                }
                uint8_t tmp[512];

                while (skip)
                {
                    const size_t n = static_cast<size_t>(min<uint64_t>(skip, sizeof(tmp)));

                    if (read(tmp, n) != n)
                    {
                        return false;
                    }
                    skip -= n;
                }
            }
        }
        return false;
    }

    void ToFloat(const uint8_t* src, SampleType type, float* dst, size_t samples) noexcept
    {
        switch (type)
        {
        case SampleType::UInt8:
            for (size_t i = 0; i < samples; ++i)
            {
                dst[i] = static_cast<float>(static_cast<int>(src[i]) - 128) * (1.f / 128.f);
            }
            break;

        case SampleType::Int16:
            for (size_t i = 0; i < samples; ++i)
            {
                int16_t v;
                memcpy(&v, src + i * 2, sizeof(v));
                dst[i] = static_cast<float>(v) * (1.f / 32768.f);
            }
            break;

        case SampleType::Int24:
            for (size_t i = 0; i < samples; ++i)
            {
                const int32_t v = LoadLeftAligned(src + i * 3, SampleType::Int24) >> 8;
                dst[i] = static_cast<float>(v) * (1.f / 8388608.f);
            }
            break;

        case SampleType::Int32:
            for (size_t i = 0; i < samples; ++i)
            {
                int32_t v;
                memcpy(&v, src + i * 4, sizeof(v));
                dst[i] = static_cast<float>(static_cast<double>(v) * (1.0 / 2147483648.0));
            }
            break;

        case SampleType::Float32:
            for (size_t i = 0; i < samples; ++i)
            {
                float v;
                memcpy(&v, src + i * 4, sizeof(v));
                // NaN and infinity would poison the filters
                dst[i] = fabsf(v) <= 1.0e6f ? v : 0.f;
            }
            break;
        }
    }

    void FromFloat(const float* src, uint8_t* dst, SampleType type, int validBits, size_t samples, TpdfDither* dither) noexcept
    {
        if (type == SampleType::Float32)
        {
            for (size_t i = 0; i < samples; ++i)
            {
                float v = src[i];

                if (!(v >= -1.f))
                {
                    // also NaN
                    v = v != v ? 0.f : -1.f;
                }
                else if (v > 1.f)
                {
                    v = 1.f;
                }
                memcpy(dst + i * 4, &v, sizeof(v));
            }
            return;
        }
        const size_t stride = BytesPerSample(type);
        const int bits = SignificantBits(type, validBits);
        const double scale = ldexp(1.0, bits - 1);
        const double maxValue = scale - 1.0;
        const double minValue = -scale;
        const int shift = 32 - bits;

        for (size_t i = 0; i < samples; ++i)
        {
            double v = src[i];

            if (v != v)
            {
                v = 0.;
            }
            v *= scale;

            if (dither)
            {
                v += dither->Next();
            }
            v = floor(v + 0.5);

            if (v > maxValue)
            {
                v = maxValue;
            }
            else if (v < minValue)
            {
                v = minValue;
            }
            const int32_t q = static_cast<int32_t>(v);
            StoreLeftAligned(dst + i * stride, type, static_cast<int32_t>(static_cast<uint32_t>(q) << shift));
        }
    }

    void CopyInteger(const uint8_t* src, SampleType srcType, int srcChannels,
        uint8_t* dst, SampleType dstType, int dstChannels, const int8_t* map, size_t frames) noexcept
    {
        const size_t srcStride = BytesPerSample(srcType);
        const size_t dstStride = BytesPerSample(dstType);
        const size_t srcFrame = srcStride * srcChannels;
        const size_t dstFrame = dstStride * dstChannels;

        for (size_t f = 0; f < frames; ++f)
        {
            const uint8_t* in = src + f * srcFrame;
            uint8_t* out = dst + f * dstFrame;

            for (int c = 0; c < dstChannels; ++c)
            {
                const int s = map ? map[c] : (c < srcChannels ? c : -1);
                const int32_t v = s >= 0 ? LoadLeftAligned(in + s * srcStride, srcType) : 0;
                StoreLeftAligned(out + c * dstStride, dstType, v);
            }
        }
    }

    ////////////////////////////////////////////////////////////////////
    // GainRamp

    void GainRamp::Configure(uint32_t sampleRate, double rampMs) noexcept
    {
        const double frames = sampleRate * rampMs / 1000.0;
        m_rampFrames = frames < 1.0 ? 1u : static_cast<uint32_t>(frames);
        m_remaining = 0;
        m_current = m_target;
        m_start = m_target;
    }

    void GainRamp::Reset(float gain) noexcept
    {
        SetTarget(gain);
        m_current = m_target;
        m_start = m_target;
        m_remaining = 0;
    }

    void GainRamp::SetTarget(float gain) noexcept
    {
        if (!(gain >= 0.f))
        {
            // also NaN
            gain = 0.f;
        }
        else if (gain > 16.f)
        {
            gain = 16.f;
        }
        if (gain == m_target)
        {
            return;
        }
        m_start = m_current;
        m_target = gain;
        m_pos = 0;
        m_remaining = m_rampFrames;
    }

    void GainRamp::Apply(float* interleaved, size_t frames, int channels) noexcept
    {
        size_t f = 0;
        const float delta = m_target - m_start;
        const float perFrame = 1.f / static_cast<float>(m_rampFrames);

        for (; f < frames && m_remaining; ++f)
        {
            ++m_pos;

            if (--m_remaining == 0)
            {
                m_current = m_target;
            }
            else
            {
                // from the position, not by adding up steps: no rounding drift
                m_current = m_start + delta * (static_cast<float>(m_pos) * perFrame);
            }
            float* frame = interleaved + f * channels;

            for (int c = 0; c < channels; ++c)
            {
                frame[c] *= m_current;
            }
        }
        if (f < frames && m_current != 1.f)
        {
            const float g = m_current;
            float* p = interleaved + f * channels;
            const size_t n = (frames - f) * channels;

            for (size_t i = 0; i < n; ++i)
            {
                p[i] *= g;
            }
        }
    }

    ////////////////////////////////////////////////////////////////////
    // OutputEnvelope

    void OutputEnvelope::Configure(uint32_t sampleRate, int channels, double fadeOutMs, double fadeInMs)
    {
        m_channels = channels > 0 ? channels : 1;
        m_fadeOutFrames = max<size_t>(1, static_cast<size_t>(sampleRate * fadeOutMs / 1000.0));
        m_fadeInFrames = max<size_t>(1, static_cast<size_t>(sampleRate * fadeInMs / 1000.0));
        m_history.assign(m_fadeOutFrames * m_channels, 0.f);
        m_tail.assign(m_fadeOutFrames * m_channels, 0.f);
        m_historyPos = 0;
        m_pos = 0;
        m_state = State::silent;
    }

    void OutputEnvelope::Close() noexcept
    {
        m_state = State::silent;
        m_pos = 0;
        fill(m_history.begin(), m_history.end(), 0.f);
    }

    void OutputEnvelope::ProcessAudio(float* interleaved, size_t frames) noexcept
    {
        if (!frames || m_history.empty())
        {
            return;
        }
        if (m_state == State::silent || m_state == State::fadingOut)
        {
            m_state = State::fadingIn;
            m_pos = 0;
        }
        if (m_state == State::fadingIn)
        {
            size_t f = 0;

            for (; f < frames && m_pos < m_fadeInFrames; ++f, ++m_pos)
            {
                const float g = SmoothStep(static_cast<float>(m_pos + 1) / static_cast<float>(m_fadeInFrames));
                float* frame = interleaved + f * m_channels;

                for (int c = 0; c < m_channels; ++c)
                {
                    frame[c] *= g;
                }
            }
            if (m_pos >= m_fadeInFrames)
            {
                m_state = State::open;
            }
        }
        Remember(interleaved, frames);
    }

    void OutputEnvelope::Remember(const float* interleaved, size_t frames) noexcept
    {
        const size_t capacity = m_fadeOutFrames;

        if (!frames || m_history.empty())
        {
            return;
        }
        if (frames >= capacity)
        {
            memcpy(m_history.data(), interleaved + (frames - capacity) * m_channels, capacity * m_channels * sizeof(float));
            m_historyPos = 0;
            return;
        }
        for (size_t f = 0; f < frames; ++f)
        {
            memcpy(m_history.data() + m_historyPos * m_channels, interleaved + f * m_channels, m_channels * sizeof(float));
            m_historyPos = (m_historyPos + 1) % capacity;
        }
    }

    void OutputEnvelope::BeginFadeOut() noexcept
    {
        if (m_state == State::silent || m_state == State::fadingOut || m_history.empty())
        {
            return;
        }
        // the tail: the last frames played, newest first, faded out
        const size_t n = m_fadeOutFrames;

        for (size_t k = 0; k < n; ++k)
        {
            const size_t src = (m_historyPos + n - 1 - k) % n;
            const float g = 1.f - SmoothStep(static_cast<float>(k + 1) / static_cast<float>(n));

            for (int c = 0; c < m_channels; ++c)
            {
                m_tail[k * m_channels + c] = m_history[src * m_channels + c] * g;
            }
        }
        m_state = State::fadingOut;
        m_pos = 0;
    }

    size_t OutputEnvelope::RenderFadeOut(float* interleaved, size_t maxFrames) noexcept
    {
        if (m_state != State::fadingOut)
        {
            return 0;
        }
        const size_t n = min(maxFrames, m_fadeOutFrames - m_pos);

        memcpy(interleaved, m_tail.data() + m_pos * m_channels, n * m_channels * sizeof(float));
        m_pos += n;

        if (m_pos >= m_fadeOutFrames)
        {
            // silence was played after the tail
            Close();
        }
        return n;
    }

    ////////////////////////////////////////////////////////////////////
    // ChannelMixer

    namespace
    {
        vector<uint32_t> Positions(int channels, uint32_t mask)
        {
            if (mask == 0)
            {
                mask = DefaultChannelMask(channels);
            }
            vector<uint32_t> positions(static_cast<size_t>(channels), 0);
            int c = 0;

            for (uint32_t bit = 1; bit != 0 && c < channels; bit <<= 1)
            {
                if (mask & bit)
                {
                    positions[c++] = bit;
                }
            }
            // channels beyond the mask keep the position 0 (unknown)
            return positions;
        }
    }

    void ChannelMixer::Configure(int srcChannels, uint32_t srcMask, int dstChannels, uint32_t dstMask)
    {
        using namespace Speaker;
        constexpr float minus3dB = 0.70710678f;

        m_src = max(srcChannels, 1);
        m_dst = max(dstChannels, 1);
        m_matrix.assign(static_cast<size_t>(m_src) * m_dst, 0.f);
        m_map.assign(static_cast<size_t>(m_dst), static_cast<int8_t>(-1));

        const auto srcPos = Positions(m_src, srcMask);
        const auto dstPos = Positions(m_dst, dstMask);

        const auto dstIndex = [&](uint32_t position) -> int
            {
                if (position)
                {
                    for (int i = 0; i < m_dst; ++i)
                    {
                        if (dstPos[i] == position)
                        {
                            return i;
                        }
                    }
                }
                return -1;
            };
        const auto srcHas = [&](uint32_t position)
            {
                return find(srcPos.begin(), srcPos.end(), position) != srcPos.end();
            };
        const auto set = [&](int out, int in, float k)
            {
                if (out >= 0 && out < m_dst)
                {
                    m_matrix[static_cast<size_t>(out) * m_src + in] += k;
                }
            };

        const int fl = dstIndex(FrontLeft);
        const int fr = dstIndex(FrontRight);
        const int fc = dstIndex(FrontCenter);

        if (m_src == 1)
        {
            // mono: both front speakers
            if (fl >= 0 && fr >= 0)
            {
                set(fl, 0, 1.f);
                set(fr, 0, 1.f);
            }
            else if (fc >= 0)
            {
                set(fc, 0, 1.f);
            }
            else
            {
                set(0, 0, 1.f);
            }
        }
        else if (m_dst == 1)
        {
            // mono device: the average of all channels but the LFE
            int n = 0;

            for (int i = 0; i < m_src; ++i)
            {
                n += srcPos[i] != LowFrequency ? 1 : 0;
            }
            for (int i = 0; i < m_src && n; ++i)
            {
                if (srcPos[i] != LowFrequency)
                {
                    set(0, i, 1.f / static_cast<float>(n));
                }
            }
        }
        else
        {
            // a speaker missing on the device goes to its neighbours
            const auto fold = [&](int in, uint32_t alternative, int front)
                {
                    const int a = dstIndex(alternative);

                    if (a >= 0)
                    {
                        set(a, in, srcHas(alternative) ? minus3dB : 1.f);
                    }
                    else
                    {
                        set(front, in, minus3dB);
                    }
                };
            const auto pair = [&](int in, uint32_t left, uint32_t right, float k)
                {
                    const int l = dstIndex(left);
                    const int r = dstIndex(right);

                    if (l >= 0 && r >= 0)
                    {
                        set(l, in, k);
                        set(r, in, k);
                        return true;
                    }
                    return false;
                };

            for (int i = 0; i < m_src; ++i)
            {
                const uint32_t p = srcPos[i];
                const int direct = dstIndex(p);

                if (direct >= 0)
                {
                    set(direct, i, 1.f);
                    continue;
                }
                switch (p)
                {
                case 0:
                    // unknown position: same index, if the device has it
                    set(i, i, 1.f);
                    break;

                case FrontLeft:
                case FrontRight:
                    set(fc, i, minus3dB);
                    break;

                case FrontCenter:
                    pair(i, FrontLeft, FrontRight, minus3dB);
                    break;

                case LowFrequency:
                    // dropped: small speakers can't play it
                    break;

                case BackLeft:
                    fold(i, SideLeft, fl);
                    break;

                case BackRight:
                    fold(i, SideRight, fr);
                    break;

                case SideLeft:
                    fold(i, BackLeft, fl);
                    break;

                case SideRight:
                    fold(i, BackRight, fr);
                    break;

                case BackCenter:
                    if (!pair(i, BackLeft, BackRight, minus3dB) && !pair(i, SideLeft, SideRight, minus3dB))
                    {
                        pair(i, FrontLeft, FrontRight, 0.5f);
                    }
                    break;

                case FrontLeftOfCenter:
                    set(fl, i, 1.f);
                    break;

                case FrontRightOfCenter:
                    set(fr, i, 1.f);
                    break;

                default:
                    // top speakers: dropped
                    break;
                }
            }
        }

        // downmixing adds channels: scale everything down so the sum can't clip
        float maxRow = 0.f;

        for (int o = 0; o < m_dst; ++o)
        {
            float sum = 0.f;

            for (int i = 0; i < m_src; ++i)
            {
                sum += fabsf(m_matrix[static_cast<size_t>(o) * m_src + i]);
            }
            maxRow = max(maxRow, sum);
        }
        if (maxRow > 1.0001f)
        {
            for (auto& k : m_matrix)
            {
                k /= maxRow;
            }
        }

        // lossless cases
        m_selection = true;

        for (int o = 0; o < m_dst && m_selection; ++o)
        {
            int source = -1;

            for (int i = 0; i < m_src; ++i)
            {
                const float k = m_matrix[static_cast<size_t>(o) * m_src + i];

                if (k == 0.f)
                {
                    continue;
                }
                if (k != 1.f || source >= 0 || i > 127)
                {
                    m_selection = false;
                    break;
                }
                source = i;
            }
            m_map[o] = static_cast<int8_t>(source);
        }
        m_identity = m_selection && m_src == m_dst;

        for (int o = 0; o < m_dst && m_identity; ++o)
        {
            m_identity = m_map[o] == o;
        }
    }

    void ChannelMixer::Process(const float* in, float* out, size_t frames) const noexcept
    {
        if (m_identity)
        {
            memcpy(out, in, frames * m_src * sizeof(float));
            return;
        }
        if (m_selection)
        {
            for (size_t f = 0; f < frames; ++f)
            {
                const float* src = in + f * m_src;
                float* dst = out + f * m_dst;

                for (int o = 0; o < m_dst; ++o)
                {
                    dst[o] = m_map[o] >= 0 ? src[m_map[o]] : 0.f;
                }
            }
            return;
        }
        for (size_t f = 0; f < frames; ++f)
        {
            const float* src = in + f * m_src;
            float* dst = out + f * m_dst;

            for (int o = 0; o < m_dst; ++o)
            {
                const float* row = m_matrix.data() + static_cast<size_t>(o) * m_src;
                float sum = 0.f;

                for (int i = 0; i < m_src; ++i)
                {
                    sum += row[i] * src[i];
                }
                dst[o] = sum;
            }
        }
    }

    ////////////////////////////////////////////////////////////////////
    // PcmFifo

    bool PcmFifo::Init(size_t blockCount, size_t blockBytes)
    {
        if (blockCount < 2 || blockBytes == 0)
        {
            return false;
        }
        try
        {
            m_storage.assign(blockCount * blockBytes, 0);
            m_blocks.assign(blockCount, Block{});
        }
        catch (...)
        {
            m_storage.clear();
            m_blocks.clear();
            return false;
        }
        for (size_t i = 0; i < blockCount; ++i)
        {
            m_blocks[i].data = m_storage.data() + i * blockBytes;
        }
        m_blockBytes = blockBytes;
        m_write.store(0, memory_order_relaxed);
        m_read.store(0, memory_order_relaxed);
        m_queued.store(0, memory_order_release);
        return true;
    }

    PcmFifo::Block* PcmFifo::BeginWrite() noexcept
    {
        const size_t w = m_write.load(memory_order_relaxed);
        const size_t r = m_read.load(memory_order_acquire);

        if (m_blocks.empty() || w - r >= m_blocks.size())
        {
            return nullptr;
        }
        Block& block = m_blocks[w % m_blocks.size()];
        block.bytes = 0;
        block.offset = 0;
        return &block;
    }

    void PcmFifo::CommitWrite(size_t bytes, uint64_t epoch) noexcept
    {
        if (!bytes || m_blocks.empty())
        {
            return;
        }
        const size_t w = m_write.load(memory_order_relaxed);
        Block& block = m_blocks[w % m_blocks.size()];

        block.bytes = min(bytes, m_blockBytes);
        block.offset = 0;
        block.epoch = epoch;
        m_queued.fetch_add(block.bytes, memory_order_acq_rel);
        m_write.store(w + 1, memory_order_release);
    }

    PcmFifo::Block* PcmFifo::Front() noexcept
    {
        const size_t r = m_read.load(memory_order_relaxed);
        const size_t w = m_write.load(memory_order_acquire);

        if (r == w)
        {
            return nullptr;
        }
        return &m_blocks[r % m_blocks.size()];
    }

    void PcmFifo::Consume(size_t bytes) noexcept
    {
        Block* block = Front();

        if (!block)
        {
            return;
        }
        bytes = min(bytes, block->bytes - block->offset);
        block->offset += bytes;
        m_queued.fetch_sub(bytes, memory_order_acq_rel);

        if (block->offset >= block->bytes)
        {
            m_read.store(m_read.load(memory_order_relaxed) + 1, memory_order_release);
        }
    }

    void PcmFifo::PopFront() noexcept
    {
        Block* block = Front();

        if (!block)
        {
            return;
        }
        m_queued.fetch_sub(block->bytes - block->offset, memory_order_acq_rel);
        block->offset = block->bytes;
        m_read.store(m_read.load(memory_order_relaxed) + 1, memory_order_release);
    }
}
