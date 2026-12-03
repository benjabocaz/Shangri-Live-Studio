#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <atomic>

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
// Filtro Biquad Estéreo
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

    void setBypass() { b0 = 1.0f; b1 = b2 = a1 = a2 = 0.0f; }

    void setHighPass (float freq, float q = 0.7071f)
    {
        freq = std::clamp (freq, 18.0f, static_cast<float> (sr * 0.45));
        const float w0 = juce::MathConstants<float>::twoPi * freq / static_cast<float> (sr);
        const float cosw = std::cos (w0);
        const float alpha = std::sin (w0) / (2.0f * q);
        setNormalized ((1.0f + cosw) * 0.5f, -(1.0f + cosw), (1.0f + cosw) * 0.5f,
                       1.0f + alpha, -2.0f * cosw, 1.0f - alpha);
    }

    void setLowPass (float freq, float q = 0.7071f)
    {
        freq = std::clamp (freq, 40.0f, static_cast<float> (sr * 0.45));
        const float w0 = juce::MathConstants<float>::twoPi * freq / static_cast<float> (sr);
        const float cosw = std::cos (w0);
        const float alpha = std::sin (w0) / (2.0f * q);
        setNormalized ((1.0f - cosw) * 0.5f, 1.0f - cosw, (1.0f - cosw) * 0.5f,
                       1.0f + alpha, -2.0f * cosw, 1.0f - alpha);
    }

    void setPeak (float freq, float gainDb, float q = 1.0f)
    {
        if (std::abs (gainDb) < 0.01f) { setBypass(); return; }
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
        const auto c = static_cast<size_t> (ch & 1);
        const float y = b0 * x + z1[c];
        z1[c] = b1 * x - a1 * y + z2[c];
        z2[c] = b2 * x - a2 * y;
        return y;
    }

    void processBuffer (juce::AudioBuffer<float>& buffer) noexcept
    {
        const int numCh = std::min (2, buffer.getNumChannels());
        const int numSamples = buffer.getNumSamples();
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* data = buffer.getWritePointer (ch);
            for (int i = 0; i < numSamples; ++i)
                data[i] = processSample (ch, data[i]);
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
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    std::array<float, 2> z1 { 0.0f, 0.0f };
    std::array<float, 2> z2 { 0.0f, 0.0f };
};

//==============================================================================
// Filtro TPT State Variable Filter (Zero-Delay Feedback - estilo Cytomic)
//==============================================================================
class TptSvfStereo
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 176400.0;
        reset();
    }

    void reset()
    {
        ic1eq = { 0.0f, 0.0f };
        ic2eq = { 0.0f, 0.0f };
        hp1State = { 0.0f, 0.0f };
    }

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

