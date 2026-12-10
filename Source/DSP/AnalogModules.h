#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <atomic>

#if defined(__ARM_NEON) || defined(__aarch64__)
 #include <arm_neon.h>
 #define SHANGRILA_USE_NEON 1
#elif defined(__SSE__) || defined(_M_X64)
 #include <xmmintrin.h>
 #define SHANGRILA_USE_SSE 1
#endif

//==============================================================================
// Vector SIMD Portable de 4 floats (Apple Silicon NEON / x86 SSE / Fallback)
// Usado por HadamardFDN (8 lineas = 2 registros SIMD de 4 canales en paralelo)
//==============================================================================
namespace Simd4
{
#if defined(SHANGRILA_USE_NEON)
    struct Float4
    {
        float32x4_t v;

        static inline Float4 set1 (float x) noexcept                    { return { vdupq_n_f32 (x) }; }
        static inline Float4 set (float a, float b, float c, float d) noexcept
        {
            alignas(16) const float tmp[4] { a, b, c, d };
            return { vld1q_f32 (tmp) };
        }
        static inline Float4 load (const float* p) noexcept             { return { vld1q_f32 (p) }; }
        inline void store (float* p) const noexcept                     { vst1q_f32 (p, v); }

        static inline Float4 add (Float4 a, Float4 b) noexcept          { return { vaddq_f32 (a.v, b.v) }; }
        static inline Float4 sub (Float4 a, Float4 b) noexcept          { return { vsubq_f32 (a.v, b.v) }; }
        static inline Float4 mul (Float4 a, Float4 b) noexcept          { return { vmulq_f32 (a.v, b.v) }; }
        static inline Float4 fma (Float4 a, Float4 b, Float4 c) noexcept{ return { vfmaq_f32 (c.v, a.v, b.v) }; }
        static inline Float4 abs (Float4 a) noexcept                    { return { vabsq_f32 (a.v) }; }
        static inline Float4 selectGe (Float4 lhs, Float4 rhs, Float4 ifGe, Float4 ifLt) noexcept
        {
            return { vbslq_f32 (vcgeq_f32 (lhs.v, rhs.v), ifGe.v, ifLt.v) };
        }
    };
#elif defined(SHANGRILA_USE_SSE)
    struct Float4
    {
        __m128 v;

        static inline Float4 set1 (float x) noexcept                    { return { _mm_set1_ps (x) }; }
        static inline Float4 set (float a, float b, float c, float d) noexcept
        {
            return { _mm_set_ps (d, c, b, a) };
        }
        static inline Float4 load (const float* p) noexcept             { return { _mm_loadu_ps (p) }; }
        inline void store (float* p) const noexcept                     { _mm_storeu_ps (p, v); }

        static inline Float4 add (Float4 a, Float4 b) noexcept          { return { _mm_add_ps (a.v, b.v) }; }
        static inline Float4 sub (Float4 a, Float4 b) noexcept          { return { _mm_sub_ps (a.v, b.v) }; }
        static inline Float4 mul (Float4 a, Float4 b) noexcept          { return { _mm_mul_ps (a.v, b.v) }; }
        static inline Float4 fma (Float4 a, Float4 b, Float4 c) noexcept{ return { _mm_add_ps (_mm_mul_ps (a.v, b.v), c.v) }; }
        static inline Float4 abs (Float4 a) noexcept                    { return { _mm_andnot_ps (_mm_set1_ps (-0.0f), a.v) }; }
        static inline Float4 selectGe (Float4 lhs, Float4 rhs, Float4 ifGe, Float4 ifLt) noexcept
        {
            const __m128 m = _mm_cmpge_ps (lhs.v, rhs.v);
            return { _mm_or_ps (_mm_and_ps (m, ifGe.v), _mm_andnot_ps (m, ifLt.v)) };
        }
    };
#else
    struct Float4
    {
        alignas(16) float v[4];

        static inline Float4 set1 (float x) noexcept                    { return {{ x, x, x, x }}; }
        static inline Float4 set (float a, float b, float c, float d) noexcept { return {{ a, b, c, d }}; }
        static inline Float4 load (const float* p) noexcept             { return {{ p[0], p[1], p[2], p[3] }}; }
        inline void store (float* p) const noexcept                     { p[0] = v[0]; p[1] = v[1]; p[2] = v[2]; p[3] = v[3]; }

        static inline Float4 add (Float4 a, Float4 b) noexcept          { return {{ a.v[0]+b.v[0], a.v[1]+b.v[1], a.v[2]+b.v[2], a.v[3]+b.v[3] }}; }
        static inline Float4 sub (Float4 a, Float4 b) noexcept          { return {{ a.v[0]-b.v[0], a.v[1]-b.v[1], a.v[2]-b.v[2], a.v[3]-b.v[3] }}; }
        static inline Float4 mul (Float4 a, Float4 b) noexcept          { return {{ a.v[0]*b.v[0], a.v[1]*b.v[1], a.v[2]*b.v[2], a.v[3]*b.v[3] }}; }
        static inline Float4 fma (Float4 a, Float4 b, Float4 c) noexcept{ return {{ a.v[0]*b.v[0]+c.v[0], a.v[1]*b.v[1]+c.v[1], a.v[2]*b.v[2]+c.v[2], a.v[3]*b.v[3]+c.v[3] }}; }
        static inline Float4 abs (Float4 a) noexcept                    { return {{ std::abs(a.v[0]), std::abs(a.v[1]), std::abs(a.v[2]), std::abs(a.v[3]) }}; }
        static inline Float4 selectGe (Float4 lhs, Float4 rhs, Float4 ifGe, Float4 ifLt) noexcept
        {
            return {{ lhs.v[0] >= rhs.v[0] ? ifGe.v[0] : ifLt.v[0],
                      lhs.v[1] >= rhs.v[1] ? ifGe.v[1] : ifLt.v[1],
                      lhs.v[2] >= rhs.v[2] ? ifGe.v[2] : ifLt.v[2],
                      lhs.v[3] >= rhs.v[3] ? ifGe.v[3] : ifLt.v[3] }};
        }
    };
#endif

    inline Float4 fastSin4 (Float4 phaseRad) noexcept
    {
        constexpr float pi    = juce::MathConstants<float>::pi;
        constexpr float twoPi = juce::MathConstants<float>::twoPi;
        const Float4 piV    = Float4::set1 (pi);
        const Float4 twoPiV = Float4::set1 (twoPi);
        const Float4 p = Float4::selectGe (phaseRad, piV, Float4::sub (phaseRad, twoPiV), phaseRad);

        const Float4 B = Float4::set1 (4.0f / pi);
        const Float4 C = Float4::set1 (-4.0f / (pi * pi));
        const Float4 P = Float4::set1 (0.225f);

        const Float4 y = Float4::fma (Float4::mul (C, p), Float4::abs (p), Float4::mul (B, p));
        return Float4::fma (P, Float4::sub (Float4::mul (y, Float4::abs (y)), y), y);
    }
}

namespace AnalogDspFast
{
    inline float fastTanh (float x) noexcept
    {
        const float xc = std::clamp (x, -3.0f, 3.0f);
        const float x2 = xc * xc;
        return xc * (27.0f + x2) / (27.0f + 9.0f * x2);
    }

    inline float fastAtan (float x) noexcept
    {
        const float ax = std::abs (x);
        if (ax <= 1.0f)
            return x / (1.0f + 0.28125f * x * x);
        constexpr float halfPi = juce::MathConstants<float>::halfPi;
        const float inv = x / (x * x + 0.28125f);
        return (x > 0.0f ? halfPi : -halfPi) - inv;
    }

    inline float fastSin (float phaseRad) noexcept
    {
        constexpr float pi    = juce::MathConstants<float>::pi;
        constexpr float twoPi = juce::MathConstants<float>::twoPi;
        const float p = (phaseRad <= pi) ? phaseRad : (phaseRad - twoPi);

        constexpr float B = 4.0f / pi;
        constexpr float C = -4.0f / (pi * pi);
        constexpr float P = 0.225f;
        const float y = B * p + C * p * std::abs (p);
        return P * (y * std::abs (y) - y) + y;
    }

    inline float fastLog2 (float x) noexcept
    {
        const float xc = std::max (x, 1.0e-12f);
        std::uint32_t bits = 0;
        std::memcpy (&bits, &xc, sizeof (bits));
        const float expPart = static_cast<float> (static_cast<std::int32_t> (bits >> 23) - 127);
        bits = (bits & 0x007fffffu) | 0x3f800000u;
        float m = 1.0f;
        std::memcpy (&m, &bits, sizeof (m));
        const float f = m - 1.0f;
        return expPart + f * (1.4425449f + f * (-0.7181452f + f * (0.4575491f + f * (-0.2779053f + f * 0.0961797f))));
    }

    inline float fastExp2 (float x) noexcept
    {
        const float xc = std::clamp (x, -120.0f, 120.0f);
        const float fl = std::floor (xc);
        const int k = static_cast<int> (fl);
        const float f = xc - fl;
        const float p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0111222f)));
        const std::uint32_t scaleBits = static_cast<std::uint32_t> (k + 127) << 23;
        float scale = 1.0f;
        std::memcpy (&scale, &scaleBits, sizeof (scale));
        return p * scale;
    }

    inline float fastGainToDb (float lin) noexcept
    {
        return 6.020599913f * fastLog2 (std::max (lin, 1.0e-6f));
    }

    inline float fastDbToGain (float db) noexcept
    {
        return fastExp2 (std::clamp (db, -120.0f, 36.0f) * 0.1660964047f);
    }
}

