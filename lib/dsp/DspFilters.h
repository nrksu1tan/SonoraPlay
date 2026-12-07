#pragma once

// Building blocks shared by the DSP stages (private to lib/dsp).

#include <cmath>
#include <cstddef>

#if (defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)) && !defined(_M_ARM64EC)
#include <xmmintrin.h>
#define SONORA_DSP_HAS_MXCSR 1
#endif

namespace Dsp
{
namespace Detail
{
    constexpr double Pi = 3.14159265358979323846;

    // most channels a chain handles (AirPlay itself is stereo)
    constexpr int MaxChannels = 32;

    inline double DbToGain(double db) noexcept
    {
        return std::pow(10.0, db / 20.0);
    }

    // Values below -500 dB are inaudible; left alone, a decaying filter state would sink
    // into the denormal range, which is very slow on x86 (FTZ/DAZ cover the hot loops,
    // flushing the states covers everything else, e.g. ARM64).
    constexpr double TinyValue = 1e-25;

    inline double Flushed(double value) noexcept
    {
        return std::fabs(value) < TinyValue ? 0.0 : value;
    }

    // normalized second-order section (a0 == 1); the default is the identity
    struct BiquadCoefs
    {
        double b0{ 1.0 };
        double b1{ 0.0 };
        double b2{ 0.0 };
        double a1{ 0.0 };
        double a2{ 0.0 };
    };

    // direct form I, in double precision: stays well-behaved while the coefficients glide
    // and keeps low bands precise at high sample rates
    struct BiquadState
    {
        double x1{ 0.0 };
        double x2{ 0.0 };
        double y1{ 0.0 };
        double y2{ 0.0 };

        void Clear() noexcept
        {
            x1 = x2 = y1 = y2 = 0.0;
        }

        // flushes tiny values; false if the state isn't finite (it should be cleared then)
        bool Sanitize() noexcept
        {
            if (!std::isfinite(x1) || !std::isfinite(x2) || !std::isfinite(y1) || !std::isfinite(y2))
            {
                return false;
            }
            x1 = Flushed(x1);
            x2 = Flushed(x2);
            y1 = Flushed(y1);
            y2 = Flushed(y2);
            return true;
        }
    };

    inline double Tick(const BiquadCoefs& c, BiquadState& s, double x) noexcept
    {
        const double y = c.b0 * x + c.b1 * s.x1 + c.b2 * s.x2 - c.a1 * s.y1 - c.a2 * s.y2;
        s.x2 = s.x1;
        s.x1 = x;
        s.y2 = s.y1;
        s.y1 = y;
        return y;
    }

    // Linear interpolation of two stable sections stays stable: the stability region
    // of (a1, a2) is a triangle, which is convex.
    inline BiquadCoefs Lerp(const BiquadCoefs& from, const BiquadCoefs& to, double t) noexcept
    {
        BiquadCoefs c;
        c.b0 = from.b0 + (to.b0 - from.b0) * t;
        c.b1 = from.b1 + (to.b1 - from.b1) * t;
        c.b2 = from.b2 + (to.b2 - from.b2) * t;
        c.a1 = from.a1 + (to.a1 - from.a1) * t;
        c.a2 = from.a2 + (to.a2 - from.a2) * t;
        return c;
    }

    // |H(e^jw)|^2, given phi = sin^2(w / 2). This form stays precise at very low
    // frequencies, where the cos(w) form cancels catastrophically (31 Hz at 192 kHz).
    inline double MagnitudeSquared(const BiquadCoefs& c, double phi) noexcept
    {
        const double b = c.b0 + c.b1 + c.b2;
        const double a = 1.0 + c.a1 + c.a2;
        const double num = b * b - 4.0 * phi * (c.b0 * c.b1 + 4.0 * c.b0 * c.b2 + c.b1 * c.b2)
            + 16.0 * phi * phi * c.b0 * c.b2;
        const double den = a * a - 4.0 * phi * (c.a1 + 4.0 * c.a2 + c.a1 * c.a2)
            + 16.0 * phi * phi * c.a2;
        return den > 0.0 ? num / den : 1.0;
    }

    // RBJ "Audio EQ Cookbook" peaking filter; the bandwidth in octaves is measured
    // between the half-gain (in dB) points, with the bilinear-warping correction
    inline BiquadCoefs Peaking(double sampleRate, double freq, double gainDb, double octaves) noexcept
    {
        const double a = std::pow(10.0, gainDb / 40.0);
        const double w0 = 2.0 * Pi * freq / sampleRate;
        const double sn = std::sin(w0);
        const double cs = std::cos(w0);
        const double alpha = sn * std::sinh(std::log(2.0) / 2.0 * octaves * w0 / sn);
        const double a0 = 1.0 + alpha / a;

        BiquadCoefs c;
        c.b0 = (1.0 + alpha * a) / a0;
        c.b1 = (-2.0 * cs) / a0;
        c.b2 = (1.0 - alpha * a) / a0;
        c.a1 = c.b1;
        c.a2 = (1.0 - alpha / a) / a0;
        return c;
    }

    // ITU-R BS.1770 K-weighting at any sample rate: the 48 kHz reference filters
    // re-derived from their analog prototypes (the same approach as libebur128)
    inline void KWeighting(double sampleRate, BiquadCoefs& shelf, BiquadCoefs& highPass) noexcept
    {
        {
            // stage 1: high shelf, about +4 dB above 2 kHz (the acoustic effect of the head)
            const double f0 = 1681.974450955533;
            const double gainDb = 3.999843853973347;
            const double q = 0.7071752369554196;
            const double k = std::tan(Pi * f0 / sampleRate);
            const double vh = std::pow(10.0, gainDb / 20.0);
            const double vb = std::pow(vh, 0.4996667741545416);
            const double a0 = 1.0 + k / q + k * k;
            shelf.b0 = (vh + vb * k / q + k * k) / a0;
            shelf.b1 = 2.0 * (k * k - vh) / a0;
            shelf.b2 = (vh - vb * k / q + k * k) / a0;
            shelf.a1 = 2.0 * (k * k - 1.0) / a0;
            shelf.a2 = (1.0 - k / q + k * k) / a0;
        }
        {
            // stage 2: "RLB" high-pass around 38 Hz
            const double f0 = 38.13547087602444;
            const double q = 0.5003270373238773;
            const double k = std::tan(Pi * f0 / sampleRate);
            const double a0 = 1.0 + k / q + k * k;
            highPass.b0 = 1.0;
            highPass.b1 = -2.0;
            highPass.b2 = 1.0;
            highPass.a1 = 2.0 * (k * k - 1.0) / a0;
            highPass.a2 = (1.0 - k / q + k * k) / a0;
        }
    }

    // flush-to-zero / denormals-are-zero for the duration of a Process() call (x86/x64)
    class DenormalGuard
    {
    public:
#ifdef SONORA_DSP_HAS_MXCSR
        DenormalGuard() noexcept
            : m_saved(_mm_getcsr())
        {
            _mm_setcsr(m_saved | 0x8040u);  // FTZ (bit 15) | DAZ (bit 6)
        }

        ~DenormalGuard()
        {
            _mm_setcsr(m_saved);
        }
#else
        DenormalGuard() noexcept = default;
#endif
        DenormalGuard(const DenormalGuard&) = delete;
        DenormalGuard& operator=(const DenormalGuard&) = delete;

#ifdef SONORA_DSP_HAS_MXCSR
    private:
        unsigned int m_saved;
#endif
    };
}
}