private:
    double sr = 176400.0;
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
// Etapa de Preamp Analógico Optimizada (fastTanh / fastAtan en 4x HQ)
//==============================================================================
class AnalogPreampStage
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 176400.0;
        const float fs = static_cast<float> (sr);
        lowCoeff      = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 115.0f   / fs);
        midCoeff      = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 1750.0f  / fs);
        highCoeff     = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 12500.0f / fs);
        fluxCoeff     = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 80.0f    / fs);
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

    inline float processSample (int ch, float x, int circuit, float drive, bool speakerBreakup) noexcept
    {
        const auto c = static_cast<size_t> (ch & 1);
        const float d = std::clamp (drive, 0.0f, 1.0f);

        lowState[c]  += lowCoeff  * (x - lowState[c]);
        midState[c]  += midCoeff  * (x - midState[c]);
        highState[c] += highCoeff * (x - highState[c]);

        const float lows  = lowState[c];
        const float mids  = midState[c] - lowState[c];
        const float highs = x - highState[c];

        const float absX = std::abs (x);
        const float sCoeff = (absX > sagEnv[c]) ? sagAtkCoeff : sagRelCoeff;
        sagEnv[c] += sCoeff * (absX - sagEnv[c]);

        fluxState[c] += fluxCoeff * (x - fluxState[c]);
        const float magDrive = fluxState[c] * (1.0f + d * 1.45f);
        const float satFlux  = AnalogDspFast::fastTanh (magDrive) / (1.0f + d * 1.15f);
        hystState[c] += hystCoeff * (satFlux - hystState[c]);
        const float coreFlux = 0.65f * satFlux + 0.35f * hystState[c];
        const float hystDiff = (x - fluxState[c]);

        float y = x;

        if (circuit == 0) // NEVE CLASS-A
        {
            slewState[c] = x;
            const float pre = 1.0f + d * 1.38f;
            const float xFed = (x + lows * (0.16f * d) + coreFlux * (0.18f * d) + hystDiff * (0.05f * d)) * pre;
            const float bias = 0.058f * d + 0.032f * d * sagEnv[c];
            const float shaped = AnalogDspFast::fastTanh (xFed + bias) - AnalogDspFast::fastTanh (bias);
            const float ironLoss = shaped - highs * (0.07f * d);
            y = ironLoss / (1.0f + d * 1.36f);
        }
        else if (circuit == 1) // PULTEC 12AX7
        {
            slewState[c] = x;
            const float sag = 1.0f / (1.0f + sagEnv[c] * 0.28f * d);
            const float pre = (1.0f + d * 1.32f) * sag;
            const float cathodeShift = 0.065f * d * sagEnv[c];
            const float xIn = (x + coreFlux * (0.14f * d)) * pre - cathodeShift;

            float shaped = 0.0f;
            if (xIn >= 0.0f)
                shaped = AnalogDspFast::fastTanh (xIn * 1.08f) * (1.0f / 1.08f);
            else
                shaped = (2.0f / juce::MathConstants<float>::pi) * AnalogDspFast::fastAtan (xIn * 0.92f) * 1.08f;

            y = (shaped + cathodeShift * 0.28f + highs * (0.05f * d)) / (1.0f + d * 1.24f);
        }
        else if (circuit == 2) // API 2520
        {
            const float pre = 1.0f + d * 1.45f;
            const float maxSlew = juce::jmap (d, 0.0f, 1.0f, 1.15f, 0.42f);
            const float dx = x - slewState[c];
            const float slewLim = AnalogDspFast::fastTanh ((dx * slewScale) / maxSlew) * maxSlew * invSlewScale;
            slewState[c] += slewLim;
            const float xSlew = slewState[c];

            const float xFed = (xSlew - lows * (0.05f * d) + mids * (0.20f * d) + coreFlux * (0.14f * d)) * pre;
            const float shaped = xFed / std::sqrt (1.0f + 0.55f * xFed * xFed);
            y = (shaped + lows * (0.07f * d)) / (1.0f + d * 1.38f);
        }
        else // SSL CLEAN
        {
            slewState[c] = x;
            const float pre = 1.0f + d * 0.75f;
            const float xIn = (x + hystDiff * (0.03f * d)) * pre;
            const float shaped = 0.55f * AnalogDspFast::fastTanh (xIn)
                               + 0.45f * (xIn / std::sqrt (1.0f + 0.25f * xIn * xIn));
            y = (shaped + highs * (0.04f * d)) / (1.0f + d * 0.72f);
        }

        if (speakerBreakup)
        {
            const float spkIn = y * (1.18f + d * 0.40f) + coreFlux * 0.22f;
            const float spkSat = AnalogDspFast::fastTanh (spkIn + 0.03f * d);
            y = 0.72f * spkSat + 0.28f * y;
        }

        const float fizzActivity = std::clamp ((d - 0.18f) * 1.25f + (speakerBreakup ? 0.35f : 0.0f), 0.0f, 1.0f);
        if (fizzActivity > 0.01f)
        {
            fizzLowState[c]  += fizzLowCoeff  * (y - fizzLowState[c]);
            fizzHighState[c] += fizzHighCoeff * (y - fizzHighState[c]);
            const float fizzBand = fizzHighState[c] - fizzLowState[c];
            const float absFizz = std::abs (fizzBand);
            fizzEnv[c] += ((absFizz > fizzEnv[c]) ? sagAtkCoeff : sagRelCoeff) * (absFizz - fizzEnv[c]);
            const float fizzOver = std::max (0.0f, fizzEnv[c] - 0.035f);
            const float fizzDuck = std::clamp (fizzOver * 1.85f * fizzActivity, 0.0f, 0.28f);
            y -= fizzBand * fizzDuck;
        }

        const float dc = y - dcIn[c] + dcCoeff * dcOut[c];
        dcIn[c] = y;
        dcOut[c] = dc;
        return dc;
    }

private:
    double sr = 176400.0;
    float lowCoeff = 0.004f, midCoeff = 0.06f, highCoeff = 0.35f, fluxCoeff = 0.003f, hystCoeff = 0.01f;
    float fizzLowCoeff = 0.10f, fizzHighCoeff = 0.20f;
    float sagAtkCoeff = 0.002f, sagRelCoeff = 0.00012f;
    float dcCoeff = 0.9998f;
    float slewScale = 1.0f, invSlewScale = 1.0f;
    std::array<float, 2> lowState {}, midState {}, highState {}, fluxState {}, hystState {}, slewState {};
    std::array<float, 2> fizzLowState {}, fizzHighState {}, fizzEnv {};
    std::array<float, 2> sagEnv {}, dcIn {}, dcOut {};
};