//==============================================================================
// Filtro Biquad Estereo (v2.0 — Procesamiento por bloques en registros CPU)
//==============================================================================
class StereoBiquad
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        reset();
    }

    void reset()
    {
        z1 = { 0.0f, 0.0f };
        z2 = { 0.0f, 0.0f };
    }

    bool isActive() const noexcept { return active; }

    void setBypass() { active = false; b0 = 1.0f; b1 = b2 = a1 = a2 = 0.0f; }

    void setHighPass (float freq, float q = 0.7071f)
    {
        active = true;
        freq = std::clamp (freq, 18.0f, static_cast<float> (sr * 0.45));
        const float w0 = juce::MathConstants<float>::twoPi * freq / static_cast<float> (sr);
        const float cosw = std::cos (w0);
        const float alpha = std::sin (w0) / (2.0f * q);
        setNormalized ((1.0f + cosw) * 0.5f, -(1.0f + cosw), (1.0f + cosw) * 0.5f,
                       1.0f + alpha, -2.0f * cosw, 1.0f - alpha);
    }

    void setLowPass (float freq, float q = 0.7071f)
    {
        active = true;
        freq = std::clamp (freq, 40.0f, static_cast<float> (sr * 0.45));
        const float w0 = juce::MathConstants<float>::twoPi * freq / static_cast<float> (sr);
        const float cosw = std::cos (w0);
        const float alpha = std::sin (w0) / (2.0f * q);
        setNormalized ((1.0f - cosw) * 0.5f, 1.0f - cosw, (1.0f - cosw) * 0.5f,
                       1.0f + alpha, -2.0f * cosw, 1.0f - alpha);
    }

    void setBandPass (float freq, float q = 1.0f)
    {
        active = true;
        freq = std::clamp (freq, 30.0f, static_cast<float> (sr * 0.45));
        const float w0 = juce::MathConstants<float>::twoPi * freq / static_cast<float> (sr);
        const float cosw = std::cos (w0);
        const float alpha = std::sin (w0) / (2.0f * std::max (0.15f, q));
        setNormalized (alpha, 0.0f, -alpha,
                       1.0f + alpha, -2.0f * cosw, 1.0f - alpha);
    }

    void setPeak (float freq, float gainDb, float q = 1.0f)
    {
        if (std::abs (gainDb) < 0.01f) { setBypass(); return; }
        active = true;
        freq = std::clamp (freq, 20.0f, static_cast<float> (sr * 0.45));
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float w0 = juce::MathConstants<float>::twoPi * freq / static_cast<float> (sr);
        const float cosw = std::cos (w0);
        const float alpha = std::sin (w0) / (2.0f * q);
        setNormalized (1.0f + alpha * A, -2.0f * cosw, 1.0f - alpha * A,
                       1.0f + alpha / A, -2.0f * cosw, 1.0f - alpha / A);
    }

    void setLowShelf (float freq, float gainDb)
    {
        if (std::abs (gainDb) < 0.01f) { setBypass(); return; }
        active = true;
        freq = std::clamp (freq, 20.0f, static_cast<float> (sr * 0.45));
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float w0 = juce::MathConstants<float>::twoPi * freq / static_cast<float> (sr);
        const float cosw = std::cos (w0);
        const float sq = std::sqrt (2.0f * A) * std::sin (w0);
        setNormalized (A * ((A + 1.0f) - (A - 1.0f) * cosw + sq),
                       2.0f * A * ((A - 1.0f) - (A + 1.0f) * cosw),
                       A * ((A + 1.0f) - (A - 1.0f) * cosw - sq),
                       (A + 1.0f) + (A - 1.0f) * cosw + sq,
                       -2.0f * ((A - 1.0f) + (A + 1.0f) * cosw),
                       (A + 1.0f) + (A - 1.0f) * cosw - sq);
    }

    void setHighShelf (float freq, float gainDb)
    {
        if (std::abs (gainDb) < 0.01f) { setBypass(); return; }
        active = true;
        freq = std::clamp (freq, 20.0f, static_cast<float> (sr * 0.45));
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float w0 = juce::MathConstants<float>::twoPi * freq / static_cast<float> (sr);
        const float cosw = std::cos (w0);
        const float sq = std::sqrt (2.0f * A) * std::sin (w0);
        setNormalized (A * ((A + 1.0f) + (A - 1.0f) * cosw + sq),
                       -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cosw),
                       A * ((A + 1.0f) + (A - 1.0f) * cosw - sq),
                       (A + 1.0f) - (A - 1.0f) * cosw + sq,
                       2.0f * ((A - 1.0f) - (A + 1.0f) * cosw),
                       (A + 1.0f) - (A - 1.0f) * cosw - sq);
    }

    inline float processSample (int ch, float x) noexcept
    {
        if (! active) return x;
        const auto c = static_cast<size_t> (ch & 1);
        const float y = b0 * x + z1[c];
        z1[c] = b1 * x - a1 * y + z2[c];
        z2[c] = b2 * x - a2 * y;
        return y;
    }

    inline void processChannelBlock (int ch, float* data, int numSamples) noexcept
    {
        if (! active) return;
        const auto c = static_cast<size_t> (ch & 1);
        const float lb0 = b0, lb1 = b1, lb2 = b2, la1 = a1, la2 = a2;
        float lz1 = z1[c], lz2 = z2[c];

        for (int i = 0; i < numSamples; ++i)
        {
            const float x = data[i];
            const float y = lb0 * x + lz1;
            lz1 = lb1 * x - la1 * y + lz2;
            lz2 = lb2 * x - la2 * y;
            data[i] = y;
        }

        z1[c] = lz1;
        z2[c] = lz2;
    }

    inline void processStereoBlock (float* L, float* R, int numSamples) noexcept
    {
        if (! active) return;
        const float lb0 = b0, lb1 = b1, lb2 = b2, la1 = a1, la2 = a2;
        float z1L = z1[0], z2L = z2[0];
        float z1R = z1[1], z2R = z2[1];

        for (int i = 0; i < numSamples; ++i)
        {
            const float xL = L[i];
            const float yL = lb0 * xL + z1L;
            z1L = lb1 * xL - la1 * yL + z2L;
            z2L = lb2 * xL - la2 * yL;
            L[i] = yL;

            const float xR = R[i];
            const float yR = lb0 * xR + z1R;
            z1R = lb1 * xR - la1 * yR + z2R;
            z2R = lb2 * xR - la2 * yR;
            R[i] = yR;
        }

        z1[0] = z1L; z2[0] = z2L;
        z1[1] = z1R; z2[1] = z2R;
    }

    void processBuffer (juce::AudioBuffer<float>& buffer) noexcept
    {
        if (! active) return;
        const int numCh = std::min (2, buffer.getNumChannels());
        const int numSamples = buffer.getNumSamples();
        if (numCh == 2)
        {
            processStereoBlock (buffer.getWritePointer (0), buffer.getWritePointer (1), numSamples);
            return;
        }
        if (numCh == 1)
        {
            auto* data = buffer.getWritePointer (0);
            const float lb0 = b0, lb1 = b1, lb2 = b2, la1 = a1, la2 = a2;
            float z1L = z1[0], z2L = z2[0];
            for (int i = 0; i < numSamples; ++i)
            {
                const float x = data[i];
                const float y = lb0 * x + z1L;
                z1L = lb1 * x - la1 * y + z2L;
                z2L = lb2 * x - la2 * y;
                data[i] = y;
            }
            z1[0] = z1L; z2[0] = z2L;
        }
    }

private:
    void setNormalized (float nb0, float nb1, float nb2, float na0, float na1, float na2)
    {
        const float inv = 1.0f / na0;
        b0 = nb0 * inv; b1 = nb1 * inv; b2 = nb2 * inv;
        a1 = na1 * inv; a2 = na2 * inv;
    }

    double sr = 44100.0;
    bool active = false;
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    std::array<float, 2> z1 { 0.0f, 0.0f };
    std::array<float, 2> z2 { 0.0f, 0.0f };
};

//==============================================================================
// Filtro TPT State Variable Filter (v2.0 — Bloques sin ramas en registros CPU)
//==============================================================================
class TptSvfStereo
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        reset();
    }

    void reset()
    {
        ic1eq = { 0.0f, 0.0f };
        ic2eq = { 0.0f, 0.0f };
        hp1State = { 0.0f, 0.0f };
    }

    bool isActive() const noexcept { return active; }

    void setBypass()
    {
        active = false;
        thirdOrderHp = false;
    }

    void setHighPass (float freq, float q = 0.7071f, bool is18dB = false)
    {
        active = true;
        thirdOrderHp = is18dB;
        freq = std::clamp (freq, 18.0f, static_cast<float> (sr * 0.44));
        const float g = std::tan (juce::MathConstants<float>::pi * freq / static_cast<float> (sr));
        const float k = 1.0f / std::max (0.1f, q);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        m0 = 1.0f; m1 = -k; m2 = -1.0f;
        hp1Coeff = g / (1.0f + g);
    }

    void setBell (float freq, float gainDb, float q = 1.0f)
    {
        if (std::abs (gainDb) < 0.01f) { setBypass(); return; }
        active = true;
        thirdOrderHp = false;
        freq = std::clamp (freq, 20.0f, static_cast<float> (sr * 0.44));
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float g = std::tan (juce::MathConstants<float>::pi * freq / static_cast<float> (sr));
        const float k = 1.0f / (std::max (0.1f, q) * A);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        m0 = 1.0f; m1 = k * (A * A - 1.0f); m2 = 0.0f;
    }

    void setLowShelf (float freq, float gainDb, float q = 0.7071f)
    {
        if (std::abs (gainDb) < 0.01f) { setBypass(); return; }
        active = true;
        thirdOrderHp = false;
        freq = std::clamp (freq, 20.0f, static_cast<float> (sr * 0.44));
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float g = std::tan (juce::MathConstants<float>::pi * freq / static_cast<float> (sr)) / std::sqrt (A);
        const float k = 1.0f / std::max (0.25f, q);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        m0 = 1.0f; m1 = k * (A - 1.0f); m2 = (A * A - 1.0f);
    }

    void setHighShelf (float freq, float gainDb, float q = 0.7071f)
    {
        if (std::abs (gainDb) < 0.01f) { setBypass(); return; }
        active = true;
        thirdOrderHp = false;
        freq = std::clamp (freq, 20.0f, static_cast<float> (sr * 0.44));
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float g = std::tan (juce::MathConstants<float>::pi * freq / static_cast<float> (sr)) * std::sqrt (A);
        const float k = 1.0f / std::max (0.25f, q);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        m0 = A * A; m1 = k * (1.0f - A) * A; m2 = (1.0f - A * A);
    }

    inline float processSample (int ch, float v0) noexcept
    {
        if (! active) return v0;
        const auto c = static_cast<size_t> (ch & 1);

        const float v3 = v0 - ic2eq[c];
        const float v1 = a1 * ic1eq[c] + a2 * v3;
        const float v2 = ic2eq[c] + a2 * ic1eq[c] + a3 * v3;
        ic1eq[c] = 2.0f * v1 - ic1eq[c];
        ic2eq[c] = 2.0f * v2 - ic2eq[c];

        float out = m0 * v0 + m1 * v1 + m2 * v2;

        if (thirdOrderHp)
        {
            const float lp = hp1State[c] + hp1Coeff * (out - hp1State[c]);
            hp1State[c] = 2.0f * lp - hp1State[c];
            out -= lp;
        }
        return out;
    }

    inline void processMonoBlock (float* buf, int numSamples) noexcept
    {
        if (! active) return;

        const float la1 = a1, la2 = a2, la3 = a3;
        const float lm0 = m0, lm1 = m1, lm2 = m2;
        float ic1 = ic1eq[0], ic2 = ic2eq[0];

        if (! thirdOrderHp)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float v0 = buf[i];
                const float v3 = v0 - ic2;
                const float v1 = la1 * ic1 + la2 * v3;
                const float v2 = ic2 + la2 * ic1 + la3 * v3;
                ic1 = 2.0f * v1 - ic1;
                ic2 = 2.0f * v2 - ic2;
                buf[i] = lm0 * v0 + lm1 * v1 + lm2 * v2;
            }
        }
        else
        {
            const float lhp1 = hp1Coeff;
            float hp = hp1State[0];
            for (int i = 0; i < numSamples; ++i)
            {
                const float v0 = buf[i];
                const float v3 = v0 - ic2;
                const float v1 = la1 * ic1 + la2 * v3;
                const float v2 = ic2 + la2 * ic1 + la3 * v3;
                ic1 = 2.0f * v1 - ic1;
                ic2 = 2.0f * v2 - ic2;
                const float out = lm0 * v0 + lm1 * v1 + lm2 * v2;
                const float lp  = hp + lhp1 * (out - hp);
                hp = 2.0f * lp - hp;
                buf[i] = out - lp;
            }
            hp1State[0] = hp;
        }

        ic1eq[0] = ic1;
        ic2eq[0] = ic2;
    }

    inline void processStereoBlock (float* L, float* R, int numSamples) noexcept
    {
        if (! active) return;

        const float la1 = a1, la2 = a2, la3 = a3;
        const float lm0 = m0, lm1 = m1, lm2 = m2;
        float ic1L = ic1eq[0], ic2L = ic2eq[0];
        float ic1R = ic1eq[1], ic2R = ic2eq[1];

        if (! thirdOrderHp)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float v0L = L[i];
                const float v3L = v0L - ic2L;
                const float v1L = la1 * ic1L + la2 * v3L;
                const float v2L = ic2L + la2 * ic1L + la3 * v3L;
                ic1L = 2.0f * v1L - ic1L;
                ic2L = 2.0f * v2L - ic2L;
                L[i] = lm0 * v0L + lm1 * v1L + lm2 * v2L;

                const float v0R = R[i];
                const float v3R = v0R - ic2R;
                const float v1R = la1 * ic1R + la2 * v3R;
                const float v2R = ic2R + la2 * ic1R + la3 * v3R;
                ic1R = 2.0f * v1R - ic1R;
                ic2R = 2.0f * v2R - ic2R;
                R[i] = lm0 * v0R + lm1 * v1R + lm2 * v2R;
            }
        }
        else
        {
            const float lhp1 = hp1Coeff;
            float hpL = hp1State[0], hpR = hp1State[1];
            for (int i = 0; i < numSamples; ++i)
            {
                const float v0L = L[i];
                const float v3L = v0L - ic2L;
                const float v1L = la1 * ic1L + la2 * v3L;
                const float v2L = ic2L + la2 * ic1L + la3 * v3L;
                ic1L = 2.0f * v1L - ic1L;
                ic2L = 2.0f * v2L - ic2L;
                float outL = lm0 * v0L + lm1 * v1L + lm2 * v2L;
                const float lpL = hpL + lhp1 * (outL - hpL);
                hpL = 2.0f * lpL - hpL;
                L[i] = outL - lpL;

                const float v0R = R[i];
                const float v3R = v0R - ic2R;
                const float v1R = la1 * ic1R + la2 * v3R;
                const float v2R = ic2R + la2 * ic1R + la3 * v3R;
                ic1R = 2.0f * v1R - ic1R;
                ic2R = 2.0f * v2R - ic2R;
                float outR = lm0 * v0R + lm1 * v1R + lm2 * v2R;
                const float lpR = hpR + lhp1 * (outR - hpR);
                hpR = 2.0f * lpR - hpR;
                R[i] = outR - lpR;
            }
            hp1State[0] = hpL;
            hp1State[1] = hpR;
        }

        ic1eq[0] = ic1L; ic2eq[0] = ic2L;
        ic1eq[1] = ic1R; ic2eq[1] = ic2R;
    }

