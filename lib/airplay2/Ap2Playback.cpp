#include "airplay2/Ap2Playback.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>

using namespace std;

namespace AirPlay2
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;

        template <typename T>
        T Load(const uint8_t* p) noexcept
        {
            T v;
            memcpy(&v, p, sizeof(T));
            return v;
        }

        template <typename T, typename F>
        void ConvertSamples(const uint8_t* const* planes, bool planar, int channels, int frames, float* dst, F&& toFloat)
        {
            for (int c = 0; c < 2; ++c)
            {
                // mono is played on both channels
                const int ch = channels == 1 ? 0 : c;

                for (int i = 0; i < frames; ++i)
                {
                    const uint8_t* p = planar
                        ? planes[ch] + static_cast<size_t>(i) * sizeof(T)
                        : planes[0] + (static_cast<size_t>(i) * static_cast<size_t>(channels) + static_cast<size_t>(ch)) * sizeof(T);

                    dst[static_cast<size_t>(i) * 2 + static_cast<size_t>(c)] = toFloat(Load<T>(p));
                }
            }
        }

        uint32_t ReadBE32(const uint8_t* p) noexcept
        {
            return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
        }

        uint64_t ReadBE64(const uint8_t* p) noexcept
        {
            return (uint64_t(ReadBE32(p)) << 32) | ReadBE32(p + 4);
        }
    }

    PcmFormat OutputFormatFor(const AudioFormat& format) noexcept
    {
        PcmFormat pcm;

        // the stream's own rate (SETUP only accepts 44.1 and 48 kHz)
        pcm.sampleRate = format.sampleRate > 0 ? format.sampleRate : 44100;
        pcm.channels = Ap2Decoder::OutputChannels;

        if (format.codec == AudioCodec::ALAC)
        {
            // integer PCM of the stream's depth
            pcm.bitsPerSample = format.bitDepth > 16 ? 24 : 16;
            pcm.isFloat = false;
        }
        else
        {
            pcm.bitsPerSample = 32;
            pcm.isFloat = true;
        }
        return pcm;
    }

    const char* DescribeSampleFormat(const PcmFormat& format) noexcept
    {
        if (format.isFloat)
        {
            return "32-bit float";
        }
        return format.bitsPerSample == 24 ? "24-bit" : format.bitsPerSample == 32 ? "32-bit" : "16-bit";
    }

    void ConvertToOutput(const float* samples, size_t count, const PcmFormat& format, vector<uint8_t>& out)
    {
        if (!samples || count == 0)
        {
            return;
        }
        const size_t offset = out.size();

        if (format.isFloat)
        {
            out.resize(offset + count * sizeof(float));
            memcpy(out.data() + offset, samples, count * sizeof(float));
            return;
        }
        const int bytes = format.bitsPerSample / 8;
        // full scale: the samples are in [-1, 1)
        const double scale = static_cast<double>(1LL << (format.bitsPerSample - 1));
        const double maxValue = scale - 1.;

        out.resize(offset + count * static_cast<size_t>(bytes));
        uint8_t* dst = out.data() + offset;

        for (size_t i = 0; i < count; ++i, dst += bytes)
        {
            double x = static_cast<double>(samples[i]) * scale;

            // (NaN ends up as -full scale: no undefined conversion)
            if (!(x > -scale))
            {
                x = -scale;
            }
            else if (x > maxValue)
            {
                x = maxValue;
            }
            const int32_t v = static_cast<int32_t>(llround(x));

            for (int b = 0; b < bytes; ++b)
            {
                dst[b] = static_cast<uint8_t>(static_cast<uint32_t>(v) >> (8 * b));
            }
        }
    }

    float VolumeToGain(int64_t milliDb) noexcept
    {
        if (milliDb <= -144000)
        {
            return 0.f;
        }
        if (milliDb >= 0)
        {
            return 1.f;
        }
        return static_cast<float>(pow(10.0, static_cast<double>(milliDb) * 0.00005));
    }

    int64_t FramesToNs(int64_t frames, int sampleRate) noexcept
    {
        if (sampleRate <= 0)
        {
            return 0;
        }
        // frames * 10^9 overflows above ~106 days of audio at 48 kHz; split to be safe
        const int64_t seconds = frames / sampleRate;
        const int64_t rest = frames % sampleRate;
        return seconds * NsPerSecond + rest * NsPerSecond / sampleRate;
    }

    int64_t NsToFrames(int64_t ns, int sampleRate) noexcept
    {
        if (sampleRate <= 0)
        {
            return 0;
        }
        const int64_t seconds = ns / NsPerSecond;
        const int64_t rest = ns % NsPerSecond;
        const double frac = static_cast<double>(rest) * sampleRate / static_cast<double>(NsPerSecond);
        return seconds * sampleRate + static_cast<int64_t>(llround(frac));
    }

    int64_t RtpToLocalNs(int64_t anchorLocalNs, uint32_t anchorRtp, uint32_t rtp, int sampleRate) noexcept
    {
        return anchorLocalNs + FramesToNs(RtpDiff(rtp, anchorRtp), sampleRate);
    }

    bool AppendStereoFloat(const uint8_t* const* planes, SampleType type, bool planar, int channels, int frames,
        vector<float>& out)
    {
        if (!planes || channels < 1 || channels > 2 || frames < 0)
        {
            return false;
        }
        for (int c = 0; c < (planar ? channels : 1); ++c)
        {
            if (!planes[c])
            {
                return false;
            }
        }
        const size_t offset = out.size();
        out.resize(offset + static_cast<size_t>(frames) * 2);
        float* dst = out.data() + offset;

        switch (type)
        {
        case SampleType::U8:
            ConvertSamples<uint8_t>(planes, planar, channels, frames, dst,
                [](uint8_t v) { return static_cast<float>(static_cast<int>(v) - 128) * (1.f / 128.f); });
            break;

        case SampleType::S16:
            ConvertSamples<int16_t>(planes, planar, channels, frames, dst,
                [](int16_t v) { return static_cast<float>(v) * (1.f / 32768.f); });
            break;

        case SampleType::S32:
            // 24-bit samples are left aligned (the low byte is zero): exact in a float
            ConvertSamples<int32_t>(planes, planar, channels, frames, dst,
                [](int32_t v) { return static_cast<float>(v) * (1.f / 2147483648.f); });
            break;

        case SampleType::Float:
            ConvertSamples<float>(planes, planar, channels, frames, dst,
                [](float v) { return std::isfinite(v) ? v : 0.f; });
            break;

        case SampleType::Double:
            ConvertSamples<double>(planes, planar, channels, frames, dst,
                [](double v) { return std::isfinite(v) ? static_cast<float>(v) : 0.f; });
            break;

        default:
            out.resize(offset);
            return false;
        }
        return true;
    }

    DriftController::DriftController(int sampleRate) noexcept
        : m_sampleRate(sampleRate > 0 ? sampleRate : 44100)
    {
    }

    void DriftController::Reset() noexcept
    {
        m_windowActive = false;
        m_windowStartNs = 0;
        m_windowMinNs = 0;
        m_windowMaxNs = 0;
        m_hasEstimate = false;
        m_errorNs = 0.;
        m_correcting = false;
        m_credit = 0.;
        m_largeErrorWindows = 0;
    }

    void DriftController::SetSampleRate(int sampleRate) noexcept
    {
        if (sampleRate > 0)
        {
            m_sampleRate = sampleRate;
        }
    }

    void DriftController::AddMeasurement(int64_t nowNs, int64_t errorNs) noexcept
    {
        if (!m_windowActive)
        {
            m_windowActive = true;
            m_windowStartNs = nowNs;
            m_windowMinNs = errorNs;
            m_windowMaxNs = errorNs;
            return;
        }
        m_windowMinNs = min(m_windowMinNs, errorNs);
        m_windowMaxNs = max(m_windowMaxNs, errorNs);

        if (nowNs - m_windowStartNs >= WindowNs)
        {
            CloseWindow();
        }
    }

    void DriftController::CloseWindow() noexcept
    {
        m_windowActive = false;

        // the middle of the range: the measurements scatter by +- half an output period
        const int64_t middleNs = m_windowMinNs + (m_windowMaxNs - m_windowMinNs) / 2;

        if (!m_hasEstimate)
        {
            m_hasEstimate = true;
            m_errorNs = static_cast<double>(middleNs);
        }
        else
        {
            m_errorNs += (static_cast<double>(middleNs) - m_errorNs) * Smoothing;
        }
        if (llabs(middleNs) > ResyncThresholdNs)
        {
            ++m_largeErrorWindows;
        }
        else
        {
            m_largeErrorWindows = 0;
        }
    }

    int64_t DriftController::ErrorNs() const noexcept
    {
        return static_cast<int64_t>(llround(m_errorNs));
    }

    double DriftController::CorrectionPpm() const noexcept
    {
        if (!m_hasEstimate || !m_correcting)
        {
            return 0.;
        }
        const double ppm = m_errorNs / static_cast<double>(NsPerSecond) / TimeConstantS * 1e6;
        const double maxPpm = fabs(m_errorNs) > static_cast<double>(FastBandNs) ? MaxFastPpm : MaxPpm;
        return max(-maxPpm, min(maxPpm, ppm));
    }

    int DriftController::TakeCorrection(int blockFrames) noexcept
    {
        if (!m_hasEstimate || blockFrames <= 0)
        {
            return 0;
        }
        const double magnitude = fabs(m_errorNs);

        if (!m_correcting && magnitude > static_cast<double>(StartBandNs))
        {
            m_correcting = true;
        }
        else if (m_correcting && magnitude < static_cast<double>(DeadBandNs))
        {
            m_correcting = false;
            m_credit = 0.;
        }
        if (!m_correcting)
        {
            return 0;
        }
        m_credit += CorrectionPpm() * 1e-6 * blockFrames;

        const int maxPerBlock = max(1, blockFrames / MinFramesPerCorrection);
        int frames = static_cast<int>(m_credit);   // towards zero
        frames = max(-maxPerBlock, min(maxPerBlock, frames));
        m_credit -= frames;

        if (frames != 0)
        {
            // dropping frames makes the next sample play earlier: the measurements change at once
            const double shiftNs = static_cast<double>(FramesToNs(frames, m_sampleRate));
            m_errorNs -= shiftNs;

            if (m_windowActive)
            {
                m_windowMinNs -= static_cast<int64_t>(llround(shiftNs));
                m_windowMaxNs -= static_cast<int64_t>(llround(shiftNs));
            }
        }
        return frames;
    }

    int ApplyDriftCorrection(vector<float>& block, int channels, int correction)
    {
        if (channels <= 0 || correction == 0)
        {
            return 0;
        }
        const int frames = static_cast<int>(block.size() / static_cast<size_t>(channels));
        const bool drop = correction > 0;

        // each slip needs a window of fade + 2 frames of its own
        constexpr int MaxFade = 64;
        int count = abs(correction);
        count = min(count, frames / 4);

        if (count <= 0)
        {
            return 0;
        }
        const int segment = frames / count;
        const int fade = max(1, min(MaxFade, segment - 3));

        vector<float> out;
        out.reserve((static_cast<size_t>(frames) + static_cast<size_t>(count)) * static_cast<size_t>(channels));

        const auto copy = [&out, &block, channels](int from, int to)
            {
                if (to > from)
                {
                    out.insert(out.end(), block.begin() + static_cast<ptrdiff_t>(from) * channels,
                        block.begin() + static_cast<ptrdiff_t>(to) * channels);
                }
            };
        const auto at = [&block, channels](int frame, int ch) { return block[static_cast<size_t>(frame) * channels + ch]; };

        int src = 0;

        for (int k = 0; k < count; ++k)
        {
            // in the middle of its segment, at least one frame from the start
            const int p = max(1, k * segment + (segment - fade - 1) / 2);

            copy(src, p);

            if (drop)
            {
                // fade frames out of fade + 1 input frames: position p .. p + 1
                for (int i = 0; i < fade; ++i)
                {
                    const float a = (static_cast<float>(i) + 0.5f) / static_cast<float>(fade);

                    for (int c = 0; c < channels; ++c)
                    {
                        out.push_back((1.f - a) * at(p + i, c) + a * at(p + i + 1, c));
                    }
                }
                src = p + fade + 1;
            }
            else
            {
                // fade + 1 frames out of fade input frames: position p .. p - 1
                for (int i = 0; i <= fade; ++i)
                {
                    const float a = (static_cast<float>(i) + 0.5f) / static_cast<float>(fade + 1);

                    for (int c = 0; c < channels; ++c)
                    {
                        out.push_back((1.f - a) * at(p + i, c) + a * at(p + i - 1, c));
                    }
                }
                src = p + fade;
            }
        }
        copy(src, frames);
        block.swap(out);

        return drop ? count : -count;
    }

    void FadeIn(float* samples, int channels, int frames, int fadeFrames) noexcept
    {
        if (!samples || channels <= 0)
        {
            return;
        }
        const int n = min(frames, fadeFrames);

        for (int i = 0; i < n; ++i)
        {
            const float g = static_cast<float>(0.5 - 0.5 * cos(Pi * (i + 0.5) / fadeFrames));

            for (int c = 0; c < channels; ++c)
            {
                samples[static_cast<size_t>(i) * channels + c] *= g;
            }
        }
    }

    void ConcealGap(const vector<float>& previous, int channels, int frames, int fadeFrames, vector<float>& out)
    {
        if (channels <= 0 || frames <= 0)
        {
            return;
        }
        const size_t offset = out.size();
        out.resize(offset + static_cast<size_t>(frames) * channels, 0.f);

        const int previousFrames = static_cast<int>(previous.size() / static_cast<size_t>(channels));
        const int n = min(min(frames, fadeFrames), previousFrames);

        for (int i = 0; i < n; ++i)
        {
            // fades out over "fadeFrames" even if the gap is shorter
            const float g = static_cast<float>(0.5 + 0.5 * cos(Pi * (i + 0.5) / fadeFrames));
            const size_t src = static_cast<size_t>(previousFrames - 1 - i) * channels;

            for (int c = 0; c < channels; ++c)
            {
                out[offset + static_cast<size_t>(i) * channels + c] = previous[src + c] * g;
            }
        }
    }

    optional<SequenceGapDetector::Gap> SequenceGapDetector::OnPacket(uint16_t seq) noexcept
    {
        if (!m_highest.has_value())
        {
            m_highest = seq;
            return nullopt;
        }
        const int16_t d = static_cast<int16_t>(static_cast<uint16_t>(seq - m_highest.value()));

        if (d <= 0)
        {
            // late, resent or duplicate packet
            return nullopt;
        }
        const uint16_t first = static_cast<uint16_t>(m_highest.value() + 1);
        m_highest = seq;

        if (d == 1 || d > MaxGap)
        {
            return nullopt;
        }
        return Gap{ first, static_cast<uint16_t>(d - 1) };
    }

    array<uint8_t, 8> BuildResendRequest(uint16_t first, uint16_t count) noexcept
    {
        // [0x80][0xD5][our sequence number][first missing][count] (not a standard RTCP NACK)
        return { 0x80, 0xD5, 0x00, 0x01,
            static_cast<uint8_t>(first >> 8), static_cast<uint8_t>(first),
            static_cast<uint8_t>(count >> 8), static_cast<uint8_t>(count) };
    }

    bool ParseRealtimeSync(const uint8_t* data, size_t len, RealtimeSync& sync) noexcept
    {
        // [0x80 or 0x90][0xD7][2][4 rtp time][8 network time ns][4 current rtp][8 clock id]
        if (!data || len < 28 || (data[1] & 0x7f) != 0x57)
        {
            return false;
        }
        const uint64_t networkNs = ReadBE64(data + 8);

        // PTP times are < 2^32 s (larger values would overflow the signed arithmetic)
        if (networkNs >= (1ULL << 32) * 1'000'000'000ULL)
        {
            return false;
        }
        sync.rtpTime = ReadBE32(data + 4);
        sync.networkNs = static_cast<int64_t>(networkNs);
        sync.currentRtp = ReadBE32(data + 16);
        sync.clockId = ReadBE64(data + 20);
        return true;
    }
}