//==============================================================================
// Modelado Físico de Gabinetes + Control Dinámico de Palm-Mutes / Medios-Graves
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

    void configure (int sourceIdx, float driveAmount, float offAxisNorm = 0.0f)
    {
        active = false;
        stereoSpreadAmount = 0.0f;
        isBassCab = false;
        cabDrive = std::clamp (driveAmount, 0.0f, 1.0f);
        const float offAx = std::clamp (offAxisNorm, 0.0f, 1.0f);

        for (int ch = 0; ch < 2; ++ch)
        {
            hpf[ch].setBypass(); lpf1[ch].setBypass(); lpf2[ch].setBypass();
            boxRes[ch].setBypass(); cabBody[ch].setBypass();
            coneNotch1[ch].setBypass(); coneNotch2[ch].setBypass(); coneEdge[ch].setBypass();
        }

        if (sourceIdx == 4) // GUITAR CAB (MONO)
        {
            active = true;
            const float beamCut = juce::jmap (offAx, 0.0f, 1.0f, 5600.0f, 3450.0f);
            const float edgeDb  = juce::jmap (offAx, 0.0f, 1.0f, 3.6f, 0.6f) + cabDrive * 1.4f;

            for (int ch = 0; ch < 2; ++ch)
            {
                hpf[ch].setHighPass (86.0f, 0.85f);
                boxRes[ch].setPeak (118.0f, 3.4f, 2.2f);
                cabBody[ch].setPeak (480.0f, 2.0f + cabDrive * 1.0f, 1.15f);
                coneNotch1[ch].setPeak (1150.0f, -4.2f, 3.6f);
                coneNotch2[ch].setPeak (3150.0f, -3.5f, 4.2f);
                coneEdge[ch].setPeak (2250.0f, edgeDb, 1.75f);
                lpf1[ch].setLowPass (beamCut, 0.82f);
                lpf2[ch].setLowPass (beamCut * 1.08f, 0.72f);
            }
        }
        else if (sourceIdx == 5) // GUITAR CAB (STEREO)
        {
            active = true;
            stereoSpreadAmount = 0.36f;
            const float beamCutL = juce::jmap (offAx, 0.0f, 1.0f, 6100.0f, 3750.0f);
            const float beamCutR = juce::jmap (offAx, 0.0f, 1.0f, 5200.0f, 3300.0f);

            hpf[0].setHighPass (82.0f, 0.84f);
            boxRes[0].setPeak (124.0f, 3.2f, 2.1f);
            cabBody[0].setPeak (540.0f, 1.8f + cabDrive * 1.0f, 1.1f);
            coneNotch1[0].setPeak (1280.0f, -4.0f, 3.8f);
            coneNotch2[0].setPeak (3400.0f, -3.2f, 4.4f);
            coneEdge[0].setPeak (2550.0f, juce::jmap (offAx, 0.0f, 1.0f, 4.0f, 1.0f) + cabDrive * 1.5f, 1.8f);
            lpf1[0].setLowPass (beamCutL, 0.80f);
            lpf2[0].setLowPass (beamCutL * 1.08f, 0.72f);

            hpf[1].setHighPass (92.0f, 0.80f);
            boxRes[1].setPeak (108.0f, 3.6f, 1.9f);
            cabBody[1].setPeak (410.0f, 2.6f + cabDrive * 1.2f, 1.2f);
            coneNotch1[1].setPeak (980.0f,  -3.6f, 3.4f);
            coneNotch2[1].setPeak (2850.0f, -3.8f, 4.0f);
            coneEdge[1].setPeak (1950.0f, juce::jmap (offAx, 0.0f, 1.0f, 3.0f, 0.6f) + cabDrive * 1.3f, 1.55f);
            lpf1[1].setLowPass (beamCutR, 0.85f);
            lpf2[1].setLowPass (beamCutR * 1.10f, 0.74f);
        }
        else if (sourceIdx == 6) // BASS AMP (LOW END)
        {
            active = true;
            isBassCab = true;
            const float tweeterCut = juce::jmap (offAx, 0.0f, 1.0f, 4200.0f, 2600.0f);

            for (int ch = 0; ch < 2; ++ch)
            {
                hpf[ch].setHighPass (34.0f, 0.85f);
                boxRes[ch].setPeak (68.0f, 3.8f + cabDrive * 1.2f, 1.35f);
                cabBody[ch].setPeak (760.0f, 2.8f + cabDrive * 1.6f, 1.35f);
                coneNotch1[ch].setPeak (360.0f, -2.6f, 2.1f);
                coneNotch2[ch].setPeak (1850.0f, -2.4f, 2.8f);
                coneEdge[ch].setPeak (2450.0f, juce::jmap (offAx, 0.0f, 1.0f, 1.8f, -0.5f), 1.6f);
                lpf1[ch].setLowPass (tweeterCut, 0.82f);
                lpf2[ch].setLowPass (tweeterCut * 1.12f, 0.72f);
            }
        }
    }

    void processBuffer (juce::AudioBuffer<float>& buffer) noexcept
    {
        if (! active || buffer.getNumChannels() < 2) return;

        const int numSamples = buffer.getNumSamples();
        auto* L = buffer.getWritePointer (0);
        auto* R = buffer.getWritePointer (1);
        const float atkCoeff = isBassCab ? exAtkCoeffBass : exAtkCoeffGtr;
        const float satDrive = 1.08f + cabDrive * (isBassCab ? 0.95f : 1.35f);
        const float bias = (isBassCab ? 0.035f : 0.055f) * cabDrive;
        const float biasTanh = AnalogDspFast::fastTanh (bias);
        const float invNorm = 1.0f / (1.0f + cabDrive * 0.52f);

        auto processChannel = [&] (int ch, float x) noexcept -> float
        {
            const auto c = static_cast<size_t> (ch & 1);

            exLowState[c] += exLowCoeff * (x - exLowState[c]);
            const float absLow = std::abs (exLowState[c]);
            const float coeff = (absLow > exEnv[c]) ? atkCoeff : exRelCoeff;
            exEnv[c] += coeff * (absLow - exEnv[c]);
            const float excursionComp = 1.0f / (1.0f + exEnv[c] * (isBassCab ? 0.85f : 0.60f));

            float y = (AnalogDspFast::fastTanh (x * satDrive + bias) - biasTanh) * invNorm;
            y *= excursionComp;

            y = hpf[c].processSample (ch, y);
            y = boxRes[c].processSample (ch, y);
            y = cabBody[c].processSample (ch, y);
            y = coneNotch1[c].processSample (ch, y);
            y = coneNotch2[c].processSample (ch, y);
            y = coneEdge[c].processSample (ch, y);
            y = lpf1[c].processSample (ch, y);
            y = lpf2[c].processSample (ch, y);

            palmLowState[c]  += palmLowCoeff  * (y - palmLowState[c]);
            palmHighState[c] += palmHighCoeff * (y - palmHighState[c]);
            const float palmBand = palmHighState[c] - palmLowState[c];
            const float absPalm = std::abs (palmBand);
            palmEnv[c] += ((absPalm > palmEnv[c]) ? atkCoeff : exRelCoeff) * (absPalm - palmEnv[c]);
            const float palmOver = std::max (0.0f, palmEnv[c] - 0.055f);
            const float palmDuck = std::clamp (palmOver * (isBassCab ? 1.35f : 1.85f), 0.0f, 0.30f);
            y -= palmBand * palmDuck;

            if (isBassCab)
            {
                y *= 0.72f;
                y = AnalogDspFast::fastTanh (y * 0.92f) / 0.92f;
            }

            return y;
        };

        for (int i = 0; i < numSamples; ++i)
        {
            if (stereoSpreadAmount <= 0.001f)
            {
                const float monoIn = 0.5f * (L[i] + R[i]);
                const float out = processChannel (0, monoIn);
                L[i] = out;
                R[i] = out;
            }
            else
            {
                const float outL = processChannel (0, L[i]);
                const float outR = processChannel (1, R[i]);
                const float mid  = 0.5f * (outL + outR);
                const float side = 0.5f * (outL - outR) * (1.0f + stereoSpreadAmount);
                L[i] = mid + side;
                R[i] = mid - side;
            }
        }
    }