private:
    double sr = 44100.0;
    bool active = false;
    bool thirdOrderHp = false;
    float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
    float m0 = 1.0f, m1 = 0.0f, m2 = 0.0f;
    float hp1Coeff = 0.0f;
    std::array<float, 2> ic1eq { 0.0f, 0.0f };
    std::array<float, 2> ic2eq { 0.0f, 0.0f };
    std::array<float, 2> hp1State { 0.0f, 0.0f };
};

//==============================================================================
// Etapa de Preamp Analogico Calibrado (v2.0 — Switch fuera del loop + registros)
// 0: Neve Class-A | 1: Pultec 12AX7 | 2: API 2520 | 3: SSL Clean
//==============================================================================
class AnalogPreampStage
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 88200.0;
        const float fs = static_cast<float> (sr);
        lowCoeff      = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 115.0f   / fs);
        midCoeff      = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 1750.0f  / fs);
        highCoeff     = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 12500.0f / fs);
        fluxCoeff     = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 85.0f    / fs);
        hystCoeff     = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 320.0f   / fs);
        fizzLowCoeff  = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 3200.0f  / fs);
        fizzHighCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 6200.0f  / fs);
        sagAtkCoeff   = 1.0f - std::exp (-1.0f / (0.0025f * fs));
        sagRelCoeff   = 1.0f - std::exp (-1.0f / (0.0450f * fs));

        dcCoeff       = std::exp (-juce::MathConstants<float>::twoPi * 5.0f / fs);
        slewScale     = fs / 44100.0f;
        invSlewScale  = 44100.0f / fs;
        reset();
    }

    void reset()
    {
        lowState.fill (0.0f);
        midState.fill (0.0f);
        highState.fill (0.0f);
        fluxState.fill (0.0f);
        hystState.fill (0.0f);
        fizzLowState.fill (0.0f);
        fizzHighState.fill (0.0f);
        fizzEnv.fill (0.0f);
        slewState.fill (0.0f);
        sagEnv.fill (0.0f);
        dcIn.fill (0.0f);
        dcOut.fill (0.0f);
    }

    void processStereoBlock (float* L, float* R, size_t numSamples, int circuit, float drive) noexcept
    {
        const float d = std::clamp (drive, 0.0f, 1.0f);
        if (d <= 0.003f || numSamples == 0) return;

        const float dc = std::sqrt (d);
        const float fizzActivity = std::clamp ((d - 0.22f) * 1.25f, 0.0f, 1.0f);
        const bool doFizz = (fizzActivity > 0.01f);

        const float magMul      = 1.0f + dc * 1.90f;
        const float invFluxNorm = 1.0f / (1.0f + dc * 1.55f);

        float* ptrs[2] { L, R };

        for (size_t c = 0; c < 2; ++c)
        {
            float* data = ptrs[c];
            float lLow      = lowState[c];
            float lMid      = midState[c];
            float lHigh     = highState[c];
            float lFlux     = fluxState[c];
            float lHyst     = hystState[c];
            float lFizzLow  = fizzLowState[c];
            float lFizzHigh = fizzHighState[c];
            float lFizzEnv  = fizzEnv[c];
            float lSlew     = slewState[c];
            float lSagEnv   = sagEnv[c];
            float lDcIn     = dcIn[c];
            float lDcOut    = dcOut[c];

            auto applyFizzAndDc = [&] (float y) noexcept -> float
            {
                if (doFizz)
                {
                    lFizzLow  += fizzLowCoeff  * (y - lFizzLow);
                    lFizzHigh += fizzHighCoeff * (y - lFizzHigh);
                    const float fizzBand = lFizzHigh - lFizzLow;
                    const float absFizz  = std::abs (fizzBand);
                    lFizzEnv += ((absFizz > lFizzEnv) ? sagAtkCoeff : sagRelCoeff) * (absFizz - lFizzEnv);
                    const float fizzOver = std::max (0.0f, lFizzEnv - 0.038f);
                    y -= fizzBand * std::clamp (fizzOver * 1.65f * fizzActivity, 0.0f, 0.24f);
                }
                const float dcOutSample = y - lDcIn + dcCoeff * lDcOut;
                lDcIn  = y;
                lDcOut = dcOutSample;
                return dcOutSample;
            };

            if (circuit == 0) // NEVE CLASS-A
            {
                const float pre     = 1.0f + dc * 2.35f;
                const float invPre  = 1.0f / pre;
                const float lowAdd  = 0.12f * dc;
                const float fluxAdd = 0.14f * dc;
                const float hiSub   = 0.06f * dc;
                const float bias0   = 0.16f * dc;
                const float biasSag = 0.04f * dc;

                for (size_t i = 0; i < numSamples; ++i)
                {
                    const float x = data[i];
                    lLow  += lowCoeff  * (x - lLow);
                    lHigh += highCoeff * (x - lHigh);
                    const float highs = x - lHigh;

                    const float absX = std::abs (x);
                    lSagEnv += ((absX > lSagEnv) ? sagAtkCoeff : sagRelCoeff) * (absX - lSagEnv);

                    lFlux += fluxCoeff * (x - lFlux);
                    const float satFlux = AnalogDspFast::fastTanh (lFlux * magMul) * invFluxNorm;
                    lHyst += hystCoeff * (satFlux - lHyst);
                    const float coreFlux = 0.65f * satFlux + 0.35f * lHyst;

                    const float bias  = bias0 + biasSag * lSagEnv;
                    const float bTanh = AnalogDspFast::fastTanh (bias);
                    const float slope = std::max (0.25f, 1.0f - bTanh * bTanh);

                    const float xFed   = (x + lLow * lowAdd + coreFlux * fluxAdd) * pre;
                    const float shaped = (AnalogDspFast::fastTanh (xFed + bias) - bTanh) * (invPre / slope);
                    data[i] = applyFizzAndDc (shaped - highs * hiSub);
                }
                lSlew = data[numSamples - 1];
            }
            else if (circuit == 1) // PULTEC 12AX7
            {
                const float preBase = 1.0f + dc * 2.55f;
                const float sagMul  = 0.32f * dc;
                const float fluxAdd = 0.12f * dc;
                const float hiAdd   = 0.045f * dc;
                const float bias    = 0.24f * dc;
                const float bTanh   = AnalogDspFast::fastTanh (bias * 1.04f);
                const float invSlope104 = 1.0f / (1.04f * std::max (0.25f, 1.0f - bTanh * bTanh));

                for (size_t i = 0; i < numSamples; ++i)
                {
                    const float x = data[i];
                    lHigh += highCoeff * (x - lHigh);
                    const float highs = x - lHigh;

                    const float absX = std::abs (x);
                    lSagEnv += ((absX > lSagEnv) ? sagAtkCoeff : sagRelCoeff) * (absX - lSagEnv);

                    lFlux += fluxCoeff * (x - lFlux);
                    const float satFlux = AnalogDspFast::fastTanh (lFlux * magMul) * invFluxNorm;
                    lHyst += hystCoeff * (satFlux - lHyst);
                    const float coreFlux = 0.65f * satFlux + 0.35f * lHyst;

                    const float pre    = preBase / (1.0f + lSagEnv * sagMul);
                    const float xIn    = (x + coreFlux * fluxAdd) * pre + bias;
                    const float shaped = (AnalogDspFast::fastTanh (xIn * 1.04f) - bTanh) * (invSlope104 / pre);
                    data[i] = applyFizzAndDc (shaped + highs * hiAdd);
                }
                lSlew = data[numSamples - 1];
            }
            else if (circuit == 2) // API 2520
            {
                const float pre        = 1.0f + dc * 2.65f;
                const float invPre     = 1.0f / pre;
                const float maxSlew    = juce::jmap (dc, 0.0f, 1.0f, 0.55f, 0.18f);
                const float slewInMul  = slewScale / maxSlew;
                const float slewOutMul = maxSlew * invSlewScale;
                const float midAdd     = 0.14f * dc;
                const float fluxAdd    = 0.10f * dc;
                const float lowAdd     = 0.04f * dc;

                for (size_t i = 0; i < numSamples; ++i)
                {
                    const float x = data[i];
                    lLow += lowCoeff * (x - lLow);
                    lMid += midCoeff * (x - lMid);
                    const float mids = lMid - lLow;

                    lFlux += fluxCoeff * (x - lFlux);
                    const float satFlux = AnalogDspFast::fastTanh (lFlux * magMul) * invFluxNorm;
                    lHyst += hystCoeff * (satFlux - lHyst);
                    const float coreFlux = 0.65f * satFlux + 0.35f * lHyst;

                    const float dx = x - lSlew;
                    lSlew += AnalogDspFast::fastTanh (dx * slewInMul) * slewOutMul;

                    const float xFed   = (lSlew + mids * midAdd + coreFlux * fluxAdd) * pre;
                    const float shaped = (xFed / std::sqrt (1.0f + 0.72f * xFed * xFed)) * invPre;
                    data[i] = applyFizzAndDc (shaped + lLow * lowAdd);
                }
            }
            else // 3: SSL CLEAN
            {
                const float pre    = 1.0f + dc * 1.45f;
                const float invPre = 1.0f / pre;
                const float hiAdd  = 0.035f * dc;

                for (size_t i = 0; i < numSamples; ++i)
                {
                    const float x = data[i];
                    lHigh += highCoeff * (x - lHigh);
                    const float highs = x - lHigh;

                    const float xIn    = x * pre;
                    const float shaped = (0.55f * AnalogDspFast::fastTanh (xIn)
                                        + 0.45f * (xIn / std::sqrt (1.0f + 0.30f * xIn * xIn))) * invPre;
                    data[i] = applyFizzAndDc (shaped + highs * hiAdd);
                }
                lSlew = data[numSamples - 1];
            }

            lowState[c]      = lLow;
            midState[c]      = lMid;
            highState[c]     = lHigh;
            fluxState[c]     = lFlux;
            hystState[c]     = lHyst;
            fizzLowState[c]  = lFizzLow;
            fizzHighState[c] = lFizzHigh;
            fizzEnv[c]       = lFizzEnv;
            slewState[c]     = lSlew;
            sagEnv[c]        = lSagEnv;
            dcIn[c]          = lDcIn;
            dcOut[c]         = lDcOut;
        }
    }

private:
    double sr = 88200.0;
    float lowCoeff = 0.008f, midCoeff = 0.11f, highCoeff = 0.55f, fluxCoeff = 0.006f, hystCoeff = 0.02f;
    float fizzLowCoeff = 0.18f, fizzHighCoeff = 0.34f;
    float sagAtkCoeff = 0.004f, sagRelCoeff = 0.00024f;
    float dcCoeff = 0.9996f;
    float slewScale = 2.0f, invSlewScale = 0.5f;
    std::array<float, 2> lowState {}, midState {}, highState {}, fluxState {}, hystState {}, slewState {};
    std::array<float, 2> fizzLowState {}, fizzHighState {}, fizzEnv {};
    std::array<float, 2> sagEnv {}, dcIn {}, dcOut {};
};

