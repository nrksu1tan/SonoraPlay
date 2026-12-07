#include "audio/Resampler.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(_M_X64) || defined(_M_AMD64) || defined(__x86_64__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1) || defined(__SSE__)
#define AUDIOOUT_SSE 1
#include <xmmintrin.h>
#endif

using namespace std;

namespace AudioOut
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        constexpr double StopbandDb = 120.0;
        constexpr double PassbandFraction = 0.4535;    // of the lower sample rate: 20 kHz at 44.1 kHz
        constexpr uint64_t MaxExactPhases = 1024;
        constexpr uint64_t InterpolatedPhases = 512;
        constexpr size_t MaxHalfTaps = 512;

        uint64_t Gcd(uint64_t a, uint64_t b) noexcept
        {
            while (b)
            {
                const uint64_t t = a % b;
                a = b;
                b = t;
            }
            return a;
        }

        // modified Bessel function of the first kind, order 0
        double BesselI0(double x) noexcept
        {
            double sum = 1.0;
            double term = 1.0;

            for (int k = 1; k < 500; ++k)
            {
                const double f = x / (2.0 * k);
                term *= f * f;
                sum += term;

                if (term < 1e-17 * sum)
                {
                    break;
                }
            }
            return sum;
        }

        // n is a multiple of 4
        inline float Dot(const float* a, const float* b, size_t n) noexcept
        {
#ifdef AUDIOOUT_SSE
            __m128 acc0 = _mm_setzero_ps();
            __m128 acc1 = _mm_setzero_ps();
            size_t i = 0;

            for (; i + 8 <= n; i += 8)
            {
                acc0 = _mm_add_ps(acc0, _mm_mul_ps(_mm_loadu_ps(a + i), _mm_loadu_ps(b + i)));
                acc1 = _mm_add_ps(acc1, _mm_mul_ps(_mm_loadu_ps(a + i + 4), _mm_loadu_ps(b + i + 4)));
            }
            for (; i < n; i += 4)
            {
                acc0 = _mm_add_ps(acc0, _mm_mul_ps(_mm_loadu_ps(a + i), _mm_loadu_ps(b + i)));
            }
            acc0 = _mm_add_ps(acc0, acc1);

            float t[4];
            _mm_storeu_ps(t, acc0);
            return (t[0] + t[1]) + (t[2] + t[3]);
#else
            float s0 = 0.f, s1 = 0.f, s2 = 0.f, s3 = 0.f;

            for (size_t i = 0; i < n; i += 4)
            {
                s0 += a[i] * b[i];
                s1 += a[i + 1] * b[i + 1];
                s2 += a[i + 2] * b[i + 2];
                s3 += a[i + 3] * b[i + 3];
            }
            return (s0 + s1) + (s2 + s3);
#endif
        }
    }

    bool Resampler::Configure(uint32_t inRate, uint32_t outRate, int channels, size_t maxPushFrames)
    {
        m_active = false;

        if (inRate == 0 || outRate == 0 || channels < 1)
        {
            return false;
        }
        m_inRate = inRate;
        m_outRate = outRate;
        m_channels = channels;

        if (inRate == outRate)
        {
            m_table.clear();
            m_history.clear();
            return true;
        }
        const uint64_t g = Gcd(inRate, outRate);
        m_L = outRate / g;
        m_M = inRate / g;
        m_phases = m_L <= MaxExactPhases ? m_L : InterpolatedPhases;

        // Kaiser design: transition band from the passband edge to the lower Nyquist frequency
        const double minRate = static_cast<double>(min(inRate, outRate));
        const double passEdge = PassbandFraction * minRate;
        const double stopEdge = 0.5 * minRate;
        const double transition = (stopEdge - passEdge) / inRate;     // relative to the input rate
        const double cutoff = 0.5 * (passEdge + stopEdge) / inRate;
        const double length = (StopbandDb - 7.95) / (14.357 * transition);
        const double beta = 0.1102 * (StopbandDb - 8.7);

        m_half = min(max<size_t>(static_cast<size_t>(ceil(length / 2.0)), 8), MaxHalfTaps);
        m_taps = 2 * m_half;
        m_stride = (m_taps + 3) & ~static_cast<size_t>(3);

        try
        {
            m_table.assign(static_cast<size_t>(m_phases + 1) * m_stride, 0.f);

            const double i0Beta = BesselI0(beta);
            const double h = static_cast<double>(m_half);

            for (uint64_t p = 0; p <= m_phases; ++p)
            {
                const double phase = static_cast<double>(p) / static_cast<double>(m_phases);
                float* row = m_table.data() + static_cast<size_t>(p) * m_stride;

                for (size_t j = 0; j < m_taps; ++j)
                {
                    // distance of tap j from the output position, in input frames
                    const double u = static_cast<double>(j) - (h - 1.0) - phase;
                    const double x = 2.0 * cutoff * u;
                    const double sinc = fabs(x) < 1e-12 ? 1.0 : sin(Pi * x) / (Pi * x);
                    const double r = u / h;
                    const double window = fabs(r) <= 1.0 ? BesselI0(beta * sqrt(max(0.0, 1.0 - r * r))) / i0Beta : 0.0;

                    row[j] = static_cast<float>(2.0 * cutoff * sinc * window);
                }
            }
            // the padded taps read up to 3 frames beyond the history
            m_capacity = m_taps + maxPushFrames + 64;
            m_history.assign(static_cast<size_t>(m_channels) * (m_capacity + 4), 0.f);
        }
        catch (...)
        {
            m_table.clear();
            m_history.clear();
            return false;
        }
        m_active = true;
        Reset();
        return true;
    }

    void Resampler::Reset() noexcept
    {
        if (!m_active)
        {
            return;
        }
        fill(m_history.begin(), m_history.end(), 0.f);

        // the first output frame is centered on the first input frame: H - 1 frames of silence before it
        m_count = m_half - 1;
        m_pos = 0;
        m_rem = 0;
    }

    size_t Resampler::InputFramesFor(size_t outFrames) const noexcept
    {
        if (!m_active || outFrames == 0)
        {
            return 0;
        }
        const uint64_t rem = m_rem + static_cast<uint64_t>(outFrames - 1) * m_M;
        const uint64_t lastPos = m_pos + rem / m_L;
        const uint64_t needed = lastPos + m_taps;
        return needed > m_count ? static_cast<size_t>(needed - m_count) : 0;
    }

    size_t Resampler::FreeInputFrames() const noexcept
    {
        if (!m_active)
        {
            return 0;
        }
        // Push() compacts first
        return m_capacity - (m_count - m_pos);
    }

    void Resampler::Compact() noexcept
    {
        if (m_pos == 0)
        {
            return;
        }
        const size_t keep = m_count - m_pos;
        const size_t stride = m_capacity + 4;

        for (int c = 0; c < m_channels; ++c)
        {
            float* base = m_history.data() + c * stride;
            memmove(base, base + m_pos, keep * sizeof(float));
        }
        m_count = keep;
        m_pos = 0;
    }

    size_t Resampler::Push(const float* interleaved, size_t frames) noexcept
    {
        if (!m_active || !frames)
        {
            return 0;
        }
        if (m_capacity - m_count < frames)
        {
            Compact();
        }
        const size_t n = min(frames, m_capacity - m_count);
        const size_t stride = m_capacity + 4;

        for (int c = 0; c < m_channels; ++c)
        {
            float* dst = m_history.data() + c * stride + m_count;

            for (size_t f = 0; f < n; ++f)
            {
                dst[f] = interleaved[f * m_channels + c];
            }
        }
        m_count += n;
        return n;
    }

    size_t Resampler::Pull(float* interleaved, size_t maxFrames) noexcept
    {
        if (!m_active)
        {
            return 0;
        }
        const size_t stride = m_capacity + 4;
        size_t produced = 0;

        while (produced < maxFrames && m_pos + m_taps <= m_count)
        {
            const uint64_t scaled = m_rem * m_phases;
            const uint64_t row = scaled / m_L;
            const uint64_t frac = scaled % m_L;
            const float* c0 = m_table.data() + static_cast<size_t>(row) * m_stride;
            float* out = interleaved + produced * m_channels;

            if (frac == 0)
            {
                for (int c = 0; c < m_channels; ++c)
                {
                    out[c] = Dot(c0, m_history.data() + c * stride + m_pos, m_stride);
                }
            }
            else
            {
                // between two phases of the table
                const float w = static_cast<float>(static_cast<double>(frac) / static_cast<double>(m_L));
                const float* c1 = c0 + m_stride;

                for (int c = 0; c < m_channels; ++c)
                {
                    const float* x = m_history.data() + c * stride + m_pos;
                    const float y0 = Dot(c0, x, m_stride);
                    const float y1 = Dot(c1, x, m_stride);
                    out[c] = y0 + w * (y1 - y0);
                }
            }
            ++produced;

            m_rem += m_M;
            m_pos += static_cast<size_t>(m_rem / m_L);
            m_rem %= m_L;
        }
        return produced;
    }

    double Resampler::BufferedInputFrames() const noexcept
    {
        if (!m_active)
        {
            return 0.;
        }
        // the next output frame is centered on history frame m_pos + H - 1 + m_rem / L
        const double center = static_cast<double>(m_pos) + static_cast<double>(m_half) - 1.0 +
            static_cast<double>(m_rem) / static_cast<double>(m_L);
        const double buffered = static_cast<double>(m_count) - center;
        return buffered > 0. ? buffered : 0.;
    }
}