private:
    double sr = 44100.0;
    bool active = false;
    bool isBassCab = false;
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
// Modelado Físico de Monitores de Estudio (Altec 604, Yamaha NS-10M, JBL Wedge)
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
            xoverHz = 2000.0f;
            const float hfCut = juce::jmap (offAx, 0.0f, 1.0f, 12600.0f, 7800.0f);
            hpf.setHighPass    (88.0f, 0.68f);
            boxRes.setPeak     (125.0f, 1.1f, 1.2f);
            midDip.setPeak     (380.0f, -1.8f, 1.15f);
            hornPeak.setPeak   (1650.0f, juce::jmap (offAx, 0.0f, 1.0f, 4.8f, 2.6f), 0.92f);
            hornNotch.setPeak  (5200.0f, -1.4f, 2.4f);
            lpf.setLowPass     (hfCut, 0.76f);
        }
        else
        {
            xoverHz = 1800.0f;
            const float hfCut = juce::jmap (offAx, 0.0f, 1.0f, 13800.0f, 7200.0f);
            hpf.setHighPass    (72.0f, 0.85f);
            boxRes.setPeak     (105.0f, 2.6f, 1.55f);
            midDip.setPeak     (520.0f, -2.0f, 1.25f);
            hornPeak.setPeak   (3250.0f, juce::jmap (offAx, 0.0f, 1.0f, 3.8f, 1.0f), 1.30f);
            hornNotch.setPeak  (6400.0f, -2.2f, 3.0f);
            lpf.setLowPass     (hfCut, 0.80f);
        }

        const float t = std::tan (juce::MathConstants<float>::pi * xoverHz / static_cast<float> (sr));
        apCoeff = (t - 1.0f) / (t + 1.0f);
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

        for (int ch = 0; ch < numCh; ++ch)
        {
            const auto c = static_cast<size_t> (ch);
            auto* data = buffer.getWritePointer (ch);

            for (int i = 0; i < numSamples; ++i)
            {
                float x = data[i];

                x = hpf.processSample       (ch, x);
                x = boxRes.processSample    (ch, x);
                x = midDip.processSample    (ch, x);
                x = hornPeak.processSample  (ch, x);
                x = hornNotch.processSample (ch, x);
                x = lpf.processSample       (ch, x);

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
// EQ de Consola Analógica TPT-SVF
//==============================================================================
class ConsoleEqWithTubeStage
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 176400.0;
        const float fs = static_cast<float> (sr);
        eqWarmSplitCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 1800.0f / fs);
        dcCoeff          = std::exp (-juce::MathConstants<float>::twoPi * 5.0f / fs);
        hpf.prepare (sr);
        charLow.prepare (sr);
        charHigh.prepare (sr);
        low.prepare (sr);
        pultecDip.prepare (sr);
        mid.prepare (sr);
        high.prepare (sr);
        highSoften.prepare (sr);
        reset();
    }

    void reset()
    {
        hpf.reset();
        charLow.reset();
        charHigh.reset();
        low.reset();
        pultecDip.reset();
        mid.reset();
        high.reset();
        highSoften.reset();
        eqLowState.fill (0.0f);
        dcIn.fill (0.0f);
        dcOut.fill (0.0f);
    }

    void updateParameters (int eqModel, float hpfHz,
                           int lowFreqIdx, float lowDb,
                           int midFreqIdx, float midDb,
                           int highFreqIdx, float highDb,
                           bool /*tubeSync*/, int /*manualTubeIdx*/)
    {
        static constexpr std::array<float, 3> lowFreqs  { 60.0f, 110.0f, 220.0f };
        static constexpr std::array<float, 4> midFreqs  { 700.0f, 1600.0f, 3200.0f, 4800.0f };
        static constexpr std::array<float, 3> highFreqs { 10000.0f, 12000.0f, 16000.0f };

        const float fLow  = lowFreqs[static_cast<size_t> (std::clamp (lowFreqIdx, 0, 2))];
        const float fMid  = midFreqs[static_cast<size_t> (std::clamp (midFreqIdx, 0, 3))];
        const float fHigh = highFreqs[static_cast<size_t> (std::clamp (highFreqIdx, 0, 2))];

        currentModel = std::clamp (eqModel, 0, 3);

        const float lowBoost  = std::max (0.0f, lowDb  - 3.0f);
        const float midBoost  = std::max (0.0f, midDb  - 3.0f);
        const float highBoost = std::max (0.0f, highDb - 3.0f);

        lowInductorDrive = 0.0f;
        midInductorDrive = 0.0f;
        stageDrive = 0.0f;

        if (hpfHz > 22.0f)
            hpf.setHighPass (hpfHz, (currentModel == 0 || currentModel == 3) ? 0.80f : 0.7071f, (currentModel == 0 || currentModel == 3));
        else
            hpf.setBypass();

        pultecDip.setBypass();
        highSoften.setBypass();

        if (currentModel == 0)
        {
            charLow.setLowShelf  (105.0f,  0.65f, 0.65f);
            charHigh.setHighShelf(16500.0f,-0.80f, 0.70f);

            low.setLowShelf  (fLow, lowDb, 0.56f);
            mid.setBell      (fMid, midDb, 0.72f + std::abs (midDb) * 0.025f);
            high.setHighShelf(fHigh, highDb, 0.58f);

            lowInductorDrive = std::clamp (lowBoost * 0.012f, 0.0f, 0.12f);
            midInductorDrive = std::clamp (midBoost * 0.012f, 0.0f, 0.12f);
            stageDrive       = std::clamp ((lowBoost + midBoost + highBoost * 0.5f) * 0.006f, 0.0f, 0.09f);
        }
        else if (currentModel == 1)
        {
            charLow.setLowShelf  (68.0f,   0.55f, 0.60f);
            charHigh.setBell     (12500.0f, 0.50f, 0.62f);

            low.setLowShelf (fLow * 0.86f, lowDb * 1.15f, 0.52f);
            if (lowDb > 0.3f)
                pultecDip.setBell (fLow * 2.35f, -std::max (0.0f, lowDb) * 0.50f, 1.05f);

            mid.setBell (fMid, midDb, 0.54f);
            high.setBell (fHigh * 0.86f, highDb * 1.08f, 0.62f);
            if (highDb > 0.5f)
                highSoften.setHighShelf (17500.0f, -std::max (0.0f, highDb) * 0.25f, 0.70f);

            stageDrive = std::clamp ((lowBoost * 0.8f + highBoost * 0.5f + midBoost * 0.3f) * 0.006f, 0.0f, 0.10f);
        }
        else if (currentModel == 2)
        {
            charLow.setLowShelf (44.0f,  -0.45f, 0.72f);
            charHigh.setBell    (2600.0f, 0.55f, 0.85f);

            const float lowQ  = 0.72f + std::abs (lowDb)  * 0.068f;
            const float midQ  = 0.58f + std::abs (midDb)  * 0.195f;
            const float highQ = 0.72f + std::abs (highDb) * 0.068f;

            low.setLowShelf  (fLow, lowDb, lowQ);
            mid.setBell      (fMid, midDb, midQ);
            high.setHighShelf(fHigh * 0.88f, highDb, highQ);

            stageDrive = std::clamp ((lowBoost + midBoost * 0.8f + highBoost * 0.4f) * 0.006f, 0.0f, 0.10f);
        }
        else
        {
            charLow.setBypass();
            charHigh.setBypass();

            low.setLowShelf  (fLow, lowDb, 0.92f);
            mid.setBell      (fMid, midDb, 1.85f);
            high.setHighShelf(fHigh, highDb, 0.90f);

            stageDrive = 0.0f;
        }
    }

    inline void processSample (int ch, float& x) noexcept
    {
        const auto c = static_cast<size_t> (ch & 1);

        x = hpf.processSample (ch, x);
        x = charLow.processSample (ch, x);
        x = charHigh.processSample (ch, x);

        if (lowInductorDrive > 0.001f)
        {
            const float preLow = x;
            const float postLow = low.processSample (ch, x);
            const float delta = postLow - preLow;
            const float k = 1.0f + lowInductorDrive * 1.15f;
            const float bias = 0.014f * lowInductorDrive;
            const float satDelta = (AnalogDspFast::fastTanh (delta * k + bias) - AnalogDspFast::fastTanh (bias)) / k;
            x = preLow + satDelta;
        }
        else
        {
            x = low.processSample (ch, x);
        }

        x = pultecDip.processSample (ch, x);

        if (midInductorDrive > 0.001f)
        {
            const float preMid = x;
            const float postMid = mid.processSample (ch, x);
            const float delta = postMid - preMid;
            const float k = 1.0f + midInductorDrive * 1.20f;
            const float bias = 0.012f * midInductorDrive;
            const float satDelta = (AnalogDspFast::fastTanh (delta * k + bias) - AnalogDspFast::fastTanh (bias)) / k;
            x = preMid + satDelta;
        }
        else
        {
            x = mid.processSample (ch, x);
        }

        x = high.processSample (ch, x);
        x = highSoften.processSample (ch, x);

        if (stageDrive > 0.001f)
        {
            eqLowState[c] += eqWarmSplitCoeff * (x - eqLowState[c]);
            const float lowPart  = eqLowState[c];
            const float highPart = x - lowPart;

            float warmLow = lowPart;
            if (currentModel == 0)
            {
                const float g = 1.0f + stageDrive * 0.55f;
                const float bias = 0.020f * stageDrive;
                warmLow = (AnalogDspFast::fastTanh (lowPart * g + bias) - AnalogDspFast::fastTanh (bias)) / g;
            }
            else if (currentModel == 1)
            {
                const float g = 1.0f + stageDrive * 0.60f;
                const float bias = 0.024f * stageDrive;
                const float xIn = lowPart * g + bias;
                const float shaped = (xIn >= 0.0f)
                    ? (AnalogDspFast::fastTanh (xIn * 1.04f) * (1.0f / 1.04f))
                    : ((2.0f / juce::MathConstants<float>::pi) * AnalogDspFast::fastAtan (xIn * 0.96f) * 1.04f);
                warmLow = (shaped - AnalogDspFast::fastTanh (bias * 1.04f) * (1.0f / 1.04f)) / g;
            }
            else if (currentModel == 2)
            {
                const float g = 1.0f + stageDrive * 0.65f;
                const float xIn = lowPart * g;
                warmLow = (xIn / std::sqrt (1.0f + 0.35f * xIn * xIn)) / g;
            }

            const float y = warmLow + highPart;
            const float dc = y - dcIn[c] + dcCoeff * dcOut[c];
            dcIn[c] = y;
            dcOut[c] = dc;
            x = dc;
        }
    }