//==============================================================================
// Etapa de Calor Armonico de EQ (v2.0 — Switch fuera del loop + registros)
//==============================================================================
class ConsoleEqWarmthStage
{
public:
    void prepare (double sampleRate)
    {
        const double sr = sampleRate > 0.0 ? sampleRate : 88200.0;
        const float fs = static_cast<float> (sr);
        splitCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 1800.0f / fs);
        dcCoeff    = std::exp (-juce::MathConstants<float>::twoPi * 5.0f / fs);
        reset();
    }

    void reset()
    {
        lowState.fill (0.0f);
        dcIn.fill (0.0f);
        dcOut.fill (0.0f);
    }

    void processStereoBlock (float* L, float* R, size_t numSamples, int eqModel, float warmthDrive) noexcept
    {
        if (warmthDrive <= 0.001f || eqModel == 3 || numSamples == 0) return;

        float* ptrs[2] { L, R };
        const float lSplit = splitCoeff;
        const float lDcC   = dcCoeff;

        if (eqModel == 0)
        {
            const float g = 1.0f + warmthDrive * 1.15f;
            const float bias = 0.065f * warmthDrive;
            const float bt = AnalogDspFast::fastTanh (bias);
            const float invGSlope = 1.0f / (g * std::max (0.3f, 1.0f - bt * bt));

            for (size_t c = 0; c < 2; ++c)
            {
                float* data = ptrs[c];
                float lLow = lowState[c], lDcIn = dcIn[c], lDcOut = dcOut[c];
                for (size_t i = 0; i < numSamples; ++i)
                {
                    const float x = data[i];
                    lLow += lSplit * (x - lLow);
                    const float warmLow = (AnalogDspFast::fastTanh (lLow * g + bias) - bt) * invGSlope;
                    const float y = warmLow + (x - lLow);
                    const float dc = y - lDcIn + lDcC * lDcOut;
                    lDcIn = y; lDcOut = dc;
                    data[i] = dc;
                }
                lowState[c] = lLow; dcIn[c] = lDcIn; dcOut[c] = lDcOut;
            }
        }
        else if (eqModel == 1)
        {
            const float g = 1.0f + warmthDrive * 1.25f;
            const float bias = 0.085f * warmthDrive;
            const float bt = AnalogDspFast::fastTanh (bias * 1.04f);
            const float invGSlope = 1.0f / (g * 1.04f * std::max (0.3f, 1.0f - bt * bt));

            for (size_t c = 0; c < 2; ++c)
            {
                float* data = ptrs[c];
                float lLow = lowState[c], lDcIn = dcIn[c], lDcOut = dcOut[c];
                for (size_t i = 0; i < numSamples; ++i)
                {
                    const float x = data[i];
                    lLow += lSplit * (x - lLow);
                    const float warmLow = (AnalogDspFast::fastTanh ((lLow * g + bias) * 1.04f) - bt) * invGSlope;
                    const float y = warmLow + (x - lLow);
                    const float dc = y - lDcIn + lDcC * lDcOut;
                    lDcIn = y; lDcOut = dc;
                    data[i] = dc;
                }
                lowState[c] = lLow; dcIn[c] = lDcIn; dcOut[c] = lDcOut;
            }
        }
        else
        {
            const float g = 1.0f + warmthDrive * 1.20f;
            const float invG = 1.0f / g;

            for (size_t c = 0; c < 2; ++c)
            {
                float* data = ptrs[c];
                float lLow = lowState[c], lDcIn = dcIn[c], lDcOut = dcOut[c];
                for (size_t i = 0; i < numSamples; ++i)
                {
                    const float x = data[i];
                    lLow += lSplit * (x - lLow);
                    const float xIn = lLow * g;
                    const float warmLow = (xIn / std::sqrt (1.0f + 0.45f * xIn * xIn)) * invG;
                    const float y = warmLow + (x - lLow);
                    const float dc = y - lDcIn + lDcC * lDcOut;
                    lDcIn = y; lDcOut = dc;
                    data[i] = dc;
                }
                lowState[c] = lLow; dcIn[c] = lDcIn; dcOut[c] = lDcOut;
            }
        }
    }

private:
    float splitCoeff = 0.12f;
    float dcCoeff = 0.9996f;
    std::array<float, 2> lowState { 0.0f, 0.0f };
    std::array<float, 2> dcIn     { 0.0f, 0.0f };
    std::array<float, 2> dcOut    { 0.0f, 0.0f };
};

//==============================================================================
// Modelado Fisico de Gabinetes + Control Dinamico de Palm-Mutes / Medios-Graves
//==============================================================================
class CabinetVoicingStage
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        const float fs = static_cast<float> (sr);
        exAtkCoeffGtr  = 1.0f - std::exp (-1.0f / (0.003f * fs));
        exAtkCoeffBass = 1.0f - std::exp (-1.0f / (0.014f * fs));
        exRelCoeff     = 1.0f - std::exp (-1.0f / (0.065f * fs));
        exLowCoeff     = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 160.0f / fs);
        palmLowCoeff   = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 140.0f / fs);
        palmHighCoeff  = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 260.0f / fs);

        for (int ch = 0; ch < 2; ++ch)
        {
            hpf[ch].prepare (sr);
            lpf1[ch].prepare (sr);
            lpf2[ch].prepare (sr);
            boxRes[ch].prepare (sr);
            cabBody[ch].prepare (sr);
            coneNotch1[ch].prepare (sr);
            coneNotch2[ch].prepare (sr);
            coneEdge[ch].prepare (sr);
        }
        reset();
    }

    void reset()
    {
        exLowState.fill (0.0f);
        exEnv.fill (0.0f);
        palmLowState.fill (0.0f);
        palmHighState.fill (0.0f);
        palmEnv.fill (0.0f);
        for (int ch = 0; ch < 2; ++ch)
        {
            hpf[ch].reset(); lpf1[ch].reset(); lpf2[ch].reset();
            boxRes[ch].reset(); cabBody[ch].reset();
            coneNotch1[ch].reset(); coneNotch2[ch].reset(); coneEdge[ch].reset();
        }
    }

    void configure (int sourceIdx, int subTypeIdx, float driveAmount, float offAxisNorm = 0.0f, bool stereoMode = false)
    {
        active = false;
        stereoSpreadAmount = 0.0f;
        isBassCab = false;
        isFrfr = false;
        isPaLineArray = false;
        keepStereo = false;
        configuredSrcIdx = sourceIdx;
        configuredSubIdx = std::clamp (subTypeIdx, 0, 2);
        cabDrive = std::clamp (driveAmount, 0.0f, 1.0f);

        for (int ch = 0; ch < 2; ++ch)
        {
            hpf[ch].setBypass(); lpf1[ch].setBypass(); lpf2[ch].setBypass();
            boxRes[ch].setBypass(); cabBody[ch].setBypass();
            coneNotch1[ch].setBypass(); coneNotch2[ch].setBypass(); coneEdge[ch].setBypass();
        }

        // EQ de gabinete desacoplado de DRIVE (DRIVE solo empuja saturacion y compresion de cono)
        if (sourceIdx == 4)
        {
            active = true;
            for (int ch = 0; ch < 2; ++ch)
            {
                hpf[ch].setHighPass (86.0f, 0.85f);
                boxRes[ch].setPeak (118.0f, 3.0f, 2.1f);
                cabBody[ch].setPeak (480.0f, 1.8f, 1.15f);
                coneNotch1[ch].setPeak (1150.0f, -3.8f, 3.5f);
                coneNotch2[ch].setPeak (3150.0f, -3.0f, 4.0f);
            }
        }
        else if (sourceIdx == 5)
        {
            active = true;
            stereoSpreadAmount = 0.36f;

            hpf[0].setHighPass (82.0f, 0.84f);
            boxRes[0].setPeak (124.0f, 2.8f, 2.0f);
            cabBody[0].setPeak (540.0f, 1.6f, 1.1f);
            coneNotch1[0].setPeak (1280.0f, -3.6f, 3.6f);
            coneNotch2[0].setPeak (3400.0f, -2.8f, 4.2f);

            hpf[1].setHighPass (92.0f, 0.80f);
            boxRes[1].setPeak (108.0f, 3.2f, 1.9f);
            cabBody[1].setPeak (410.0f, 2.2f, 1.2f);
            coneNotch1[1].setPeak (980.0f,  -3.2f, 3.3f);
            coneNotch2[1].setPeak (2850.0f, -3.2f, 3.8f);
        }
        else if (sourceIdx == 6)
        {
            active = true;
            isBassCab = true;
            for (int ch = 0; ch < 2; ++ch)
            {
                hpf[ch].setHighPass (34.0f, 0.85f);
                boxRes[ch].setPeak (68.0f, 3.2f, 1.35f);
                cabBody[ch].setPeak (760.0f, 2.2f, 1.35f);
                coneNotch1[ch].setPeak (360.0f, -2.4f, 2.1f);
                coneNotch2[ch].setPeak (1850.0f, -2.2f, 2.8f);
            }
        }
        else if (sourceIdx == 8) // FRFR Cab (0: Guitar 12" White, 1: Bass 15", 2: Studio Flat)
        {
            active = true;
            isFrfr = true;
            keepStereo = stereoMode;

            if (configuredSubIdx == 0)
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    hpf[ch].setHighPass (52.0f, 0.75f);
                    boxRes[ch].setPeak (112.0f, 1.8f, 1.30f);
                    cabBody[ch].setPeak (260.0f, -0.8f, 1.10f);
                    coneNotch1[ch].setPeak (2200.0f, -0.9f, 2.20f);
                }
            }
            else if (configuredSubIdx == 1)
            {
                isBassCab = true;
                for (int ch = 0; ch < 2; ++ch)
                {
                    hpf[ch].setHighPass (30.0f, 0.75f);
                    boxRes[ch].setPeak (74.0f, 2.2f, 1.35f);
                    cabBody[ch].setPeak (275.0f, -1.3f, 1.15f);
                    coneNotch1[ch].setPeak (1400.0f, -0.8f, 2.20f);
                }
            }
            else
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    hpf[ch].setHighPass (38.0f, 0.7071f);
                    boxRes[ch].setPeak (95.0f, 1.0f, 1.20f);
                }
            }
        }
        else if (sourceIdx == 9) // PA Line Array + Dual-18 Subs
        {
            active = true;
            isPaLineArray = true;
            keepStereo = stereoMode;
            for (int ch = 0; ch < 2; ++ch)
            {
                hpf[ch].setHighPass (32.0f, 0.78f);
                boxRes[ch].setPeak (58.0f, 2.6f, 1.35f);
                cabBody[ch].setPeak (210.0f, -1.6f, 1.10f);
                coneNotch1[ch].setPeak (1150.0f, -0.7f, 1.80f);
            }
        }

        if (active)
            updateOffAxisOnly (offAxisNorm);
    }

    // Actualizacion quirurgica para 360 Motion: solo recalcula los 2-3 filtros dependientes del angulo off-axis
    // (evita recalcular los 16 biquads cuando 1:STAGE CLOSE orbita!)
    void updateOffAxisOnly (float offAxisNorm) noexcept
    {
        if (! active) return;
        const float offAx = std::clamp (offAxisNorm, 0.0f, 1.0f);
        const int numActiveCh = (stereoSpreadAmount > 0.001f || keepStereo) ? 2 : 1;

        if (configuredSrcIdx == 4)
        {
            const float beamCut = juce::jmap (offAx, 0.0f, 1.0f, 5600.0f, 3450.0f);
            const float edgeDb  = juce::jmap (offAx, 0.0f, 1.0f, 2.6f, 0.5f);
            for (int ch = 0; ch < numActiveCh; ++ch)
            {
                coneEdge[ch].setPeak (2250.0f, edgeDb, 1.65f);
                lpf1[ch].setLowPass (beamCut, 0.82f);
                lpf2[ch].setLowPass (beamCut * 1.08f, 0.72f);
            }
        }
        else if (configuredSrcIdx == 5)
        {
            const float beamCutL = juce::jmap (offAx, 0.0f, 1.0f, 6100.0f, 3750.0f);
            const float beamCutR = juce::jmap (offAx, 0.0f, 1.0f, 5200.0f, 3300.0f);
            coneEdge[0].setPeak (2550.0f, juce::jmap (offAx, 0.0f, 1.0f, 2.8f, 0.7f), 1.70f);
            lpf1[0].setLowPass (beamCutL, 0.80f);
            lpf2[0].setLowPass (beamCutL * 1.08f, 0.72f);
            coneEdge[1].setPeak (1950.0f, juce::jmap (offAx, 0.0f, 1.0f, 2.4f, 0.5f), 1.55f);
            lpf1[1].setLowPass (beamCutR, 0.85f);
            lpf2[1].setLowPass (beamCutR * 1.10f, 0.74f);
        }
        else if (configuredSrcIdx == 6)
        {
            const float tweeterCut = juce::jmap (offAx, 0.0f, 1.0f, 4200.0f, 2600.0f);
            const float edgeDb = juce::jmap (offAx, 0.0f, 1.0f, 1.6f, -0.4f);
            for (int ch = 0; ch < numActiveCh; ++ch)
            {
                coneEdge[ch].setPeak (2450.0f, edgeDb, 1.6f);
                lpf1[ch].setLowPass (tweeterCut, 0.82f);
                lpf2[ch].setLowPass (tweeterCut * 1.12f, 0.72f);
            }
        }
        else if (configuredSrcIdx == 8)
        {
            if (configuredSubIdx == 0)
            {
                const float hfCut  = juce::jmap (offAx, 0.0f, 1.0f, 14800.0f, 8600.0f);
                const float edgeDb = juce::jmap (offAx, 0.0f, 1.0f, 0.8f, -1.2f);
                for (int ch = 0; ch < numActiveCh; ++ch)
                {
                    coneEdge[ch].setPeak (4800.0f, edgeDb, 1.20f);
                    lpf1[ch].setLowPass (hfCut, 0.72f);
                }
            }
            else if (configuredSubIdx == 1)
            {
                const float hfCut  = juce::jmap (offAx, 0.0f, 1.0f, 11800.0f, 6800.0f);
                const float edgeDb = juce::jmap (offAx, 0.0f, 1.0f, 1.4f, -0.4f);
                for (int ch = 0; ch < numActiveCh; ++ch)
                {
                    coneEdge[ch].setPeak (3200.0f, edgeDb, 1.35f);
                    lpf1[ch].setLowPass (hfCut, 0.74f);
                }
            }
            else
            {
                const float hfCut = juce::jmap (offAx, 0.0f, 1.0f, 16800.0f, 10200.0f);
                for (int ch = 0; ch < numActiveCh; ++ch)
                    lpf1[ch].setLowPass (hfCut, 0.7071f);
            }
        }
        else if (configuredSrcIdx == 9)
        {
            const float hfCut  = juce::jmap (offAx, 0.0f, 1.0f, 16500.0f, 9200.0f);
            const float edgeDb = juce::jmap (offAx, 0.0f, 1.0f, 1.8f, 0.3f);
            for (int ch = 0; ch < numActiveCh; ++ch)
            {
                coneEdge[ch].setPeak (2850.0f, edgeDb, 1.15f);
                lpf1[ch].setLowPass (hfCut, 0.74f);
            }
        }
    }

    // Procesamiento por bloques en registros CPU (biquads en bloque + ruta mono 2x mas rapida!)
    void processBuffer (juce::AudioBuffer<float>& buffer) noexcept
    {
        if (! active || buffer.getNumChannels() < 2) return;

        const int numSamples = buffer.getNumSamples();
        if (numSamples <= 0) return;

        auto* L = buffer.getWritePointer (0);
        auto* R = buffer.getWritePointer (1);

        const float atkCoeff = isBassCab ? exAtkCoeffBass : exAtkCoeffGtr;
        const bool isModernFullRange = (isFrfr || isPaLineArray);
        const float satDrive = isModernFullRange
            ? (1.03f + cabDrive * (isPaLineArray ? 0.50f : (isBassCab ? 0.45f : 0.62f)))
            : (1.08f + cabDrive * (isBassCab ? 0.95f : 1.35f));
        const float bias = (isModernFullRange ? 0.020f : (isBassCab ? 0.035f : 0.055f)) * cabDrive;
        const float biasTanh = AnalogDspFast::fastTanh (bias);
        const float invNorm  = 1.0f / (1.0f + cabDrive * (isModernFullRange ? 0.26f : 0.52f));
        const float exWeight = isModernFullRange ? (isPaLineArray ? 0.34f : (isBassCab ? 0.38f : 0.26f))
                                                 : (isBassCab ? 0.85f : 0.60f);
        const float palmMax  = isModernFullRange ? 0.14f : 0.30f;
        const float palmSens = isBassCab ? 1.35f : 1.85f;
        const float bassTrim = isFrfr ? 0.90f : 0.72f;
        constexpr float invBassSat = 1.0f / 0.92f;

        auto processSingleChannelBlock = [&] (int ch, float* data) noexcept
        {
            const auto c = static_cast<size_t> (ch & 1);

            // 1. Excursion de cono + saturacion magnetica en registros
            float lExLow = exLowState[c], lExEnv = exEnv[c];
            const float lExLowC = exLowCoeff, lExRel = exRelCoeff;
            for (int i = 0; i < numSamples; ++i)
            {
                const float x = data[i];
                lExLow += lExLowC * (x - lExLow);
                const float absLow = std::abs (lExLow);
                lExEnv += ((absLow > lExEnv) ? atkCoeff : lExRel) * (absLow - lExEnv);
                const float excursionComp = 1.0f / (1.0f + lExEnv * exWeight);
                data[i] = (AnalogDspFast::fastTanh (x * satDrive + bias) - biasTanh) * invNorm * excursionComp;
            }
            exLowState[c] = lExLow;
            exEnv[c]      = lExEnv;

            // 2. Cadena de 8 filtros de gabinete por bloques en registros CPU
            hpf[c].processChannelBlock        (ch, data, numSamples);
            boxRes[c].processChannelBlock     (ch, data, numSamples);
            cabBody[c].processChannelBlock    (ch, data, numSamples);
            coneNotch1[c].processChannelBlock (ch, data, numSamples);
            coneNotch2[c].processChannelBlock (ch, data, numSamples);
            coneEdge[c].processChannelBlock   (ch, data, numSamples);
            lpf1[c].processChannelBlock       (ch, data, numSamples);
            lpf2[c].processChannelBlock       (ch, data, numSamples);

            // 3. Control dinamico de palm-mutes + recorte de bajo
            float lPLow = palmLowState[c], lPHigh = palmHighState[c], lPEnv = palmEnv[c];
            const float lPLowC = palmLowCoeff, lPHighC = palmHighCoeff;
            if (isBassCab)
            {
                for (int i = 0; i < numSamples; ++i)
                {
                    float y = data[i];
                    lPLow  += lPLowC  * (y - lPLow);
                    lPHigh += lPHighC * (y - lPHigh);
                    const float palmBand = lPHigh - lPLow;
                    const float absPalm  = std::abs (palmBand);
                    lPEnv += ((absPalm > lPEnv) ? atkCoeff : lExRel) * (absPalm - lPEnv);
                    const float palmOver = std::max (0.0f, lPEnv - 0.055f);
                    y -= palmBand * std::clamp (palmOver * palmSens, 0.0f, palmMax);
                    y *= bassTrim;
                    data[i] = AnalogDspFast::fastTanh (y * 0.92f) * invBassSat;
                }
            }
            else
            {
                for (int i = 0; i < numSamples; ++i)
                {
                    float y = data[i];
                    lPLow  += lPLowC  * (y - lPLow);
                    lPHigh += lPHighC * (y - lPHigh);
                    const float palmBand = lPHigh - lPLow;
                    const float absPalm  = std::abs (palmBand);
                    lPEnv += ((absPalm > lPEnv) ? atkCoeff : lExRel) * (absPalm - lPEnv);
                    const float palmOver = std::max (0.0f, lPEnv - 0.055f);
                    data[i] = y - palmBand * std::clamp (palmOver * palmSens, 0.0f, palmMax);
                }
            }
            palmLowState[c]  = lPLow;
            palmHighState[c] = lPHigh;
            palmEnv[c]       = lPEnv;
        };

        if (stereoSpreadAmount <= 0.001f && ! keepStereo)
        {
            for (int i = 0; i < numSamples; ++i)
                L[i] = 0.5f * (L[i] + R[i]);
            processSingleChannelBlock (0, L);
            std::memcpy (R, L, static_cast<size_t> (numSamples) * sizeof (float));
        }
        else if (keepStereo && stereoSpreadAmount <= 0.001f)
        {
            processSingleChannelBlock (0, L);
            processSingleChannelBlock (1, R);
        }
        else
        {
            processSingleChannelBlock (0, L);
            processSingleChannelBlock (1, R);
            const float spreadMul = 1.0f + stereoSpreadAmount;
            for (int i = 0; i < numSamples; ++i)
            {
                const float mid  = 0.5f * (L[i] + R[i]);
                const float side = 0.5f * (L[i] - R[i]) * spreadMul;
                L[i] = mid + side;
                R[i] = mid - side;
            }
        }
    }

private:
    double sr = 44100.0;
    bool active = false;
    bool isBassCab = false;
    bool isFrfr = false;
    bool isPaLineArray = false;
    bool keepStereo = false;
    int configuredSrcIdx = -1;
    int configuredSubIdx = 0;
    float cabDrive = 0.2f;
    float stereoSpreadAmount = 0.0f;
    float exAtkCoeffGtr = 0.005f, exAtkCoeffBass = 0.0016f, exRelCoeff = 0.0003f, exLowCoeff = 0.02f;
    float palmLowCoeff = 0.015f, palmHighCoeff = 0.030f;
    std::array<float, 2> exLowState { 0.0f, 0.0f };
    std::array<float, 2> exEnv      { 0.0f, 0.0f };
    std::array<float, 2> palmLowState  { 0.0f, 0.0f };
    std::array<float, 2> palmHighState { 0.0f, 0.0f };
    std::array<float, 2> palmEnv       { 0.0f, 0.0f };
    std::array<StereoBiquad, 2> hpf, lpf1, lpf2, boxRes, cabBody, coneNotch1, coneNotch2, coneEdge;
};

//==============================================================================
// Modelado Fisico de Monitores / PA (Altec 604, Yamaha NS-10M, JBL PA Wedge)
//==============================================================================
class MonitorVoicingStage
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        const float fs = static_cast<float> (sr);
        atkCoeff  = 1.0f - std::exp (-1.0f / (0.0025f * fs));
        relCoeff  = 1.0f - std::exp (-1.0f / (0.0550f * fs));
        lowCoeff  = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 150.0f  / fs);
        highCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 2400.0f / fs);
        dcCoeff   = std::exp (-juce::MathConstants<float>::twoPi * 5.0f / fs);

        hpf.prepare (sr);
        boxRes.prepare (sr);
        midDip.prepare (sr);
        hornPeak.prepare (sr);
        hornNotch.prepare (sr);
        lpf.prepare (sr);
        reset();
    }

    void reset()
    {
        apZ1.fill (0.0f);
        lowState.fill (0.0f);
        highState.fill (0.0f);
        lowEnv.fill (0.0f);
        highEnv.fill (0.0f);
        dcIn.fill (0.0f);
        dcOut.fill (0.0f);
        hpf.reset(); boxRes.reset(); midDip.reset();
        hornPeak.reset(); hornNotch.reset(); lpf.reset();
    }

    void configure (bool isMonitorSource, int monitorIdx, float driveAmount, float offAxisNorm)
    {
        active = isMonitorSource;
        if (! active) return;

        model = std::clamp (monitorIdx, 0, 2);
        drive = std::clamp (driveAmount, 0.0f, 1.0f);
        const float offAx = std::clamp (offAxisNorm, 0.0f, 1.0f);

        float xoverHz = 1500.0f;

        if (model == 0)
        {
            xoverHz = 1500.0f;
            const float hfCut = juce::jmap (offAx, 0.0f, 1.0f, 15800.0f, 9800.0f);
            hpf.setHighPass    (39.0f, 0.78f);
            boxRes.setPeak     (54.0f, 2.4f, 1.6f);
            midDip.setPeak     (420.0f, -0.9f, 1.1f);
            hornPeak.setPeak   (1950.0f, juce::jmap (offAx, 0.0f, 1.0f, 2.2f, 0.6f), 1.05f);
            hornNotch.setPeak  (3650.0f, -1.8f, 3.2f);
            lpf.setLowPass     (hfCut, 0.72f);
        }
        else if (model == 1)
        {
            // NS-10 Nearfield calibrado: caja sellada natural (~70 Hz) y medios firmes sin caricatura nasal
            xoverHz = 2000.0f;
            const float hfCut = juce::jmap (offAx, 0.0f, 1.0f, 13200.0f, 8200.0f);
            hpf.setHighPass    (70.0f, 0.70f);
            boxRes.setPeak     (115.0f, 1.0f, 1.2f);
            midDip.setPeak     (380.0f, -1.4f, 1.15f);
            hornPeak.setPeak   (1700.0f, juce::jmap (offAx, 0.0f, 1.0f, 3.0f, 1.5f), 0.95f);
            hornNotch.setPeak  (5200.0f, -1.2f, 2.4f);
            lpf.setLowPass     (hfCut, 0.74f);
        }
        else
        {
            // JBL Wedge calibrado: pegada de monitor sin pinchar en el eje central
            xoverHz = 1800.0f;
            const float hfCut = juce::jmap (offAx, 0.0f, 1.0f, 14200.0f, 7600.0f);
            hpf.setHighPass    (68.0f, 0.82f);
            boxRes.setPeak     (102.0f, 2.4f, 1.50f);
            midDip.setPeak     (520.0f, -1.6f, 1.20f);
            hornPeak.setPeak   (3150.0f, juce::jmap (offAx, 0.0f, 1.0f, 2.6f, 0.8f), 1.25f);
            hornNotch.setPeak  (6400.0f, -1.8f, 2.8f);
            lpf.setLowPass     (hfCut, 0.78f);
        }

        const float t = std::tan (juce::MathConstants<float>::pi * xoverHz / static_cast<float> (sr));
        apCoeff = (t - 1.0f) / (t + 1.0f);
    }

    // Actualizacion quirurgica para 360 Motion: solo recalcula hornPeak + lpf (2 biquads en vez de 6 + tan!)
    void updateOffAxisOnly (float offAxisNorm) noexcept
    {
        if (! active) return;
        const float offAx = std::clamp (offAxisNorm, 0.0f, 1.0f);
        if (model == 0)
        {
            hornPeak.setPeak (1950.0f, juce::jmap (offAx, 0.0f, 1.0f, 2.2f, 0.6f), 1.05f);
            lpf.setLowPass   (juce::jmap (offAx, 0.0f, 1.0f, 15800.0f, 9800.0f), 0.72f);
        }
        else if (model == 1)
        {
            hornPeak.setPeak (1700.0f, juce::jmap (offAx, 0.0f, 1.0f, 3.0f, 1.5f), 0.95f);
            lpf.setLowPass   (juce::jmap (offAx, 0.0f, 1.0f, 13200.0f, 8200.0f), 0.74f);
        }
        else
        {
            hornPeak.setPeak (3150.0f, juce::jmap (offAx, 0.0f, 1.0f, 2.6f, 0.8f), 1.25f);
            lpf.setLowPass   (juce::jmap (offAx, 0.0f, 1.0f, 14200.0f, 7600.0f), 0.78f);
        }
    }

    void processBuffer (juce::AudioBuffer<float>& buffer) noexcept
    {
        if (! active || buffer.getNumChannels() < 2) return;

        const int numCh = std::min (2, buffer.getNumChannels());
        const int numSamples = buffer.getNumSamples();
        const float altecBias = 0.04f * (0.3f + drive);
        const float altecBiasTanh = AnalogDspFast::fastTanh (altecBias);
        const float altecInvNorm = 1.0f / (1.0f + drive * 0.38f);
        const float ns10InvNorm  = 1.0f / (1.0f + drive * 0.30f);

        auto* pL = buffer.getWritePointer (0);
        auto* pR = buffer.getWritePointer (1);

        hpf.processStereoBlock       (pL, pR, numSamples);
        boxRes.processStereoBlock    (pL, pR, numSamples);
        midDip.processStereoBlock    (pL, pR, numSamples);
        hornPeak.processStereoBlock  (pL, pR, numSamples);
        hornNotch.processStereoBlock (pL, pR, numSamples);
        lpf.processStereoBlock       (pL, pR, numSamples);

        for (int ch = 0; ch < numCh; ++ch)
        {
            const auto c = static_cast<size_t> (ch);
            auto* data = buffer.getWritePointer (ch);

            for (int i = 0; i < numSamples; ++i)
            {
                float x = data[i];

                const float apOut = apCoeff * x + apZ1[c];
                apZ1[c] = x - apCoeff * apOut;
                x = apOut;

                lowState[c]  += lowCoeff  * (x - lowState[c]);
                highState[c] += highCoeff * (x - highState[c]);
                const float highs = x - highState[c];

                const float absL = std::abs (lowState[c]);
                lowEnv[c]  += ((absL > lowEnv[c]) ? atkCoeff : relCoeff) * (absL - lowEnv[c]);
                const float absH = std::abs (highs);
                highEnv[c] += ((absH > highEnv[c]) ? atkCoeff : relCoeff) * (absH - highEnv[c]);

                float y = x;
                if (model == 0)
                {
                    const float sag = 1.0f / (1.0f + lowEnv[c] * (0.35f + drive * 0.35f));
                    const float g = (1.06f + drive * 0.55f) * sag;
                    y = (AnalogDspFast::fastTanh (x * g + altecBias) - altecBiasTanh) * altecInvNorm;
                }
                else if (model == 1)
                {
                    const float paperComp = 1.0f / (1.0f + lowEnv[c] * 0.45f);
                    const float g = 1.05f + drive * 0.45f;
                    y = (x * paperComp * g) / std::sqrt (1.0f + 0.35f * x * x * g * g);
                    y *= ns10InvNorm;
                }
                else
                {
                    const float hornDrive = 1.12f + drive * 0.75f + highEnv[c] * 0.95f;
                    const float satHighs = AnalogDspFast::fastTanh (highs * hornDrive) / hornDrive;
                    const float lowsComp = highState[c] / (1.0f + lowEnv[c] * 0.42f);
                    y = lowsComp + satHighs;
                }

                const float dc = y - dcIn[c] + dcCoeff * dcOut[c];
                dcIn[c] = y;
                dcOut[c] = dc;
                data[i] = dc;
            }
        }
    }