private:
    double sr = 176400.0;
    int currentModel = 0;
    float eqWarmSplitCoeff = 0.06f;
    float dcCoeff = 0.9998f;
    float lowInductorDrive = 0.0f;
    float midInductorDrive = 0.0f;
    float stageDrive = 0.0f;
    TptSvfStereo hpf, charLow, charHigh, low, pultecDip, mid, high, highSoften;
    std::array<float, 2> eqLowState { 0.0f, 0.0f };
    std::array<float, 2> dcIn { 0.0f, 0.0f };
    std::array<float, 2> dcOut { 0.0f, 0.0f };
};

//==============================================================================
// Compresor Vintage Inteligente (1176LN, LA-2A, Mastering Tube, Parallel Crush)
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
        airLpCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 9500.0f / fs);

        reset();
    }

    void reset()
    {
        envFast.fill (0.0f);
        envSlow.fill (0.0f);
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
                    bool enableHarmonicGrit = true, bool /*unusedLookahead*/ = false)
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

    inline void processStereoSample (float& inL, float& inR, float wetMix, float& frameMaxGr) noexcept
    {
        float srcL = isFeedback ? fbOut[0] : inL;
        float srcR = isFeedback ? fbOut[1] : inR;

        float detL = percepMidPeak.processSample (0, percepSubHp.processSample (0, srcL));
        float detR = percepMidPeak.processSample (1, percepSubHp.processSample (1, srcR));

        if (scFilterOn)
        {
            detL = scHpf.processSample (0, detL);
            detR = scHpf.processSample (1, detR);
        }

        if (model == 1)
        {
            detL = optoEmph.processSample (0, detL);
            detR = optoEmph.processSample (1, detR);
        }

        float grL = 0.0f, grR = 0.0f;

        if (stereoLinked)
        {
            const float detVal = (model == 2)
                ? std::sqrt (0.5f * (detL * detL + detR * detR) + 1e-12f)
                : std::max (std::abs (detL), std::abs (detR));
            grL = grR = computeChannelGr (0, detVal);
        }
        else
        {
            grL = computeChannelGr (0, std::abs (detL));
            grR = computeChannelGr (1, std::abs (detR));
        }

        const float gainL = AnalogDspFast::fastDbToGain (-grL);
        const float gainR = AnalogDspFast::fastDbToGain (-grR);

        float compL = inL * gainL;
        float compR = inR * gainR;

        fbOut[0] = compL;
        fbOut[1] = compR;

        const float avgGr = 0.5f * (grL + grR);

        if (allowGrit && avgGr > 2.0f)
        {
            const float grit = std::clamp ((avgGr - 2.0f) * 0.012f, 0.0f, 0.16f);
            if (model == 0 || model == 3)
            {
                const float g = 1.0f + grit * 0.90f;
                const float norm = 1.0f / (1.0f + grit * 0.72f);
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

        if (model != 3)
        {
            airLpState[0] += airLpCoeff * (compL - airLpState[0]);
            airLpState[1] += airLpCoeff * (compR - airLpState[1]);
            if (avgGr > 0.3f)
            {
                const float airL = compL - airLpState[0];
                const float airR = compR - airLpState[1];
                const float airBoost = std::clamp ((avgGr - 0.3f) * 0.024f, 0.0f, 0.22f);
                compL += airL * airBoost;
                compR += airR * airBoost;
            }
        }

        compL *= makeupLin;
        compR *= makeupLin;

        const float dryMix = 1.0f - wetMix;
        inL = inL * dryMix + compL * wetMix;
        inR = inR * dryMix + compR * wetMix;

        const float m = std::max (grL, grR);
        if (m > frameMaxGr) frameMaxGr = m;
    }

    void publishGr (float maxGr) noexcept { gainReductionDb.store (maxGr); }
    float getGainReductionDb() const { return gainReductionDb.load(); }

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
            if (targetGrDb > envSlow[c])
                envSlow[c] = effAtk * envSlow[c] + (1.0f - effAtk) * targetGrDb;
            else
                envSlow[c] = relSlowCoeff * envSlow[c] + (1.0f - relSlowCoeff) * targetGrDb;

            const float slowWeight = (model == 1) ? 0.50f : ((model == 0) ? 0.28f : 0.34f);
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
    bool isFeedback = false, isOpto = false, isVariMu = false, scFilterOn = false, stereoLinked = true;
    bool allowGrit = true;

    std::array<float, 2> envFast { 0.0f, 0.0f };
    std::array<float, 2> envSlow { 0.0f, 0.0f };
    std::array<float, 2> rmsSq   { 0.0f, 0.0f };
    std::array<float, 2> fbOut   { 0.0f, 0.0f };
    std::array<float, 2> airLpState { 0.0f, 0.0f };
    StereoBiquad scHpf, percepSubHp, percepMidPeak, optoEmph;
    std::atomic<float> gainReductionDb { 0.0f };
};

//==============================================================================
// Cadena Analógica Dual: TRACKING (1x, 0ms) y MIXING (4x HQ con Bypass Liviano)
//==============================================================================
class OversampledConsoleChain
{
public:
    OversampledConsoleChain()
        : oversampling (2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true)
    {}

    void prepare (double baseSampleRate, int maxBlockSize)
    {
        oversampling.initProcessing (static_cast<size_t> (maxBlockSize));
        const double osRate = baseSampleRate * 4.0;

        bypassLatencySamples = std::max (0, static_cast<int> (oversampling.getLatencyInSamples()));
        bypassDelayL.assign (static_cast<size_t> (bypassLatencySamples + 1), 0.0f);
        bypassDelayR.assign (static_cast<size_t> (bypassLatencySamples + 1), 0.0f);
        bypassWritePos = 0;

        preamp4x.prepare (osRate);
        eq4x.prepare (osRate);
        mainComp4x.prepare (osRate);
        parallelComp4x.prepare (osRate);

        preamp1x.prepare (baseSampleRate);
        eq1x.prepare (baseSampleRate);
        mainComp1x.prepare (baseSampleRate);
        parallelComp1x.prepare (baseSampleRate);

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
        preamp4x.reset(); eq4x.reset(); mainComp4x.reset(); parallelComp4x.reset();
        preamp1x.reset(); eq1x.reset(); mainComp1x.reset(); parallelComp1x.reset();
        activeGrDb.store (0.0f);
    }

    int getOversampledLatencySamples() const
    {
        return static_cast<int> (oversampling.getLatencyInSamples());
    }

    float getMainCompGrDb() const { return activeGrDb.load(); }

    void updateEq (int eqModel, float hpfHz,
                   int lowFreqIdx, float lowDb,
                   int midFreqIdx, float midDb,
                   int highFreqIdx, float highDb,
                   bool tubeSync, int manualTubeIdx)
    {
        eq4x.updateParameters (eqModel, hpfHz, lowFreqIdx, lowDb, midFreqIdx, midDb, highFreqIdx, highDb, tubeSync, manualTubeIdx);
        eq1x.updateParameters (eqModel, hpfHz, lowFreqIdx, lowDb, midFreqIdx, midDb, highFreqIdx, highDb, tubeSync, manualTubeIdx);
    }

    void configureComps (int compType, float thresholdDb, bool useScFilter, bool linkStereo)
    {
        mainComp4x.configure (compType, thresholdDb, useScFilter, linkStereo, true, false);
        parallelComp4x.configure (3, -24.0f, true, true, true, false);

        mainComp1x.configure (compType, thresholdDb, useScFilter, linkStereo, false, false);
        parallelComp1x.configure (3, -24.0f, true, true, false, false);
    }

    struct ChainSettings
    {
        bool hqOversampling = true;
        int routingOrder = 0;
        bool eqOn = true;
        bool compOn = true;
        float compMix = 1.0f;
        bool parallelOn = false;
        float parallelAmount = 0.35f;
        int tubeCircuit = 0;
        float tubeDrive = 0.20f;
        bool speakerBreakup = false;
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
            if (s.hqOversampling)
            {
                oversampling.reset();
                preamp4x.reset(); eq4x.reset(); mainComp4x.reset(); parallelComp4x.reset();
            }
            else
            {
                preamp1x.reset(); eq1x.reset(); mainComp1x.reset(); parallelComp1x.reset();
            }
            lastHqActive = s.hqOversampling;
        }

        const bool preampActive   = (s.tubeDrive > 0.005f || s.speakerBreakup);
        const bool parallelActive = s.parallelOn && (s.parallelAmount > 0.001f);
        const bool compBeforeEq   = (s.routingOrder == 1);

        if (! (s.eqOn || s.compOn || parallelActive || preampActive))
        {
            activeGrDb.store (0.0f);
            if (s.hqOversampling && bypassLatencySamples > 0)
            {
                if (! wasBypassedHq)
                {
                    std::fill (bypassDelayL.begin(), bypassDelayL.end(), 0.0f);
                    std::fill (bypassDelayR.begin(), bypassDelayR.end(), 0.0f);
                    bypassWritePos = 0;
                    wasBypassedHq = true;
                }
                auto* L = buffer.getWritePointer (0);
                auto* R = buffer.getWritePointer (1);
                const int n = buffer.getNumSamples();
                const size_t len = bypassDelayL.size();
                for (int i = 0; i < n; ++i)
                {
                    const size_t readPos = (bypassWritePos + len - static_cast<size_t> (bypassLatencySamples)) % len;
                    bypassDelayL[bypassWritePos] = L[i];
                    bypassDelayR[bypassWritePos] = R[i];
                    L[i] = bypassDelayL[readPos];
                    R[i] = bypassDelayR[readPos];
                    bypassWritePos = (bypassWritePos + 1) % len;
                }
            }
            return;
        }

        if (wasBypassedHq)
        {
            oversampling.reset();
            wasBypassedHq = false;
        }

        auto runLoop = [&] (float* ptrL, float* ptrR, size_t numSamples,
                            AnalogPreampStage& pre, ConsoleEqWithTubeStage& eq,
                            VintageCompressor& mc, VintageCompressor& pc)
        {
            float maxMainGr = 0.0f;
            float maxParGr  = 0.0f;

            for (size_t i = 0; i < numSamples; ++i)
            {
                float L = ptrL[i];
                float R = ptrR[i];

                if (preampActive)
                {
                    L = pre.processSample (0, L, s.tubeCircuit, s.tubeDrive, s.speakerBreakup);
                    R = pre.processSample (1, R, s.tubeCircuit, s.tubeDrive, s.speakerBreakup);
                }

                if (compBeforeEq)
                {
                    if (s.compOn) mc.processStereoSample (L, R, s.compMix, maxMainGr);
                    if (s.eqOn)   { eq.processSample (0, L); eq.processSample (1, R); }
                }
                else
                {
                    if (s.eqOn)   { eq.processSample (0, L); eq.processSample (1, R); }
                    if (s.compOn) mc.processStereoSample (L, R, s.compMix, maxMainGr);
                }

                if (parallelActive)
                {
                    float pL = L;
                    float pR = R;
                    pc.processStereoSample (pL, pR, 1.0f, maxParGr);
                    L += (pL - L) * s.parallelAmount;
                    R += (pR - R) * s.parallelAmount;
                }

                ptrL[i] = L;
                ptrR[i] = R;
            }

            mc.publishGr (maxMainGr);
            pc.publishGr (maxParGr);
            activeGrDb.store (maxMainGr);
        };

        if (s.hqOversampling)
        {
            juce::dsp::AudioBlock<float> block (buffer);
            auto upBlock = oversampling.processSamplesUp (block);
            runLoop (upBlock.getChannelPointer (0), upBlock.getChannelPointer (1), upBlock.getNumSamples(),
                     preamp4x, eq4x, mainComp4x, parallelComp4x);
            oversampling.processSamplesDown (block);
        }
        else
        {
            runLoop (buffer.getWritePointer (0), buffer.getWritePointer (1), static_cast<size_t> (buffer.getNumSamples()),
                     preamp1x, eq1x, mainComp1x, parallelComp1x);
        }
    }

private:
    juce::dsp::Oversampling<float> oversampling;
    std::vector<float> bypassDelayL, bypassDelayR;
    int bypassLatencySamples = 0;
    size_t bypassWritePos = 0;
    bool wasBypassedHq = false;

    AnalogPreampStage preamp4x, preamp1x;
    ConsoleEqWithTubeStage eq4x, eq1x;
    VintageCompressor mainComp4x, mainComp1x;
    VintageCompressor parallelComp4x, parallelComp1x;
    bool hqInitialized = false;
    bool lastHqActive = true;
    std::atomic<float> activeGrDb { 0.0f };
};