private:
    double sr = 44100.0;
    bool active = false;
    int model = 0;
    float drive = 0.2f;
    float apCoeff = 0.0f;
    float atkCoeff = 0.005f, relCoeff = 0.0004f, lowCoeff = 0.02f, highCoeff = 0.25f;
    float dcCoeff = 0.9993f;

    std::array<float, 2> apZ1 {}, lowState {}, highState {}, lowEnv {}, highEnv {}, dcIn {}, dcOut {};
    StereoBiquad hpf, boxRes, midDip, hornPeak, hornNotch, lpf;
};

//==============================================================================
// EQ de Consola Analogica TPT-SVF (v2.1 — Low/Mid 1x + Highs De-Cramped 2x HQ)
//==============================================================================
class ConsoleEqLinearStage
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        hpf.prepare (sr);
        charLow.prepare (sr);
        low.prepare (sr);
        pultecDip.prepare (sr);
        mid.prepare (sr);
        reset();
    }

    void reset()
    {
        hpf.reset();
        charLow.reset();
        low.reset();
        pultecDip.reset();
        mid.reset();
    }

    void updateParameters (int eqModel, float hpfHz,
                           int lowFreqIdx, float lowDb,
                           int midFreqIdx, float midDb,
                           int /*highFreqIdx*/, float highDb)
    {
        static constexpr std::array<std::array<float, 5>, 4> lowFreqTable {{
            { 35.0f,  60.0f, 110.0f, 220.0f, 300.0f }, // 0: Neve 1073
            { 20.0f,  30.0f,  60.0f, 100.0f, 160.0f }, // 1: Pultec EQP-1A
            { 50.0f, 100.0f, 200.0f, 300.0f, 400.0f }, // 2: API 550A
            { 40.0f,  80.0f, 140.0f, 240.0f, 400.0f }  // 3: SSL 4000E
        }};
        static constexpr std::array<std::array<float, 5>, 4> midFreqTable {{
            { 360.0f, 700.0f, 1600.0f, 3200.0f, 4800.0f }, // 0: Neve 1073
            { 200.0f, 300.0f,  500.0f,  700.0f, 1500.0f }, // 1: Pultec EQP-1A
            { 400.0f, 800.0f, 1500.0f, 3000.0f, 5000.0f }, // 2: API 550A
            { 350.0f, 800.0f, 1800.0f, 3500.0f, 6000.0f }  // 3: SSL 4000E
        }};

        currentModel = std::clamp (eqModel, 0, 3);
        const auto mIdx = static_cast<size_t> (currentModel);
        const float fLow = lowFreqTable[mIdx][static_cast<size_t> (std::clamp (lowFreqIdx, 0, 4))];
        const float fMid = midFreqTable[mIdx][static_cast<size_t> (std::clamp (midFreqIdx, 0, 4))];

        const float lowBoost  = std::max (0.0f, lowDb  - 1.5f);
        const float midBoost  = std::max (0.0f, midDb  - 1.5f);
        const float highBoost = std::max (0.0f, highDb - 1.5f);
        warmthDrive = 0.0f;

        if (hpfHz > 22.0f)
            hpf.setHighPass (hpfHz, (currentModel == 0 || currentModel == 3) ? 0.80f : 0.7071f, (currentModel == 0 || currentModel == 3));
        else
            hpf.setBypass();

        pultecDip.setBypass();

        if (currentModel == 0)
        {
            charLow.setLowShelf (105.0f, 0.65f, 0.65f);
            low.setLowShelf     (fLow, lowDb, 0.56f);
            mid.setBell         (fMid, midDb, 0.72f + std::abs (midDb) * 0.025f);
            warmthDrive = std::clamp ((lowBoost * 1.1f + midBoost + highBoost * 0.4f) * 0.018f, 0.0f, 0.32f);
        }
        else if (currentModel == 1)
        {
            charLow.setLowShelf (68.0f, 0.55f, 0.60f);
            low.setLowShelf     (fLow, lowDb * 1.12f, 0.54f);
            if (lowDb > 0.3f)
                pultecDip.setBell (fLow * 2.35f, -std::max (0.0f, lowDb) * 0.48f, 1.05f);
            mid.setBell (fMid, midDb, 0.56f);
            warmthDrive = std::clamp ((lowBoost + highBoost * 0.6f + midBoost * 0.4f) * 0.018f, 0.0f, 0.34f);
        }
        else if (currentModel == 2)
        {
            charLow.setLowShelf (44.0f, -0.45f, 0.72f);
            const float lowQ = 0.72f + std::abs (lowDb) * 0.068f;
            const float midQ = 0.58f + std::abs (midDb) * 0.195f;
            low.setLowShelf (fLow, lowDb, lowQ);
            mid.setBell     (fMid, midDb, midQ);
            warmthDrive = std::clamp ((lowBoost + midBoost * 0.9f + highBoost * 0.4f) * 0.016f, 0.0f, 0.28f);
        }
        else
        {
            charLow.setBypass();
            low.setLowShelf (fLow, lowDb, 0.92f);
            mid.setBell     (fMid, midDb, 1.85f);
            warmthDrive = 0.0f;
        }
    }

    int getModel() const noexcept         { return currentModel; }
    float getWarmthDrive() const noexcept { return warmthDrive; }

    inline void processStereoBlock (float* L, float* R, int numSamples) noexcept
    {
        hpf.processStereoBlock       (L, R, numSamples);
        charLow.processStereoBlock   (L, R, numSamples);
        low.processStereoBlock       (L, R, numSamples);
        pultecDip.processStereoBlock (L, R, numSamples);
        mid.processStereoBlock       (L, R, numSamples);
    }

    inline void processMonoBlock (float* buf, int numSamples) noexcept
    {
        hpf.processMonoBlock       (buf, numSamples);
        charLow.processMonoBlock   (buf, numSamples);
        low.processMonoBlock       (buf, numSamples);
        pultecDip.processMonoBlock (buf, numSamples);
        mid.processMonoBlock       (buf, numSamples);
    }

private:
    double sr = 44100.0;
    int currentModel = 0;
    float warmthDrive = 0.0f;
    TptSvfStereo hpf, charLow, low, pultecDip, mid;
};

// Banda aguda de consola (10/12/16 kHz + caracter analogico superior)
// Corre dentro del bloque 2x HQ para eliminar el cramping cerca de Nyquist (44.1/48 kHz)
class ConsoleEqHighStage
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 88200.0;
        charHigh.prepare (sr);
        high.prepare (sr);
        highSoften.prepare (sr);
        reset();
    }

    void reset()
    {
        charHigh.reset();
        high.reset();
        highSoften.reset();
    }

    void updateParameters (int eqModel, int highFreqIdx, float highDb)
    {
        static constexpr std::array<std::array<float, 5>, 4> highFreqTable {{
            { 8000.0f, 10000.0f, 12000.0f, 16000.0f, 20000.0f }, // 0: Neve 1073
            { 3000.0f,  5000.0f,  8000.0f, 12000.0f, 16000.0f }, // 1: Pultec EQP-1A
            { 5000.0f,  7000.0f, 10000.0f, 12500.0f, 15000.0f }, // 2: API 550A
            { 6000.0f,  9000.0f, 12000.0f, 15000.0f, 18000.0f }  // 3: SSL 4000E
        }};

        const int model = std::clamp (eqModel, 0, 3);
        const float fHigh = highFreqTable[static_cast<size_t> (model)][static_cast<size_t> (std::clamp (highFreqIdx, 0, 4))];

        highSoften.setBypass();

        if (model == 0)
        {
            charHigh.setHighShelf (16500.0f, -0.80f, 0.70f);
            high.setHighShelf     (fHigh, highDb, 0.58f);
        }
        else if (model == 1)
        {
            charHigh.setBell (12500.0f, 0.50f, 0.62f);
            high.setBell     (fHigh, highDb * 1.06f, 0.62f);
            if (highDb > 0.5f)
                highSoften.setHighShelf (17500.0f, -std::max (0.0f, highDb) * 0.25f, 0.70f);
        }
        else if (model == 2)
        {
            charHigh.setBell (2600.0f, 0.55f, 0.85f);
            const float highQ = 0.72f + std::abs (highDb) * 0.068f;
            high.setHighShelf (fHigh, highDb, highQ);
        }
        else
        {
            charHigh.setBypass();
            high.setHighShelf (fHigh, highDb, 0.90f);
        }

        anyActive = charHigh.isActive() || high.isActive() || highSoften.isActive();
    }

    bool isActive() const noexcept { return anyActive; }

    inline void processStereoBlock (float* L, float* R, int numSamples) noexcept
    {
        if (! anyActive) return;
        charHigh.processStereoBlock   (L, R, numSamples);
        high.processStereoBlock       (L, R, numSamples);
        highSoften.processStereoBlock (L, R, numSamples);
    }

    inline void processMonoBlock (float* buf, int numSamples) noexcept
    {
        if (! anyActive) return;
        charHigh.processMonoBlock   (buf, numSamples);
        high.processMonoBlock       (buf, numSamples);
        highSoften.processMonoBlock (buf, numSamples);
    }

private:
    double sr = 88200.0;
    bool anyActive = false;
    TptSvfStereo charHigh, high, highSoften;
};

//==============================================================================
// EQ de Consola por Microfono (1x Clean, 0 muestras de latencia, 0.0% CPU en OFF)
// Permite elegir modelo independiente (Neve/Pultec/API/SSL) en Mic 2, 3 y 4
//==============================================================================
class ChannelConsoleEq1x
{
public:
    void prepare (double sampleRate)
    {
        linStage.prepare  (sampleRate);
        highStage.prepare (sampleRate);
        reset();
    }

    void reset()
    {
        linStage.reset();
        highStage.reset();
    }

    void updateParameters (bool enabled, int eqModel, float hpfHz,
                           int lowFreqIdx, float lowDb,
                           int midFreqIdx, float midDb,
                           int highFreqIdx, float highDb)
    {
        if (! enabled)
        {
            if (active)
                reset();
            active = false;
            return;
        }

        const int m = std::clamp (eqModel, 0, 3);
        const bool anyBandMoved = (hpfHz > 22.0f)
                               || (std::abs (lowDb)  >= 0.01f)
                               || (std::abs (midDb)  >= 0.01f)
                               || (std::abs (highDb) >= 0.01f);
        // En SSL 4000E sin bandas activas sale en bypass real (0% CPU); en Neve/Pultec/API preserva su caracter analogico
        const bool hasAnalogChar = (m != 3);
        if (! anyBandMoved && ! hasAnalogChar)
        {
            if (active)
                reset();
            active = false;
            return;
        }

        linStage.updateParameters  (m, hpfHz, lowFreqIdx, lowDb, midFreqIdx, midDb, highFreqIdx, highDb);
        highStage.updateParameters (m, highFreqIdx, highDb);
        active = true;
    }

    bool isActive() const noexcept { return active; }

    inline void processStereoBlock (float* L, float* R, int numSamples) noexcept
    {
        if (! active) return;
        linStage.processStereoBlock  (L, R, numSamples);
        highStage.processStereoBlock (L, R, numSamples);
    }

    inline void processMonoBlock (float* buf, int numSamples) noexcept
    {
        if (! active) return;
        linStage.processMonoBlock  (buf, numSamples);
        highStage.processMonoBlock (buf, numSamples);
    }

private:
    bool active = false;
    ConsoleEqLinearStage linStage;
    ConsoleEqHighStage   highStage;
};

//==============================================================================
// Compresor Vintage Inteligente (v2.0 — Bloques con ramas izadas + registros)
//==============================================================================
class VintageCompressor
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        const float fs = static_cast<float> (sr);

        scHpf.prepare (sr);
        scHpf.setHighPass (120.0f, 0.7071f);
        percepSubHp.prepare (sr);
        percepSubHp.setHighPass (30.0f, 0.7071f);
        percepMidPeak.prepare (sr);
        percepMidPeak.setPeak (3000.0f, 1.0f, 0.85f);
        optoEmph.prepare (sr);
        optoEmph.setHighShelf (2800.0f, 1.4f);

        rmsCoeff = 1.0f - std::exp (-1.0f / (0.012f * fs));
        // Recuperacion de aire por sobre la banda de sibilancia (10.5 kHz) para no exagerar las "S"
        airLpCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 10500.0f / fs);

        // Memoria fisica de fotocelda T4B (LA-2A): carga de fosforo (~380 ms) y descarga lenta (~2.6 s)
        optoMemAtkCoeff   = 1.0f - std::exp (-1.0f / (0.380f * fs));
        optoMemRelCoeff   = 1.0f - std::exp (-1.0f / (2.600f * fs));
        optoRelShortCoeff = std::exp (-1.0f / (0.450f * fs));
        optoRelLongCoeff  = std::exp (-1.0f / (2.300f * fs));

        reset();
    }

    void reset()
    {
        envFast.fill (0.0f);
        envSlow.fill (0.0f);
        optoMemory.fill (0.0f);
        rmsSq.fill (0.0f);
        fbOut.fill (0.0f);
        airLpState.fill (0.0f);
        scHpf.reset();
        percepSubHp.reset();
        percepMidPeak.reset();
        optoEmph.reset();
        gainReductionDb.store (0.0f);
    }

    void configure (int compType, float thresholdDb, bool useScFilter, bool linkStereo,
                    bool enableHarmonicGrit = true)
    {
        model = compType;
        thresh = thresholdDb;
        scFilterOn = useScFilter;
        stereoLinked = linkStereo;
        allowGrit = enableHarmonicGrit;

        const float depth = std::clamp (-thresholdDb / 40.0f, 0.0f, 1.0f);
        const float extremeTaper = 1.0f - 0.16f * std::max (0.0f, (depth - 0.55f) / 0.45f);

        if (compType == 0)
        {
            ratio = 6.0f; attackMs = 0.35f; relFastMs = 45.0f; relSlowMs = 180.0f;
            kneeDb = 2.5f; isFeedback = true; isOpto = true; isVariMu = false;
            makeupDb = std::clamp ((-thresholdDb - 10.0f) * 0.36f, 0.0f, 11.5f);
        }
        else if (compType == 1)
        {
            ratio = 3.5f; attackMs = 6.2f; relFastMs = 62.0f; relSlowMs = 640.0f;
            kneeDb = 6.5f; isFeedback = true; isOpto = true; isVariMu = false;
            makeupDb = std::clamp ((-thresholdDb - 10.0f) * 0.27f * extremeTaper, 0.0f, 7.6f);
        }
        else if (compType == 2)
        {
            ratio = 2.2f; attackMs = 9.5f; relFastMs = 140.0f; relSlowMs = 400.0f;
            kneeDb = 8.5f; isFeedback = true; isOpto = true; isVariMu = true;
            makeupDb = std::clamp ((-thresholdDb - 10.0f) * 0.32f * extremeTaper, 0.0f, 9.2f);
        }
        else
        {
            ratio = 14.0f; attackMs = 0.22f; relFastMs = 40.0f; relSlowMs = 120.0f;
            kneeDb = 2.0f; isFeedback = true; isOpto = true; isVariMu = false;
            makeupDb = 6.5f;
        }

        const float fs = static_cast<float> (sr);
        atkCoeff     = std::exp (-1.0f / (0.001f * attackMs  * fs));
        atkSlowCoeff = std::exp (-1.0f / (0.001f * (attackMs + 1.8f) * fs));
        relFastCoeff = std::exp (-1.0f / (0.001f * relFastMs * fs));
        relSlowCoeff = std::exp (-1.0f / (0.001f * relSlowMs * fs));
        makeupLin    = juce::Decibels::decibelsToGain (makeupDb);
    }

    inline void processStereoBlock (float* L, float* R, int numSamples, float wetMix, float& frameMaxGr) noexcept
    {
        const bool doFeedback = isFeedback;
        const bool doScFilter = scFilterOn;
        const bool doOptoEmph = (model == 1);
        const bool doLink     = stereoLinked;
        const bool doGrit     = allowGrit;
        const bool doAir      = (model != 3);
        const bool isFetGrit  = (model == 0 || model == 3);
        const bool isVariMuL  = isVariMu;
        const float dryMix    = 1.0f - wetMix;
        const float lMakeup   = makeupLin;
        const float lAirCoeff = airLpCoeff;

        float lFb0 = fbOut[0], lFb1 = fbOut[1];
        float lAir0 = airLpState[0], lAir1 = airLpState[1];
        float maxGr = frameMaxGr;

        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = L[i];
            const float inR = R[i];

            const float srcL = doFeedback ? lFb0 : inL;
            const float srcR = doFeedback ? lFb1 : inR;

            float detL = percepMidPeak.processSample (0, percepSubHp.processSample (0, srcL));
            float detR = percepMidPeak.processSample (1, percepSubHp.processSample (1, srcR));

            if (doScFilter)
            {
                detL = scHpf.processSample (0, detL);
                detR = scHpf.processSample (1, detR);
            }

            if (doOptoEmph)
            {
                detL = optoEmph.processSample (0, detL);
                detR = optoEmph.processSample (1, detR);
            }

            float grL = 0.0f, grR = 0.0f;
            if (doLink)
            {
                const float detVal = isVariMuL
                    ? std::sqrt (0.5f * (detL * detL + detR * detR) + 1e-12f)
                    : std::max (std::abs (detL), std::abs (detR));
                grL = grR = computeChannelGr (0, detVal);
                envFast[1]    = envFast[0];
                envSlow[1]    = envSlow[0];
                optoMemory[1] = optoMemory[0];
                rmsSq[1]      = rmsSq[0];
            }
            else
            {
                grL = computeChannelGr (0, std::abs (detL));
                grR = computeChannelGr (1, std::abs (detR));
            }

            float compL = inL * AnalogDspFast::fastDbToGain (-grL);
            float compR = inR * AnalogDspFast::fastDbToGain (-grR);

            lFb0 = compL;
            lFb1 = compR;

            const float avgGr = 0.5f * (grL + grR);

            if (doGrit && avgGr > 2.0f)
            {
                const float grit = std::clamp ((avgGr - 2.0f) * 0.011f, 0.0f, 0.14f);
                if (isFetGrit)
                {
                    const float g = 1.0f + grit * 0.85f;
                    const float norm = 1.0f / (1.0f + grit * 0.68f);
                    compL = AnalogDspFast::fastTanh (compL * g) * norm;
                    compR = AnalogDspFast::fastTanh (compR * g) * norm;
                }
                else
                {
                    const float bias = 0.02f * grit;
                    const float biasTanh = AnalogDspFast::fastTanh (bias);
                    compL = AnalogDspFast::fastTanh (compL + bias) - biasTanh;
                    compR = AnalogDspFast::fastTanh (compR + bias) - biasTanh;
                }
            }

            if (doAir)
            {
                lAir0 += lAirCoeff * (compL - lAir0);
                lAir1 += lAirCoeff * (compR - lAir1);
                if (avgGr > 0.3f)
                {
                    const float airBoost = std::clamp ((avgGr - 0.3f) * 0.017f, 0.0f, 0.16f);
                    compL += (compL - lAir0) * airBoost;
                    compR += (compR - lAir1) * airBoost;
                }
            }

            L[i] = inL * dryMix + (compL * lMakeup) * wetMix;
            R[i] = inR * dryMix + (compR * lMakeup) * wetMix;

            const float m = std::max (grL, grR);
            if (m > maxGr) maxGr = m;
        }

        fbOut[0] = lFb0; fbOut[1] = lFb1;
        airLpState[0] = lAir0; airLpState[1] = lAir1;
        frameMaxGr = maxGr;
    }

    inline void processStereoSample (float& inL, float& inR, float wetMix, float& frameMaxGr) noexcept
    {
        processStereoBlock (&inL, &inR, 1, wetMix, frameMaxGr);
    }

    void publishGr (float maxGr) noexcept { gainReductionDb.store (maxGr, std::memory_order_relaxed); }
    float getGainReductionDb() const { return gainReductionDb.load (std::memory_order_relaxed); }

private:
    inline float computeChannelGr (int ch, float detLevel) noexcept
    {
        const auto c = static_cast<size_t> (ch & 1);

        rmsSq[c] += rmsCoeff * (detLevel * detLevel - rmsSq[c]);
        const float rmsVal = std::sqrt (std::max (0.0f, rmsSq[c]));
        const float effectiveLevel = isVariMu ? (0.45f * rmsVal + 0.55f * detLevel)
                                              : ((model == 1) ? (0.30f * rmsVal + 0.70f * detLevel) : detLevel);

        const float levelDb = AnalogDspFast::fastGainToDb (effectiveLevel + 1.0e-6f);

        float overDb = 0.0f;
        const float diff = levelDb - thresh;
        if (2.0f * diff < -kneeDb)
            overDb = 0.0f;
        else if (2.0f * std::abs (diff) <= kneeDb)
            overDb = (diff + kneeDb * 0.5f) * (diff + kneeDb * 0.5f) / (2.0f * kneeDb);
        else
            overDb = diff;

        const float effRatio = isVariMu ? (1.55f + std::clamp (overDb * 0.24f, 0.0f, 3.4f)) : ratio;
        const float targetGrDb = overDb * (1.0f - 1.0f / effRatio);

        float effAtk = atkCoeff;
        if (model == 0)
        {
            const float crest = detLevel / (rmsVal + 1e-4f);
            const float crestBlend = std::clamp ((crest - 2.2f) * 0.35f, 0.0f, 0.65f);
            effAtk = atkCoeff * (1.0f - crestBlend) + atkSlowCoeff * crestBlend;
        }

        if (targetGrDb > envFast[c])
            envFast[c] = effAtk * envFast[c] + (1.0f - effAtk) * targetGrDb;
        else
            envFast[c] = relFastCoeff * envFast[c] + (1.0f - relFastCoeff) * targetGrDb;

        if (isOpto)
        {
            if (model == 1)
            {
                // LA-2A T4B: carga de fosforo en notas sostenidas (450 ms -> 2.3 s)
                // con piso firme (0.34) para transiciones vocales parejas sin bombeo
                const float driveCharge = std::clamp (targetGrDb / 9.0f, 0.0f, 1.0f);
                const float memCoeff = (driveCharge > optoMemory[c]) ? optoMemAtkCoeff : optoMemRelCoeff;
                optoMemory[c] += memCoeff * (driveCharge - optoMemory[c]);
                const float mem = optoMemory[c];

                const float dynRelSlow = optoRelShortCoeff + mem * (optoRelLongCoeff - optoRelShortCoeff);

                if (targetGrDb > envSlow[c])
                    envSlow[c] = effAtk * envSlow[c] + (1.0f - effAtk) * targetGrDb;
                else
                    envSlow[c] = dynRelSlow * envSlow[c] + (1.0f - dynRelSlow) * targetGrDb;

                const float slowWeight = 0.34f + 0.32f * mem;
                return (1.0f - slowWeight) * envFast[c] + slowWeight * envSlow[c];
            }

            if (targetGrDb > envSlow[c])
                envSlow[c] = effAtk * envSlow[c] + (1.0f - effAtk) * targetGrDb;
            else
                envSlow[c] = relSlowCoeff * envSlow[c] + (1.0f - relSlowCoeff) * targetGrDb;

            const float slowWeight = (model == 0) ? 0.28f : 0.34f;
            return (1.0f - slowWeight) * envFast[c] + slowWeight * envSlow[c];
        }

        return envFast[c];
    }

    double sr = 44100.0;
    int model = 0;
    float thresh = -16.0f, ratio = 4.0f, attackMs = 0.6f, relFastMs = 55.0f, relSlowMs = 150.0f;
    float kneeDb = 3.0f, makeupDb = 0.0f, makeupLin = 1.0f;
    float atkCoeff = 0.9f, atkSlowCoeff = 0.95f, relFastCoeff = 0.99f, relSlowCoeff = 0.999f;
    float rmsCoeff = 0.001f, airLpCoeff = 0.25f;
    float optoMemAtkCoeff = 0.00006f, optoMemRelCoeff = 0.000008f;
    float optoRelShortCoeff = 0.99995f, optoRelLongCoeff = 0.99999f;
    bool isFeedback = false, isOpto = false, isVariMu = false, scFilterOn = false, stereoLinked = true;
    bool allowGrit = true;

    std::array<float, 2> envFast    { 0.0f, 0.0f };
    std::array<float, 2> envSlow    { 0.0f, 0.0f };
    std::array<float, 2> optoMemory { 0.0f, 0.0f };
    std::array<float, 2> rmsSq   { 0.0f, 0.0f };
    std::array<float, 2> fbOut   { 0.0f, 0.0f };
    std::array<float, 2> airLpState { 0.0f, 0.0f };
    StereoBiquad scHpf, percepSubHp, percepMidPeak, optoEmph;
    std::atomic<float> gainReductionDb { 0.0f };
};

//==============================================================================
// Cadena Analogica 2x HQ Inteligente (v2.0 — Bloques en registros + 0 ramas)
//==============================================================================
class OversampledConsoleChain
{
public:
    OversampledConsoleChain()
        : oversampling (2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true)
    {}

    void prepare (double baseSampleRate, int maxBlockSize)
    {
        oversampling.initProcessing (static_cast<size_t> (maxBlockSize));
        const double osRate = baseSampleRate * 2.0;

        bypassLatencySamples = std::max (0, static_cast<int> (oversampling.getLatencyInSamples()));
        bypassDelayL.assign (static_cast<size_t> (bypassLatencySamples + 1), 0.0f);
        bypassDelayR.assign (static_cast<size_t> (bypassLatencySamples + 1), 0.0f);
        bypassWritePos = 0;

        eqLin1x.prepare        (baseSampleRate);
        mainComp1x.prepare     (baseSampleRate);
        parallelComp1x.prepare (baseSampleRate);

        eqHigh2x.prepare   (osRate);
        eqHigh1x.prepare   (baseSampleRate);
        preamp2x.prepare   (osRate);
        preamp1x.prepare   (baseSampleRate);
        eqWarmth2x.prepare (osRate);
        eqWarmth1x.prepare (baseSampleRate);

        hqInitialized = false;
        wasBypassedHq = false;
        reset();
    }

    void reset()
    {
        oversampling.reset();
        std::fill (bypassDelayL.begin(), bypassDelayL.end(), 0.0f);
        std::fill (bypassDelayR.begin(), bypassDelayR.end(), 0.0f);
        bypassWritePos = 0;
        eqLin1x.reset();
        mainComp1x.reset();
        parallelComp1x.reset();
        eqHigh2x.reset();   eqHigh1x.reset();
        preamp2x.reset();   preamp1x.reset();
        eqWarmth2x.reset(); eqWarmth1x.reset();
        activeGrDb.store (0.0f);
    }

    int getOversampledLatencySamples() const
    {
        return static_cast<int> (oversampling.getLatencyInSamples());
    }

    float getMainCompGrDb() const { return activeGrDb.load (std::memory_order_relaxed); }
    void  clearGr() noexcept      { activeGrDb.store (0.0f, std::memory_order_relaxed); }

    void updateEq (int eqModel, float hpfHz,
                   int lowFreqIdx, float lowDb,
                   int midFreqIdx, float midDb,
                   int highFreqIdx, float highDb)
    {
        eqLin1x.updateParameters  (eqModel, hpfHz, lowFreqIdx, lowDb, midFreqIdx, midDb, highFreqIdx, highDb);
        eqHigh2x.updateParameters (eqModel, highFreqIdx, highDb);
        eqHigh1x.updateParameters (eqModel, highFreqIdx, highDb);
    }

    void configureComps (int compType, float thresholdDb, bool useScFilter, bool linkStereo)
    {
        mainComp1x.configure (compType, thresholdDb, useScFilter, linkStereo, true);
        parallelComp1x.configure (3, -24.0f, true, true, true);
    }

    struct ChainSettings
    {
        bool hqOversampling = true;
        int routingOrder = 0; // 0: EQ -> Comp, 1: Comp -> EQ
        bool eqOn = true;
        bool compOn = true;
        float compMix = 1.0f;
        bool parallelOn = false;
        float parallelAmount = 0.35f;
        int tubeCircuit = 0;
        float tubeDrive = 0.20f;
    };

    void processBlock (juce::AudioBuffer<float>& buffer, const ChainSettings& s)
    {
        if (buffer.getNumChannels() < 2 || buffer.getNumSamples() <= 0) return;

        if (! hqInitialized)
        {
            lastHqActive = s.hqOversampling;
            hqInitialized = true;
        }
        else if (s.hqOversampling != lastHqActive)
        {
            oversampling.reset();
            eqHigh2x.reset();   eqHigh1x.reset();
            preamp2x.reset();   preamp1x.reset();
            eqWarmth2x.reset(); eqWarmth1x.reset();
            lastHqActive = s.hqOversampling;
        }

        const bool preampActive   = (s.tubeDrive > 0.003f);
        const int  eqModel        = eqLin1x.getModel();
        const float eqWarmthAmt   = s.eqOn ? eqLin1x.getWarmthDrive() : 0.0f;
        const bool eqWarmthActive = (eqWarmthAmt > 0.001f);
        const bool eqHighActive   = s.eqOn && eqHigh2x.isActive();
        const bool parallelActive = s.parallelOn && (s.parallelAmount > 0.001f);
        const bool compBeforeEq   = (s.routingOrder == 1);

        const int n = buffer.getNumSamples();
        auto* ptrL = buffer.getWritePointer (0);
        auto* ptrR = buffer.getWritePointer (1);

        auto runEqLinear1x = [&] ()
        {
            if (s.eqOn)
                eqLin1x.processStereoBlock (ptrL, ptrR, n);
        };

        auto runMainComp1x = [&] ()
        {
            if (! s.compOn)
            {
                activeGrDb.store (0.0f, std::memory_order_relaxed);
                return;
            }
            float maxMainGr = 0.0f;
            mainComp1x.processStereoBlock (ptrL, ptrR, n, s.compMix, maxMainGr);
            mainComp1x.publishGr (maxMainGr);
            activeGrDb.store (maxMainGr, std::memory_order_relaxed);
        };

        auto runParallelComp1x = [&] ()
        {
            if (! parallelActive) return;
            float maxParGr = 0.0f;
            parallelComp1x.processStereoBlock (ptrL, ptrR, n, s.parallelAmount, maxParGr);
            parallelComp1x.publishGr (maxParGr);
        };

        auto runNonlinearStage = [&] ()
        {
            if (! (eqHighActive || preampActive || eqWarmthActive))
            {
                if (s.hqOversampling && bypassLatencySamples > 0)
                {
                    if (! wasBypassedHq)
                    {
                        std::fill (bypassDelayL.begin(), bypassDelayL.end(), 0.0f);
                        std::fill (bypassDelayR.begin(), bypassDelayR.end(), 0.0f);
                        bypassWritePos = 0;
                        wasBypassedHq = true;
                    }
                    const size_t len = bypassDelayL.size();
                    for (int i = 0; i < n; ++i)
                    {
                        const size_t readPos = (bypassWritePos + len - static_cast<size_t> (bypassLatencySamples)) % len;
                        bypassDelayL[bypassWritePos] = ptrL[i];
                        bypassDelayR[bypassWritePos] = ptrR[i];
                        ptrL[i] = bypassDelayL[readPos];
                        ptrR[i] = bypassDelayR[readPos];
                        bypassWritePos = (bypassWritePos + 1) % len;
                    }
                }
                return;
            }

            if (s.hqOversampling)
            {
                if (wasBypassedHq)
                {
                    oversampling.reset();
                    wasBypassedHq = false;
                }
                juce::dsp::AudioBlock<float> block (buffer);
                auto upBlock = oversampling.processSamplesUp (block);
                auto* uL = upBlock.getChannelPointer (0);
                auto* uR = upBlock.getChannelPointer (1);
                const size_t upN = upBlock.getNumSamples();

                // Banda aguda 10/12/16 kHz a 2x HQ (cero cramping analogico) antes de preamp y calor
                if (eqHighActive)
                    eqHigh2x.processStereoBlock (uL, uR, static_cast<int> (upN));
                if (preampActive)
                    preamp2x.processStereoBlock (uL, uR, upN, s.tubeCircuit, s.tubeDrive);
                if (eqWarmthActive)
                    eqWarmth2x.processStereoBlock (uL, uR, upN, eqModel, eqWarmthAmt);

                oversampling.processSamplesDown (block);
            }
            else
            {
                const auto uN = static_cast<size_t> (n);
                if (eqHighActive)
                    eqHigh1x.processStereoBlock (ptrL, ptrR, n);
                if (preampActive)
                    preamp1x.processStereoBlock (ptrL, ptrR, uN, s.tubeCircuit, s.tubeDrive);
                if (eqWarmthActive)
                    eqWarmth1x.processStereoBlock (ptrL, ptrR, uN, eqModel, eqWarmthAmt);
            }
        };

        if (compBeforeEq)
        {
            runMainComp1x();
            runEqLinear1x();
            runNonlinearStage();
            runParallelComp1x();
        }
        else
        {
            runEqLinear1x();
            runNonlinearStage();
            runMainComp1x();
            runParallelComp1x();
        }
    }

private:
    juce::dsp::Oversampling<float> oversampling;
    std::vector<float> bypassDelayL, bypassDelayR;
    int bypassLatencySamples = 0;
    size_t bypassWritePos = 0;
    bool wasBypassedHq = false;

    ConsoleEqLinearStage eqLin1x;
    ConsoleEqHighStage eqHigh2x, eqHigh1x;
    VintageCompressor mainComp1x, parallelComp1x;
    AnalogPreampStage preamp2x, preamp1x;
    ConsoleEqWarmthStage eqWarmth2x, eqWarmth1x;

    bool hqInitialized = false;
    bool lastHqActive = true;
    std::atomic<float> activeGrDb { 0.0f };
};
