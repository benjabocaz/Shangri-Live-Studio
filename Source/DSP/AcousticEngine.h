#pragma once
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "AnalogModules.h"
#include <array>
#include <vector>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <memory>
#include <atomic>

//==============================================================================
// Filtro All-Pass de 1er Orden (Decorrelacion de fase transparente)
//==============================================================================
class FirstOrderAllPass
{
public:
    void prepare (double sampleRate, float freqHz)
    {
        const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        const float f = std::clamp (freqHz, 40.0f, static_cast<float> (sr * 0.42));
        const float t = std::tan (juce::MathConstants<float>::pi * f / static_cast<float> (sr));
        coeff = (t - 1.0f) / (t + 1.0f);
        reset();
    }

    void reset() { z1 = 0.0f; }

    inline float processSample (float x) noexcept
    {
        const float y = coeff * x + z1;
        z1 = x - coeff * y;
        return y;
    }

private:
    float coeff = 0.0f;
    float z1 = 0.0f;
};

//==============================================================================
// Difusor All-Pass Estereo configurable (4 etapas en Recinto, 2 en Chamber)
// Almacenamiento contiguo + limpieza progresiva en bypass (cero picos CPU)
//==============================================================================
template <int NumStages>
class StereoAllPassDiffuserN
{
public:
    void prepare (double sampleRate,
                  const std::array<float, 4>& delayMsL = { 5.3f, 8.9f, 13.7f, 21.1f },
                  const std::array<float, 4>& delayMsR = { 5.9f, 9.7f, 14.9f, 22.7f })
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;

        size_t total = 0;
        for (size_t s = 0; s < static_cast<size_t> (NumStages); ++s)
        {
            lenL[s] = std::max<size_t> (16, static_cast<size_t> (delayMsL[s] * 0.001f * static_cast<float> (sr)));
            lenR[s] = std::max<size_t> (16, static_cast<size_t> (delayMsR[s] * 0.001f * static_cast<float> (sr)));
            offL[s] = total; total += lenL[s];
            offR[s] = total; total += lenR[s];
        }
        storage.assign (total, 0.0f);
        posL.fill (0);
        posR.fill (0);
        clearCursor = storage.size();
    }

    void reset()
    {
        std::fill (storage.begin(), storage.end(), 0.0f);
        posL.fill (0);
        posR.fill (0);
        clearCursor = storage.size();
    }

    void beginProgressiveClear() noexcept
    {
        posL.fill (0);
        posR.fill (0);
        clearCursor = 0;
    }

    void stepProgressiveClear (size_t maxFloats) noexcept
    {
        if (clearCursor >= storage.size()) return;
        const size_t count = std::min (maxFloats, storage.size() - clearCursor);
        std::memset (storage.data() + clearCursor, 0, count * sizeof (float));
        clearCursor += count;
    }

    void ensureCleared() noexcept
    {
        if (clearCursor < storage.size())
        {
            std::memset (storage.data() + clearCursor, 0, (storage.size() - clearCursor) * sizeof (float));
            clearCursor = storage.size();
        }
    }

    inline void processStereo (float& l, float& r, float diffusion) noexcept
    {
        const float g = std::clamp (diffusion, 0.0f, 0.68f);
        if (g < 0.005f) return;

        float* base = storage.data();
        for (size_t s = 0; s < static_cast<size_t> (NumStages); ++s)
        {
            float* bL = base + offL[s];
            const size_t pL = posL[s];
            const float dL = bL[pL];
            const float vL = l - g * dL;
            bL[pL] = vL;
            l = dL + g * vL;
            posL[s] = (pL + 1 < lenL[s]) ? (pL + 1) : 0;

            float* bR = base + offR[s];
            const size_t pR = posR[s];
            const float dR = bR[pR];
            const float vR = r - g * dR;
            bR[pR] = vR;
            r = dR + g * vR;
            posR[s] = (pR + 1 < lenR[s]) ? (pR + 1) : 0;
        }
    }

    // Procesamiento por bloque (stage-outer): mantiene cada linea de retardo en cache L1 y pos en registro CPU
    inline void processStereoBlock (float* L, float* R, int numSamples, float diffusion) noexcept
    {
        const float g = std::clamp (diffusion, 0.0f, 0.68f);
        if (g < 0.005f || numSamples <= 0) return;

        float* base = storage.data();
        for (size_t s = 0; s < static_cast<size_t> (NumStages); ++s)
        {
            float* bL = base + offL[s];
            const size_t lLen = lenL[s];
            size_t pL = posL[s];
            for (int i = 0; i < numSamples; ++i)
            {
                const float x  = L[i];
                const float dL = bL[pL];
                const float vL = x - g * dL;
                bL[pL] = vL;
                L[i] = dL + g * vL;
                if (++pL >= lLen) pL = 0;
            }
            posL[s] = pL;

            float* bR = base + offR[s];
            const size_t rLen = lenR[s];
            size_t pR = posR[s];
            for (int i = 0; i < numSamples; ++i)
            {
                const float x  = R[i];
                const float dR = bR[pR];
                const float vR = x - g * dR;
                bR[pR] = vR;
                R[i] = dR + g * vR;
                if (++pR >= rLen) pR = 0;
            }
            posR[s] = pR;
        }
    }

private:
    double sr = 44100.0;
    std::vector<float> storage;
    std::array<size_t, NumStages> offL {}, offR {}, lenL {}, lenR {}, posL {}, posR {};
    size_t clearCursor = 0;
};

//==============================================================================
// Pre-Delay Estereo Ajustado al Milimetro (128 KB @ 48 kHz vs 512 KB DelayLine)
// Soporta hasta 330 ms (150 ms Pre-Delay + hasta 152 ms en Estadio 65m Free Delay)
//==============================================================================
class TightStereoDelay
{
public:
    void prepare (double sampleRate, float maxDelayMs = 330.0f)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        const size_t needed = std::max<size_t> (64, static_cast<size_t> (sr * static_cast<double> (maxDelayMs) * 0.001) + 16);
        bufSize = 1;
        while (bufSize < needed) bufSize <<= 1;
        mask = bufSize - 1;
        storage.assign (bufSize * 2, 0.0f);
        writePos = 0;
        clearCursor = storage.size();
    }

    void reset()
    {
        std::fill (storage.begin(), storage.end(), 0.0f);
        writePos = 0;
        clearCursor = storage.size();
    }

    void beginProgressiveClear() noexcept
    {
        writePos = 0;
        clearCursor = 0;
    }

    void stepProgressiveClear (size_t maxFloats) noexcept
    {
        if (clearCursor >= storage.size()) return;
        const size_t count = std::min (maxFloats, storage.size() - clearCursor);
        std::memset (storage.data() + clearCursor, 0, count * sizeof (float));
        clearCursor += count;
    }

    void ensureCleared() noexcept
    {
        if (clearCursor < storage.size())
        {
            std::memset (storage.data() + clearCursor, 0, (storage.size() - clearCursor) * sizeof (float));
            clearCursor = storage.size();
        }
    }

    float getMaxDelaySamples() const noexcept
    {
        return static_cast<float> (bufSize > 8 ? (bufSize - 8) : 1);
    }

    void processBlock (float* L, float* R, int numSamples,
                       float targetDelaySamples, float& smDelaySamples,
                       float smoothCoeff, bool preMoving) noexcept
    {
        float* bufL = storage.data();
        float* bufR = bufL + bufSize;
        const size_t lMask = mask;
        const float maxD = getMaxDelaySamples();
        size_t wp = writePos;

        if (! preMoving)
        {
            const float d = std::clamp (smDelaySamples, 0.0f, maxD);
            const auto dInt = static_cast<size_t> (d);
            const float frac = d - static_cast<float> (dInt);
            const float oneMinusFrac = 1.0f - frac;

            for (int i = 0; i < numSamples; ++i)
            {
                bufL[wp] = L[i];
                bufR[wp] = R[i];
                const size_t idx0 = (wp - dInt) & lMask;
                const size_t idx1 = (idx0 - 1) & lMask;
                L[i] = bufL[idx0] * oneMinusFrac + bufL[idx1] * frac;
                R[i] = bufR[idx0] * oneMinusFrac + bufR[idx1] * frac;
                wp = (wp + 1) & lMask;
            }
        }
        else
        {
            float smD = smDelaySamples;
            for (int i = 0; i < numSamples; ++i)
            {
                smD += smoothCoeff * (targetDelaySamples - smD);
                const float d = std::clamp (smD, 0.0f, maxD);
                const auto dInt = static_cast<size_t> (d);
                const float frac = d - static_cast<float> (dInt);
                const float oneMinusFrac = 1.0f - frac;

                bufL[wp] = L[i];
                bufR[wp] = R[i];
                const size_t idx0 = (wp - dInt) & lMask;
                const size_t idx1 = (idx0 - 1) & lMask;
                L[i] = bufL[idx0] * oneMinusFrac + bufL[idx1] * frac;
                R[i] = bufR[idx0] * oneMinusFrac + bufR[idx1] * frac;
                wp = (wp + 1) & lMask;
            }
            smDelaySamples = smD;
        }

        writePos = wp;
    }

private:
    double sr = 44100.0;
    size_t bufSize = 16384, mask = 16383, writePos = 0;
    std::vector<float> storage;
    size_t clearCursor = 0;
};

//==============================================================================
// Supresor Dinamico Liviano de 2 Bandas (v2.0 — Bloques en registros CPU)
// Controla suavemente: 1) Barro (~290 Hz) y 2) Aspereza (~3.6 kHz) en la sala
//==============================================================================
class WetDynamicCleaner
{
public:
    void prepare (double sampleRate)
    {
        const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        const float fs = static_cast<float> (sr);

        mudBp.prepare (sr);   mudBp.setBandPass   (290.0f,  1.20f);
        harshBp.prepare (sr); harshBp.setBandPass (3600.0f, 1.30f);
        sibBp.prepare (sr);   sibBp.setBandPass   (6800.0f, 1.35f);

        atkCoeff    = 1.0f - std::exp (-1.0f / (0.0040f * fs));
        relCoeff    = 1.0f - std::exp (-1.0f / (0.0550f * fs));
        sibAtkCoeff = 1.0f - std::exp (-1.0f / (0.0018f * fs));
        sibRelCoeff = 1.0f - std::exp (-1.0f / (0.0360f * fs));
        reset();
    }

    void reset()
    {
        mudBp.reset(); harshBp.reset(); sibBp.reset();
        refEnv = 0.0f;
        mudEnv.fill (0.0f);
        harshEnv.fill (0.0f);
        sibEnv.fill (0.0f);
    }

    inline void processStereoBlock (float* wetL, float* wetR, const float* dryRefBuf, int numSamples) noexcept
    {
        const float lAtk = atkCoeff, lRel = relCoeff;
        const float lSAtk = sibAtkCoeff, lSRel = sibRelCoeff;
        float lRef = refEnv;
        float lMud0 = mudEnv[0], lMud1 = mudEnv[1];
        float lHar0 = harshEnv[0], lHar1 = harshEnv[1];
        float lSib0 = sibEnv[0], lSib1 = sibEnv[1];

        for (int i = 0; i < numSamples; ++i)
        {
            const float dryRefLevel = dryRefBuf[i];
            lRef += ((dryRefLevel > lRef) ? lAtk : lRel) * (dryRefLevel - lRef);
            const float activeGate  = std::clamp (lRef * 24.0f, 0.0f, 1.0f);
            const float invRefNorm  = 1.0f / (lRef + 0.035f);
            const float mudThresh   = 0.005f + lRef * 0.22f;
            const float harshThresh = 0.004f + lRef * 0.17f;
            const float sibThresh   = 0.003f + lRef * 0.12f;

            float wL = wetL[i];
            const float mudL = mudBp.processSample (0, wL);
            const float absMudL = std::abs (mudL);
            lMud0 += ((absMudL > lMud0) ? lAtk : lRel) * (absMudL - lMud0);
            wL -= mudL * std::clamp (std::max (0.0f, lMud0 - mudThresh) * invRefNorm * 1.90f * activeGate, 0.0f, 0.36f);

            const float harL = harshBp.processSample (0, wL);
            const float absHarL = std::abs (harL);
            lHar0 += ((absHarL > lHar0) ? lAtk : lRel) * (absHarL - lHar0);
            wL -= harL * std::clamp (std::max (0.0f, lHar0 - harshThresh) * invRefNorm * 1.85f * activeGate, 0.0f, 0.32f);

            const float sibL = sibBp.processSample (0, wL);
            const float absSibL = std::abs (sibL);
            lSib0 += ((absSibL > lSib0) ? lSAtk : lSRel) * (absSibL - lSib0);
            wL -= sibL * std::clamp (std::max (0.0f, lSib0 - sibThresh) * invRefNorm * 2.25f * activeGate, 0.0f, 0.44f);
            wetL[i] = wL;

            float wR = wetR[i];
            const float mudR = mudBp.processSample (1, wR);
            const float absMudR = std::abs (mudR);
            lMud1 += ((absMudR > lMud1) ? lAtk : lRel) * (absMudR - lMud1);
            wR -= mudR * std::clamp (std::max (0.0f, lMud1 - mudThresh) * invRefNorm * 1.90f * activeGate, 0.0f, 0.36f);

            const float harR = harshBp.processSample (1, wR);
            const float absHarR = std::abs (harR);
            lHar1 += ((absHarR > lHar1) ? lAtk : lRel) * (absHarR - lHar1);
            wR -= harR * std::clamp (std::max (0.0f, lHar1 - harshThresh) * invRefNorm * 1.85f * activeGate, 0.0f, 0.32f);

            const float sibR = sibBp.processSample (1, wR);
            const float absSibR = std::abs (sibR);
            lSib1 += ((absSibR > lSib1) ? lSAtk : lSRel) * (absSibR - lSib1);
            wR -= sibR * std::clamp (std::max (0.0f, lSib1 - sibThresh) * invRefNorm * 2.25f * activeGate, 0.0f, 0.44f);
            wetR[i] = wR;
        }

        refEnv = lRef;
        mudEnv[0] = lMud0; mudEnv[1] = lMud1;
        harshEnv[0] = lHar0; harshEnv[1] = lHar1;
        sibEnv[0] = lSib0; sibEnv[1] = lSib1;
    }

private:
    StereoBiquad mudBp, harshBp, sibBp;
    float atkCoeff = 0.005f, relCoeff = 0.0004f;
    float sibAtkCoeff = 0.012f, sibRelCoeff = 0.0006f;
    float refEnv = 0.0f;
    std::array<float, 2> mudEnv   { 0.0f, 0.0f };
    std::array<float, 2> harshEnv { 0.0f, 0.0f };
    std::array<float, 2> sibEnv   { 0.0f, 0.0f };
};

//==============================================================================
// Hadamard FDN de 8 Lineas Vectorizado en SIMD (Apple Silicon NEON / x86 SSE)
// - 8 lineas procesadas en 2 registros Simd4::Float4 (LFO, damp, HP, DC, Hadamard)
// - Buffers ajustados por linea a la potencia de 2 exacta (288 KB Estadio / 192 KB Chamber vs 2 MB!)
// - Almacenamiento contiguo + limpieza progresiva en bypass (cero picos CPU)
//==============================================================================
class HadamardFDN
{
public:
    static constexpr int NumLines = 8;

    void prepare (double sampleRate,
                  const std::array<float, NumLines>& maxDelayMsPerLine = { 65.0f, 80.0f, 97.0f, 115.0f, 134.0f, 155.0f, 176.0f, 198.0f })
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        const float fs = static_cast<float> (sr);

        size_t total = 0;
        for (size_t i = 0; i < NumLines; ++i)
        {
            const size_t needed = std::max<size_t> (128, static_cast<size_t> (sr * static_cast<double> (maxDelayMsPerLine[i]) * 0.001) + 48);
            size_t bSize = 1;
            while (bSize < needed) bSize <<= 1;

            lineOffset[i] = total;
            lineSize[i]   = bSize;
            lineMask[i]   = bSize - 1;
            total += bSize;

            lfoInc[i] = juce::MathConstants<float>::twoPi * lfoRates[i] / fs;
        }

        storage.assign (total, 0.0f);
        dcCoeff       = std::exp (-juce::MathConstants<float>::twoPi * 24.0f / fs);
        rwSmoothCoeff = 1.0f - std::exp (-1.0f / (0.28f * fs));
        reset();
    }

    void reset()
    {
        std::fill (storage.begin(), storage.end(), 0.0f);
        resetScalarStates();
        clearCursor = storage.size();
    }

    void beginProgressiveClear() noexcept
    {
        resetScalarStates();
        clearCursor = 0;
    }

    void stepProgressiveClear (size_t maxFloats) noexcept
    {
        if (clearCursor >= storage.size()) return;
        const size_t count = std::min (maxFloats, storage.size() - clearCursor);
        std::memset (storage.data() + clearCursor, 0, count * sizeof (float));
        clearCursor += count;
    }

    void ensureCleared() noexcept
    {
        if (clearCursor < storage.size())
        {
            std::memset (storage.data() + clearCursor, 0, (storage.size() - clearCursor) * sizeof (float));
            clearCursor = storage.size();
        }
    }

    void setProfile (const std::array<float, NumLines>& delayMs, float rt60Seconds,
                     float dampingAmount44k, float modDepthMs, float lowDecayCutHz = 120.0f)
    {
        const float fs = static_cast<float> (sr);
        rt60 = std::clamp (rt60Seconds, 0.25f, 9.5f);

        const float damp44 = std::clamp (dampingAmount44k, 0.05f, 0.88f);
        damp = std::pow (damp44, 44100.0f / fs);
        modDepthSamples = modDepthMs * 0.001f * fs;

        const float cutHz = std::clamp (lowDecayCutHz, 20.0f, 450.0f);
        hpCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * cutHz / fs);

        for (size_t i = 0; i < NumLines; ++i)
        {
            const float maxAllowed = static_cast<float> (lineSize[i] > 64 ? (lineSize[i] - 48) : 32);
            baseDelaySamples[i] = std::clamp (delayMs[i] * 0.001f * fs, 32.0f, maxAllowed);
            const float delaySec = baseDelaySamples[i] / fs;
            lineGain[i] = std::min (0.992f, std::pow (10.0f, -3.0f * delaySec / rt60));
        }
    }

    inline void processStereo (float inL, float inR, float& outL, float& outR) noexcept
    {
        using F4 = Simd4::Float4;
        constexpr float twoPi = juce::MathConstants<float>::twoPi;
        const F4 twoPiV       = F4::set1 (twoPi);
        const F4 modDepthV    = F4::set1 (modDepthSamples);
        const F4 dampV        = F4::set1 (damp);
        const F4 oneMinusDamp = F4::set1 (1.0f - damp);
        const F4 hpCoeffV     = F4::set1 (hpCoeff);
        const F4 neg032V      = F4::set1 (-0.32f);
        const F4 dcCoeffV     = F4::set1 (dcCoeff);

        // 1. LFO + Random Walk organico sub-rate (cada 32 muestras, ~0% CPU, colas de estadio sin periodicidad!)
        if (--rwCountdown <= 0)
        {
            rwCountdown = 32;
            for (size_t i = 0; i < NumLines; ++i)
            {
                rngState ^= rngState << 13;
                rngState ^= rngState >> 17;
                rngState ^= rngState << 5;
                rwTarget[i] = static_cast<float> (static_cast<std::int32_t> (rngState)) * 4.65661287e-10f;
            }
        }

        const F4 rwSmV = F4::set1 (rwSmoothCoeff);
        const F4 sinW  = F4::mul (modDepthV, F4::set1 (0.50f));
        const F4 rwW   = F4::mul (modDepthV, F4::set1 (0.50f));

        F4 ph0 = F4::add (F4::load (lfoPhase.data()),     F4::load (lfoInc.data()));
        F4 ph1 = F4::add (F4::load (lfoPhase.data() + 4), F4::load (lfoInc.data() + 4));
        ph0 = F4::selectGe (ph0, twoPiV, F4::sub (ph0, twoPiV), ph0);
        ph1 = F4::selectGe (ph1, twoPiV, F4::sub (ph1, twoPiV), ph1);
        ph0.store (lfoPhase.data());
        ph1.store (lfoPhase.data() + 4);

        F4 rw0 = F4::load (rwState.data());
        F4 rw1 = F4::load (rwState.data() + 4);
        rw0 = F4::fma (rwSmV, F4::sub (F4::load (rwTarget.data()),     rw0), rw0);
        rw1 = F4::fma (rwSmV, F4::sub (F4::load (rwTarget.data() + 4), rw1), rw1);
        rw0.store (rwState.data());
        rw1.store (rwState.data() + 4);

        const F4 mod0 = F4::fma (Simd4::fastSin4 (ph0), sinW, F4::mul (rw0, rwW));
        const F4 mod1 = F4::fma (Simd4::fastSin4 (ph1), sinW, F4::mul (rw1, rwW));
        const F4 d0V  = F4::add (F4::load (baseDelaySamples.data()),     mod0);
        const F4 d1V  = F4::add (F4::load (baseDelaySamples.data() + 4), mod1);

        alignas(16) float dArr[NumLines];
        d0V.store (dArr);
        d1V.store (dArr + 4);

        // 2. Lectura interpolada Hermite cubica de 4 puntos en SIMD4 (preserva agudos >10 kHz)
        alignas(16) float sm1Arr[NumLines], s0Arr[NumLines], s1Arr[NumLines], s2Arr[NumLines], fracArr[NumLines];
        const float* basePtr = storage.data();
        const size_t wp = writePos;

        for (size_t i = 0; i < NumLines; ++i)
        {
            const float d = std::max (2.0f, dArr[i]);
            const auto dInt = static_cast<size_t> (d);
            fracArr[i] = d - static_cast<float> (dInt);
            const size_t m = lineMask[i];
            const float* line = basePtr + lineOffset[i];
            const size_t idx0  = (wp - dInt) & m;
            const size_t idxM1 = (idx0 + 1) & m;
            const size_t idx1  = (idx0 - 1) & m;
            const size_t idx2  = (idx1 - 1) & m;
            sm1Arr[i] = line[idxM1];
            s0Arr[i]  = line[idx0];
            s1Arr[i]  = line[idx1];
            s2Arr[i]  = line[idx2];
        }

        const F4 samp0 = hermite4 (F4::load (sm1Arr),     F4::load (s0Arr),     F4::load (s1Arr),     F4::load (s2Arr),     F4::load (fracArr));
        const F4 samp1 = hermite4 (F4::load (sm1Arr + 4), F4::load (s0Arr + 4), F4::load (s1Arr + 4), F4::load (s2Arr + 4), F4::load (fracArr + 4));

        // 3. Damping LP + Low-Decay HP + DC Blocker + Ganancia RT60 en SIMD4
        F4 lp0 = F4::fma (samp0, oneMinusDamp, F4::mul (F4::load (lpState.data()),     dampV));
        F4 lp1 = F4::fma (samp1, oneMinusDamp, F4::mul (F4::load (lpState.data() + 4), dampV));
        lp0.store (lpState.data());
        lp1.store (lpState.data() + 4);

        F4 hp0 = F4::load (hpState.data());
        F4 hp1 = F4::load (hpState.data() + 4);
        hp0 = F4::fma (hpCoeffV, F4::sub (lp0, hp0), hp0);
        hp1 = F4::fma (hpCoeffV, F4::sub (lp1, hp1), hp1);
        hp0.store (hpState.data());
        hp1.store (hpState.data() + 4);

        const F4 sh0 = F4::fma (neg032V, hp0, lp0);
        const F4 sh1 = F4::fma (neg032V, hp1, lp1);

        const F4 dc0 = F4::fma (dcCoeffV, F4::load (dcOut.data()),     F4::sub (sh0, F4::load (dcIn.data())));
        const F4 dc1 = F4::fma (dcCoeffV, F4::load (dcOut.data() + 4), F4::sub (sh1, F4::load (dcIn.data() + 4)));
        sh0.store (dcIn.data());
        sh1.store (dcIn.data() + 4);
        dc0.store (dcOut.data());
        dc1.store (dcOut.data() + 4);

        const F4 del0 = F4::mul (dc0, F4::load (lineGain.data()));
        const F4 del1 = F4::mul (dc1, F4::load (lineGain.data() + 4));

        // 4. Matriz Hadamard 8x8 exacta en SIMD4 (2x H4 + suma/resta)
        const F4 b0   = hadamard4 (del0);
        const F4 b1   = hadamard4 (del1);
        const F4 norm = F4::set1 (0.35355339059f);
        const F4 mix0 = F4::mul (F4::add (b0, b1), norm);
        const F4 mix1 = F4::mul (F4::sub (b0, b1), norm);

        const float sL = inL * 0.35f;
        const float sR = inR * 0.35f;
        const F4 wr0 = F4::add (mix0, F4::set ( sL,  sR,  sR,  sL));
        const F4 wr1 = F4::add (mix1, F4::set (-sL, -sR, -sR, -sL));

        alignas(16) float wrArr[NumLines];
        wr0.store (wrArr);
        wr1.store (wrArr + 4);

        float* wBase = storage.data();
        for (size_t i = 0; i < NumLines; ++i)
            wBase[lineOffset[i] + (wp & lineMask[i])] = wrArr[i];

        writePos = wp + 1;

        alignas(16) float delArr[NumLines];
        del0.store (delArr);
        del1.store (delArr + 4);

        outL = 0.32f * (delArr[0] - delArr[3] + delArr[5] - delArr[6]);
        outR = 0.32f * (delArr[1] - delArr[2] + delArr[4] - delArr[7]);
    }

    // Version por bloque (64 muestras): mantiene vectores SIMD4 en registros CPU + Hermite cubica 4-pt!
    inline void processBlock (const float* inLBuf, const float* inRBuf,
                              float* outLBuf, float* outRBuf, int numSamples) noexcept
    {
        processBlockImpl<false> (inLBuf, inRBuf, outLBuf, outRBuf, nullptr, nullptr, nullptr, nullptr, numSamples);
    }

    // Salidas 6-vias estrictamente ortogonales y balanceadas L/R para separar 1:MAIN, 2:ROOM/FOH y 3/4:FAR/SHOT
    inline void processBlockMultiTap (const float* inLBuf, const float* inRBuf,
                                      float* mainLBuf, float* mainRBuf,
                                      float* roomLBuf, float* roomRBuf,
                                      float* farLBuf,  float* farRBuf,
                                      int numSamples) noexcept
    {
        processBlockImpl<true> (inLBuf, inRBuf, mainLBuf, mainRBuf, roomLBuf, roomRBuf, farLBuf, farRBuf, numSamples);
    }

private:
    static inline Simd4::Float4 hermite4 (Simd4::Float4 ym1, Simd4::Float4 y0,
                                          Simd4::Float4 y1,  Simd4::Float4 y2,
                                          Simd4::Float4 t) noexcept
    {
        using F4 = Simd4::Float4;
        const F4 half = F4::set1 (0.5f);
        const F4 c1   = F4::mul (half, F4::sub (y1, ym1));
        const F4 c2   = F4::sub (F4::fma (F4::set1 (2.0f), y1, F4::sub (ym1, F4::mul (F4::set1 (2.5f), y0))),
                                 F4::mul (half, y2));
        const F4 c3   = F4::fma (F4::set1 (1.5f), F4::sub (y0, y1),
                                 F4::mul (half, F4::sub (y2, ym1)));
        return F4::fma (F4::fma (F4::fma (c3, t, c2), t, c1), t, y0);
    }

    template <bool MultiTap>
    inline void processBlockImpl (const float* inLBuf, const float* inRBuf,
                                  float* mainLBuf, float* mainRBuf,
                                  float* roomLBuf, float* roomRBuf,
                                  float* farLBuf,  float* farRBuf,
                                  int numSamples) noexcept
    {
        if (numSamples <= 0) return;

        using F4 = Simd4::Float4;
        constexpr float twoPi = juce::MathConstants<float>::twoPi;
        const F4 twoPiV       = F4::set1 (twoPi);
        const F4 dampV        = F4::set1 (damp);
        const F4 oneMinusDamp = F4::set1 (1.0f - damp);
        const F4 hpCoeffV     = F4::set1 (hpCoeff);
        const F4 neg032V      = F4::set1 (-0.32f);
        const F4 dcCoeffV     = F4::set1 (dcCoeff);
        const F4 rwSmV        = F4::set1 (rwSmoothCoeff);
        const F4 sinW         = F4::set1 (modDepthSamples * 0.50f);
        const F4 rwW          = sinW;
        const F4 normV        = F4::set1 (0.35355339059f);

        const F4 inc0   = F4::load (lfoInc.data());
        const F4 inc1   = F4::load (lfoInc.data() + 4);
        const F4 baseD0 = F4::load (baseDelaySamples.data());
        const F4 baseD1 = F4::load (baseDelaySamples.data() + 4);
        const F4 gain0  = F4::load (lineGain.data());
        const F4 gain1  = F4::load (lineGain.data() + 4);

        F4 ph0   = F4::load (lfoPhase.data());
        F4 ph1   = F4::load (lfoPhase.data() + 4);
        F4 rw0   = F4::load (rwState.data());
        F4 rw1   = F4::load (rwState.data() + 4);
        F4 rwt0  = F4::load (rwTarget.data());
        F4 rwt1  = F4::load (rwTarget.data() + 4);
        F4 lp0   = F4::load (lpState.data());
        F4 lp1   = F4::load (lpState.data() + 4);
        F4 hp0   = F4::load (hpState.data());
        F4 hp1   = F4::load (hpState.data() + 4);
        F4 dcI0  = F4::load (dcIn.data());
        F4 dcI1  = F4::load (dcIn.data() + 4);
        F4 dcO0  = F4::load (dcOut.data());
        F4 dcO1  = F4::load (dcOut.data() + 4);

        float* basePtr = storage.data();
        size_t wp = writePos;
        int lRwCd = rwCountdown;
        std::uint32_t lRng = rngState;

        alignas(16) float dArr[NumLines];
        alignas(16) float sm1Arr[NumLines];
        alignas(16) float s0Arr[NumLines];
        alignas(16) float s1Arr[NumLines];
        alignas(16) float s2Arr[NumLines];
        alignas(16) float fracArr[NumLines];
        alignas(16) float wrArr[NumLines];
        alignas(16) float delArr[NumLines];

        for (int n = 0; n < numSamples; ++n)
        {
            if (--lRwCd <= 0)
            {
                lRwCd = 32;
                alignas(16) float tmpTgt[NumLines];
                for (size_t i = 0; i < NumLines; ++i)
                {
                    lRng ^= lRng << 13;
                    lRng ^= lRng >> 17;
                    lRng ^= lRng << 5;
                    tmpTgt[i] = static_cast<float> (static_cast<std::int32_t> (lRng)) * 4.65661287e-10f;
                }
                rwt0 = F4::load (tmpTgt);
                rwt1 = F4::load (tmpTgt + 4);
            }

            ph0 = F4::add (ph0, inc0);
            ph1 = F4::add (ph1, inc1);
            ph0 = F4::selectGe (ph0, twoPiV, F4::sub (ph0, twoPiV), ph0);
            ph1 = F4::selectGe (ph1, twoPiV, F4::sub (ph1, twoPiV), ph1);

            rw0 = F4::fma (rwSmV, F4::sub (rwt0, rw0), rw0);
            rw1 = F4::fma (rwSmV, F4::sub (rwt1, rw1), rw1);

            const F4 mod0 = F4::fma (Simd4::fastSin4 (ph0), sinW, F4::mul (rw0, rwW));
            const F4 mod1 = F4::fma (Simd4::fastSin4 (ph1), sinW, F4::mul (rw1, rwW));
            F4::add (baseD0, mod0).store (dArr);
            F4::add (baseD1, mod1).store (dArr + 4);

            for (size_t i = 0; i < NumLines; ++i)
            {
                const float d = std::max (2.0f, dArr[i]);
                const auto dInt = static_cast<size_t> (d);
                fracArr[i] = d - static_cast<float> (dInt);
                const size_t m = lineMask[i];
                const float* line = basePtr + lineOffset[i];
                const size_t idx0  = (wp - dInt) & m;
                const size_t idxM1 = (idx0 + 1) & m;
                const size_t idx1  = (idx0 - 1) & m;
                const size_t idx2  = (idx1 - 1) & m;
                sm1Arr[i] = line[idxM1];
                s0Arr[i]  = line[idx0];
                s1Arr[i]  = line[idx1];
                s2Arr[i]  = line[idx2];
            }

            const F4 samp0 = hermite4 (F4::load (sm1Arr),     F4::load (s0Arr),     F4::load (s1Arr),     F4::load (s2Arr),     F4::load (fracArr));
            const F4 samp1 = hermite4 (F4::load (sm1Arr + 4), F4::load (s0Arr + 4), F4::load (s1Arr + 4), F4::load (s2Arr + 4), F4::load (fracArr + 4));

            lp0 = F4::fma (samp0, oneMinusDamp, F4::mul (lp0, dampV));
            lp1 = F4::fma (samp1, oneMinusDamp, F4::mul (lp1, dampV));

            hp0 = F4::fma (hpCoeffV, F4::sub (lp0, hp0), hp0);
            hp1 = F4::fma (hpCoeffV, F4::sub (lp1, hp1), hp1);

            const F4 sh0 = F4::fma (neg032V, hp0, lp0);
            const F4 sh1 = F4::fma (neg032V, hp1, lp1);

            dcO0 = F4::fma (dcCoeffV, dcO0, F4::sub (sh0, dcI0));
            dcO1 = F4::fma (dcCoeffV, dcO1, F4::sub (sh1, dcI1));
            dcI0 = sh0;
            dcI1 = sh1;

            const F4 del0 = F4::mul (dcO0, gain0);
            const F4 del1 = F4::mul (dcO1, gain1);

            const F4 b0   = hadamard4 (del0);
            const F4 b1   = hadamard4 (del1);
            const F4 mix0 = F4::mul (F4::add (b0, b1), normV);
            const F4 mix1 = F4::mul (F4::sub (b0, b1), normV);

            const float sL = inLBuf[n] * 0.35f;
            const float sR = inRBuf[n] * 0.35f;
            F4::add (mix0, F4::set ( sL,  sR,  sR,  sL)).store (wrArr);
            F4::add (mix1, F4::set (-sL, -sR, -sR, -sL)).store (wrArr + 4);

            for (size_t i = 0; i < NumLines; ++i)
                basePtr[lineOffset[i] + (wp & lineMask[i])] = wrArr[i];

            ++wp;

            del0.store (delArr);
            del1.store (delArr + 4);
            mainLBuf[n] = 0.32f * ( delArr[0] - delArr[3] + delArr[5] - delArr[6]);
            mainRBuf[n] = 0.32f * ( delArr[1] - delArr[2] + delArr[4] - delArr[7]);
            if constexpr (MultiTap)
            {
                roomLBuf[n] = 0.32f * (-delArr[0] - delArr[2] + delArr[5] + delArr[7]);
                roomRBuf[n] = 0.32f * (-delArr[1] - delArr[3] + delArr[4] + delArr[6]);
                farLBuf[n]  = 0.32f * (-delArr[1] + delArr[3] + delArr[4] - delArr[6]);
                farRBuf[n]  = 0.32f * (-delArr[0] + delArr[2] + delArr[5] - delArr[7]);
            }
        }

        ph0.store  (lfoPhase.data());     ph1.store  (lfoPhase.data() + 4);
        rw0.store  (rwState.data());      rw1.store  (rwState.data() + 4);
        rwt0.store (rwTarget.data());     rwt1.store (rwTarget.data() + 4);
        lp0.store  (lpState.data());      lp1.store  (lpState.data() + 4);
        hp0.store  (hpState.data());      hp1.store  (hpState.data() + 4);
        dcI0.store (dcIn.data());         dcI1.store (dcIn.data() + 4);
        dcO0.store (dcOut.data());        dcO1.store (dcOut.data() + 4);
        writePos    = wp;
        rwCountdown = lRwCd;
        rngState    = lRng;
    }
    static inline Simd4::Float4 hadamard4 (Simd4::Float4 x) noexcept
    {
        using F4 = Simd4::Float4;
        const F4 sign1 = F4::set (1.0f, -1.0f, 1.0f, -1.0f);
        const F4 sign2 = F4::set (1.0f,  1.0f, -1.0f, -1.0f);

    #if defined(__aarch64__)
        const F4 xe { vtrn1q_f32 (x.v, x.v) };
        const F4 xo { vtrn2q_f32 (x.v, x.v) };
        const F4 a = F4::fma (xo, sign1, xe);
        const F4 lo { vcombine_f32 (vget_low_f32  (a.v), vget_low_f32  (a.v)) };
        const F4 hi { vcombine_f32 (vget_high_f32 (a.v), vget_high_f32 (a.v)) };
        return F4::fma (hi, sign2, lo);
    #elif defined(SHANGRILA_USE_SSE)
        const F4 xe { _mm_shuffle_ps (x.v, x.v, _MM_SHUFFLE (2, 2, 0, 0)) };
        const F4 xo { _mm_shuffle_ps (x.v, x.v, _MM_SHUFFLE (3, 3, 1, 1)) };
        const F4 a = F4::fma (xo, sign1, xe);
        const F4 lo { _mm_shuffle_ps (a.v, a.v, _MM_SHUFFLE (1, 0, 1, 0)) };
        const F4 hi { _mm_shuffle_ps (a.v, a.v, _MM_SHUFFLE (3, 2, 3, 2)) };
        return F4::fma (hi, sign2, lo);
    #else
        alignas(16) float v[4];
        x.store (v);
        const float a0 = v[0] + v[1], a1 = v[0] - v[1];
        const float a2 = v[2] + v[3], a3 = v[2] - v[3];
        return F4::set (a0 + a2, a1 + a3, a0 - a2, a1 - a3);
    #endif
    }

    void resetScalarStates() noexcept
    {
        lpState.fill (0.0f);
        hpState.fill (0.0f);
        dcIn.fill (0.0f);
        dcOut.fill (0.0f);
        rwState.fill (0.0f);
        rwTarget.fill (0.0f);
        writePos = 0;
        rwCountdown = 1;
        rngState = 0x5A171974u;
        for (int i = 0; i < NumLines; ++i)
            lfoPhase[static_cast<size_t> (i)] = static_cast<float> (i) * 0.785f;
    }

    static constexpr std::array<float, NumLines> lfoRates {
        0.19f, 0.25f, 0.31f, 0.39f, 0.45f, 0.51f, 0.59f, 0.67f
    };

    double sr = 44100.0;
    size_t writePos = 0;
    size_t clearCursor = 0;
    int rwCountdown = 1;
    std::uint32_t rngState = 0x5A171974u;
    float rt60 = 2.2f, damp = 0.35f, hpCoeff = 0.015f, dcCoeff = 0.9966f, rwSmoothCoeff = 0.0001f, modDepthSamples = 10.0f;

    std::vector<float> storage;
    std::array<size_t, NumLines> lineOffset {}, lineSize {}, lineMask {};

    alignas(16) std::array<float, NumLines> baseDelaySamples {};
    alignas(16) std::array<float, NumLines> lineGain {};
    alignas(16) std::array<float, NumLines> lpState {};
    alignas(16) std::array<float, NumLines> hpState {};
    alignas(16) std::array<float, NumLines> dcIn {};
    alignas(16) std::array<float, NumLines> dcOut {};
    alignas(16) std::array<float, NumLines> lfoPhase {};
    alignas(16) std::array<float, NumLines> lfoInc {};
    alignas(16) std::array<float, NumLines> rwState {};
    alignas(16) std::array<float, NumLines> rwTarget {};
};

//==============================================================================
// 360° Motion Animator Curve Constant (Custom Draw 128 puntos, lock-free)
//==============================================================================
struct MotionCurveEval
{
    static constexpr int CustomPoints = 128;
};

struct MultiMicRoomConfig
{
    int modeIdx = 1;       // 0: Reverb (100% Wet), 1: Live Stage
    int sourceIdx = 0;     // 0: Vocals, 1: Drums, 2: Ensemble, 3: PA/Monitors, 4: Guitar Mono, 5: Guitar Stereo, 6: Bass Amp
    int roomIdx = 0;       // 0: Venue (Rock Club 24m), 1: Concert (Grand Hall 34m), 2: Stadium (Open Arena 65m)
    int wallsLive = 1;     // 0: Crowd / Damped, 1: Live / Empty Hall
    bool phaseSafe = true;
    bool phaseInvert = false;
    bool mainStereo = false;
    bool deMudOn = false;

    // Mascara de 4 bits para Solo Multiple (bit 0 = mic 1 .. bit 3 = mic 4; 0 = sin solo)
    std::uint8_t soloMask = 0;

    float pairSpread = 1.0f;
    float roomAttack = 0.0f;
    float roomAirTail = 0.40f;

    bool roomParallelCrush = false;
    bool mainParallelCrush = false;
    float roomParallelAmt  = 0.45f;

    std::array<float, 4> micX    { 0.0f, -0.28f, -0.58f, 0.58f };
    std::array<float, 4> micY    { 0.16f, 0.52f,  0.80f, 0.80f };
    std::array<float, 4> micGain { 1.0f,  0.30f,  0.0f,  0.0f };
};

class AcousticEngine
{
public:
    static float computeStandDistanceMeters (int roomIdx, float micX, float micY) noexcept
    {
        const int rIdx = std::clamp (roomIdx, 0, 2);
        const float roomW = (rIdx == 0) ? 22.0f : ((rIdx == 1) ? 28.0f : 55.0f);
        const float roomD = (rIdx == 0) ? 24.0f : ((rIdx == 1) ? 34.0f : 65.0f);
        const float xClamped = std::clamp (micX, -1.0f, 1.0f);
        const float yClamped = std::clamp (micY, 0.0f, 1.0f);
        const float depthFactor = juce::jmap (yClamped, 0.0f, 1.0f, 0.45f, 1.0f);
        const float mx = xClamped * (roomW * 0.42f) * depthFactor;
        const float my = juce::jmap (yClamped, 0.0f, 1.0f, 0.60f, roomD * 0.72f);
        return std::hypot (mx, my);
    }

    static float computeMainDirectDelayMs (int roomIdx, float mic1X, float mic1Y) noexcept
    {
        return (computeStandDistanceMeters (roomIdx, mic1X, mic1Y) / 343.0f) * 1000.0f;
    }

    void prepare (double sampleRate, int maxBlockSize)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        const float fs = static_cast<float> (sr);
        srScale44k = 44100.0f / fs;
        smoothCoeff = 1.0f - std::exp (-1.0f / (0.030f * fs));
        smoothInitialized = false;
        preDelayInitialized = false;
        smPreDelaySamples = 0.0f;
        smSumNorm = 1.0f;
        wasRoomActive = false;
        wasChamberActive = false;

        transFastCoeff  = 1.0f - std::exp (-1.0f / (0.0018f * fs));
        transSlowCoeff  = 1.0f - std::exp (-1.0f / (0.0280f * fs));
        atkFastCoeff    = 1.0f - std::exp (-1.0f / (0.0025f * fs));
        atkFastRelCoeff = 1.0f - std::exp (-1.0f / (0.0220f * fs));
        atkSlowCoeff    = 1.0f - std::exp (-1.0f / (0.0320f * fs));
        atkSlowRelCoeff = 1.0f - std::exp (-1.0f / (0.1400f * fs));
        atkDipSmCoeff   = 1.0f - std::exp (-1.0f / (0.0030f * fs));

        // Buffer ER contiguo calibrado hasta Estadio 65m (max ~395 ms -> 420 ms = 256 KB @ 48 kHz)
        size_t needed = std::max<size_t> (128, static_cast<size_t> (sr * 0.42) + 32);
        erBufSize = 1;
        while (erBufSize < needed) erBufSize <<= 1;
        erMask = erBufSize - 1;
        erStorage.assign (erBufSize * 2, 0.0f);
        erWritePos = 0;
        erClearCursor = erStorage.size();

        // Chamber max ER ~58.7 ms -> 68 ms (16 KB @ 48 kHz vs 32 KB en v1.0)
        size_t chNeeded = std::max<size_t> (64, static_cast<size_t> (sr * 0.068) + 16);
        chErBufSize = 1;
        while (chErBufSize < chNeeded) chErBufSize <<= 1;
        chErMask = chErBufSize - 1;
        chErBuf.assign (chErBufSize, 0.0f);
        chErWritePos = 0;
        chErClearCursor = chErBuf.size();

        static constexpr std::array<float, 4> liveDiffL { 5.3f, 8.9f, 13.7f, 21.1f };
        static constexpr std::array<float, 4> liveDiffR { 5.9f, 9.7f, 14.9f, 22.7f };
        static constexpr std::array<float, 4> chDiffL   { 4.3f, 7.1f, 11.3f, 16.7f };
        static constexpr std::array<float, 4> chDiffR   { 4.7f, 7.9f, 12.1f, 17.9f };
        roomDiffuser.prepare    (sr, liveDiffL, liveDiffR);
        chamberDiffuser.prepare (sr, chDiffL,   chDiffR);

        // FDNs SIMD con tamano exacto por linea (288 KB Estadio + 192 KB Chamber = 480 KB vs 2.0 MB!)
        static constexpr std::array<float, 8> liveMaxMs    { 64.0f, 79.0f, 96.0f, 114.0f, 133.0f, 154.0f, 175.0f, 196.0f };
        static constexpr std::array<float, 8> chamberMaxMs { 43.5f, 53.0f, 64.5f,  76.5f,  90.5f, 104.5f, 120.0f, 136.5f };
        roomFdn.prepare    (sr, liveMaxMs);
        chamberFdn.prepare (sr, chamberMaxMs);

        // Pre-Delay ajustado a 330 ms (128 KB @ 48 kHz vs 512 KB en v1.0)
        preDelay.prepare (sr, 330.0f);

        roomAmbComp.prepare (sr);
        roomAmbComp.configure (3, -24.0f, true, true, false);
        mainParComp.prepare (sr);
        mainParComp.configure (3, -24.0f, true, true, false);
        chamberAmbComp.prepare (sr);
        chamberAmbComp.configure (3, -24.0f, true, true, false);

        roomWetCleaner.prepare (sr);

        pairDecorL.prepare  (sr, 480.0f);
        pairDecorL2.prepare (sr, 1340.0f);
        pairDecorR.prepare  (sr, 730.0f);
        pairDecorR2.prepare (sr, 1890.0f);
        farLDecor.prepare   (sr, 590.0f);
        farLDecor2.prepare  (sr, 1620.0f);
        farRDecor.prepare   (sr, 890.0f);
        farRDecor2.prepare  (sr, 2240.0f);

        ambMicVoice.prepare (sr);
        mic2Eq.prepare (sr);
        mic3Eq.prepare (sr);
        mic4Eq.prepare (sr);

        midPhaseHpf.prepare (sr);   midPhaseHpf.setHighPass (125.0f, 0.7071f);
        airPhaseHpf.prepare (sr);   airPhaseHpf.setHighPass (175.0f, 0.7071f);
        deccaPhaseHpf.prepare (sr); deccaPhaseHpf.setHighPass (175.0f, 0.7071f);
        mainProxShelf.prepare (sr);

        roomLowShelf.prepare (sr);
        roomMidPeak.prepare (sr);
        roomHighShelf.prepare (sr);
        roomAirTailShelf.prepare (sr);
        roomBoomDip.prepare (sr);   roomBoomDip.setPeak (240.0f, -2.4f, 1.05f);
        roomSubHpf.prepare (sr);    roomSubHpf.setHighPass (48.0f, 0.7071f);
        deMudHpf.prepare (sr);      deMudHpf.setHighPass (165.0f, 0.7071f);
        deMudDip.prepare (sr);      deMudDip.setPeak (275.0f, -3.2f, 1.1f);

        chamberInHpf.prepare (sr);
        chamberInLpf.prepare (sr);
        chamberVoicePeak.prepare (sr);
        chamberBoomDip.prepare (sr); chamberBoomDip.setPeak (240.0f, -2.2f, 1.05f);
        chamberSubHpf.prepare (sr);  chamberSubHpf.setHighPass (55.0f, 0.7071f);

        convolverSpec.sampleRate = sr;
        convolverSpec.maximumBlockSize = static_cast<juce::uint32> (maxBlockSize);
        convolverSpec.numChannels = 2;
        if (customConvolver != nullptr)
            customConvolver->prepare (convolverSpec);

        mainAirLpL = mainAirLpR = 0.0f;
        airLpL = airLpR = 0.0f;
        farAirLpL = farAirLpR = 0.0f;
        standErLpL.fill (0.0f);
        standErLpR.fill (0.0f);
        er2DampLpL = er2DampLpR = 0.0f;
        ambTransFastL = ambTransFastR = 0.0f;
        ambTransSlowL = ambTransSlowR = 0.0f;
        atkFastEnv = atkSlowEnv = 0.0f; atkFadePos = 1.0f; atkSmGain = 1.0f; atkArmed = true;
        smLowDb = smMidDb = smHighDb = 0.0f;

        lastProxDb = -99.0f;
        lastAirTail = -1.0f;
        lastRoomProfileIdx = -1;
        lastRoomProfileWalls = -1;
        lastRoomProfileAir = -1.0f;
        lastChamberIdx = -1;
        lastChamberFdnIdx = -1;
        lastChamberFdnDecay = -1.0f;
        lastPhaseSrcIdx = -1;
        lfoPhaseL = 0.0f;
        lfoPhaseR = 1.5707963f;
    }

    void resetRoomState()
    {
        std::fill (erStorage.begin(), erStorage.end(), 0.0f);
        erClearCursor = erStorage.size();
        resetRoomScalarStates();
        roomDiffuser.reset();
        roomFdn.reset();
    }

    void resetChamberState()
    {
        std::fill (chErBuf.begin(), chErBuf.end(), 0.0f);
        chErClearCursor = chErBuf.size();
        resetChamberScalarStates();
        preDelay.reset();
        chamberDiffuser.reset();
        chamberFdn.reset();
    }

    void reset()
    {
        resetRoomState();
        resetChamberState();
        wasRoomActive = false;
        wasChamberActive = false;
        lastAirTail = -1.0f;
        lastRoomProfileIdx = -1;
        lastChamberFdnIdx = -1;
    }

    void notifyRoomBypassed()
    {
        if (wasRoomActive)
        {
            resetRoomScalarStates();
            erClearCursor = 0;
            roomDiffuser.beginProgressiveClear();
            roomFdn.beginProgressiveClear();
            wasRoomActive = false;
        }
        stepRoomProgressiveClear (2048);
    }

    void loadCustomImpulseResponse (const juce::File& file)
    {
        if (! file.existsAsFile()) return;
        if (customConvolver == nullptr)
        {
            auto conv = std::make_unique<juce::dsp::Convolution>();
            if (convolverSpec.sampleRate > 0.0 && convolverSpec.maximumBlockSize > 0)
                conv->prepare (convolverSpec);
            customConvolver = std::move (conv);
        }
        customConvolver->loadImpulseResponse (file,
                                              juce::dsp::Convolution::Stereo::yes,
                                              juce::dsp::Convolution::Trim::yes,
                                              0);
        customIRLoaded.store (true, std::memory_order_release);
        loadedIRName = file.getFileNameWithoutExtension();
    }

    juce::String getLoadedIRName() const { return loadedIRName; }

    void updateMicEq (int micSlot, bool enabled, int eqModel, float hpfHz,
                      int lowFreqIdx, float lowDb,
                      int midFreqIdx, float midDb,
                      int highFreqIdx, float highDb)
    {
        if (micSlot == 2)
            mic2Eq.updateParameters (enabled, eqModel, hpfHz, lowFreqIdx, lowDb, midFreqIdx, midDb, highFreqIdx, highDb);
        else if (micSlot == 3)
            mic3Eq.updateParameters (enabled, eqModel, hpfHz, lowFreqIdx, lowDb, midFreqIdx, midDb, highFreqIdx, highDb);
        else if (micSlot == 4)
            mic4Eq.updateParameters (enabled, eqModel, hpfHz, lowFreqIdx, lowDb, midFreqIdx, midDb, highFreqIdx, highDb);
    }

    void processMultiMicRoom (juce::AudioBuffer<float>& buffer,
                              const MultiMicRoomConfig& cfg,
                              juce::AudioBuffer<float>* mainTapOut = nullptr)
    {
        if (buffer.getNumChannels() < 2) return;

        if (! wasRoomActive)
        {
            ensureRoomCleared();
            wasRoomActive = true;
        }

        if (cfg.sourceIdx != lastPhaseSrcIdx)
        {
            float pairCut = 125.0f, farCut = 175.0f;
            switch (std::clamp (cfg.sourceIdx, 0, 9))
            {
                case 0:
                    pairCut = 165.0f; farCut = 230.0f;
                    ambMicVoice.setHighShelf (6800.0f, -1.6f);
                    break;
                case 1:
                    pairCut = 100.0f; farCut = 140.0f;
                    ambMicVoice.setHighShelf (5600.0f, -2.8f);
                    break;
                case 2:
                    pairCut = 115.0f; farCut = 155.0f;
                    ambMicVoice.setBypass();
                    break;
                case 3:
                    pairCut = 110.0f; farCut = 155.0f;
                    ambMicVoice.setBypass();
                    break;
                case 4:
                case 5:
                    pairCut = 130.0f; farCut = 180.0f;
                    ambMicVoice.setHighShelf (6200.0f, -1.8f);
                    break;
                case 6:
                    pairCut = 170.0f; farCut = 230.0f;
                    ambMicVoice.setHighShelf (5200.0f, -2.2f);
                    break;
                case 7: // Line / Direct (Full-Range transparente)
                    pairCut = 115.0f; farCut = 155.0f;
                    ambMicVoice.setBypass();
                    break;
                case 8: // FRFR Cab (Full-Range wedge)
                    pairCut = 120.0f; farCut = 160.0f;
                    ambMicVoice.setBypass();
                    break;
                case 9: // PA Line Array + Dual-18 Subs
                    pairCut = 105.0f; farCut = 145.0f;
                    ambMicVoice.setBypass();
                    break;
            }
            midPhaseHpf.setHighPass   (pairCut, 0.7071f);
            airPhaseHpf.setHighPass   (farCut, 0.7071f);
            deccaPhaseHpf.setHighPass (farCut, 0.7071f);
            lastPhaseSrcIdx = cfg.sourceIdx;
        }

        static constexpr std::array<float, 8> venueDelays   { 34.7f, 43.3f, 52.9f,  64.1f,  75.7f,  88.3f, 102.1f, 117.7f };
        static constexpr std::array<float, 8> concertDelays { 45.7f, 56.9f, 69.1f,  82.7f,  97.3f, 113.1f, 129.7f, 148.3f };
        static constexpr std::array<float, 8> stadiumDelays { 61.3f, 76.1f, 92.9f, 110.3f, 128.9f, 149.3f, 169.7f, 191.3f };

        const int rIdx = std::clamp (cfg.roomIdx, 0, 2);
        const int wLive = (cfg.wallsLive != 0) ? 1 : 0;
        const float airTail = std::clamp (cfg.roomAirTail, 0.0f, 1.0f);

        if (std::abs (airTail - lastAirTail) > 0.005f)
        {
            // Esquina en 8.5 kHz (por encima de la sibilancia 6-7 kHz) para aire abierto sin chillon
            roomAirTailShelf.setHighShelf (8500.0f, juce::jmap (airTail, 0.0f, 1.0f, -1.8f, 3.0f));
            lastAirTail = airTail;
        }

        float targetLowDb = 0.0f, targetMidDb = 0.0f, targetHighDb = 0.0f;
        float lowFreq = 120.0f, midFreq = 1400.0f, midQ = 0.95f, highFreq = 8200.0f;
        float baseRt60 = 2.15f, damp44 = 0.35f, lfCutHz = 115.0f;
        float erDamp44  = 0.22f;
        float er2Damp44 = 0.42f;
        float fdnModMs  = 0.55f;

        if (rIdx == 0) // 0: VENUE (Club 24m)
        {
            lowFreq = 125.0f;  midFreq = 1650.0f; midQ = 1.00f; highFreq = 8200.0f;
            targetLowDb  = wLive ?  1.5f :  0.2f;
            targetMidDb  = wLive ?  0.5f :  0.0f;
            targetHighDb = wLive ?  0.8f : -1.6f;
            baseRt60     = wLive ? 2.25f : 1.35f;
            damp44       = wLive ? 0.28f : 0.58f;
            lfCutHz      = wLive ? 110.0f : 180.0f;
            erDamp44     = wLive ? 0.18f : 0.48f;
            er2Damp44    = wLive ? 0.36f : 0.64f;
            fdnModMs     = wLive ? 0.52f : 0.28f;
        }
        else if (rIdx == 1) // 1: CONCERT (Grand Hall 34m)
        {
            lowFreq = 110.0f;  midFreq = 1150.0f; midQ = 0.88f; highFreq = 9200.0f;
            targetLowDb  = wLive ?  2.2f :  0.8f;
            targetMidDb  = wLive ?  0.6f : -0.3f;
            targetHighDb = wLive ?  1.2f : -1.4f;
            baseRt60     = wLive ? 3.15f : 1.85f;
            damp44       = wLive ? 0.22f : 0.50f;
            lfCutHz      = wLive ? 95.0f : 155.0f;
            erDamp44     = wLive ? 0.14f : 0.40f;
            er2Damp44    = wLive ? 0.30f : 0.56f;
            fdnModMs     = wLive ? 0.68f : 0.36f;
        }
        else // 2: STADIUM (Open Arena 65m)
        {
            lowFreq = 100.0f;  midFreq = 920.0f;  midQ = 0.85f; highFreq = 7400.0f;
            targetLowDb  = wLive ?  2.4f :  1.0f;
            targetMidDb  = wLive ?  0.4f :  0.0f;
            targetHighDb = wLive ?  0.5f : -2.2f;
            baseRt60     = wLive ? 4.45f : 2.55f;
            damp44       = wLive ? 0.30f : 0.60f;
            lfCutHz      = wLive ? 105.0f : 170.0f;
            erDamp44     = wLive ? 0.20f : 0.48f;
            er2Damp44    = wLive ? 0.38f : 0.64f;
            fdnModMs     = wLive ? 0.95f : 0.55f;
        }

        const bool roomOrWallChanged = (rIdx != lastRoomProfileIdx || wLive != lastRoomProfileWalls);
        if (roomOrWallChanged)
        {
            if (rIdx == 0)
            {
                roomSubHpf.setHighPass (wLive ? 50.0f : 68.0f, 0.7071f);
                roomBoomDip.setPeak (245.0f, wLive ? -2.0f : -3.4f, 1.08f);
            }
            else if (rIdx == 1)
            {
                roomSubHpf.setHighPass (wLive ? 42.0f : 58.0f, 0.7071f);
                roomBoomDip.setPeak (225.0f, wLive ? -1.8f : -3.0f, 1.02f);
            }
            else
            {
                roomSubHpf.setHighPass (wLive ? 48.0f : 65.0f, 0.72f);
                roomBoomDip.setPeak (235.0f, wLive ? -2.4f : -3.6f, 1.05f);
            }
        }

        if (roomOrWallChanged || std::abs (airTail - lastRoomProfileAir) > 0.004f)
        {
            const float effRt60 = baseRt60 * (0.88f + airTail * 0.28f);
            const float effDamp = std::clamp (damp44 - airTail * 0.14f, 0.08f, 0.85f);
            const auto& activeDelays = (rIdx == 0) ? venueDelays : ((rIdx == 1) ? concertDelays : stadiumDelays);
            roomFdn.setProfile (activeDelays, effRt60, effDamp, fdnModMs, lfCutHz);
            lastRoomProfileIdx   = rIdx;
            lastRoomProfileWalls = wLive;
            lastRoomProfileAir   = airTail;
        }

        const float erDampCoeff  = std::pow (erDamp44,  srScale44k);
        const float er2DampCoeff = std::pow (er2Damp44, srScale44k);
        const float roomDiffAmt = wLive ? (rIdx == 2 ? 0.62f : 0.52f) : (rIdx == 2 ? 0.42f : 0.30f);

        const float roomW = (rIdx == 0) ? 22.0f : ((rIdx == 1) ? 28.0f : 55.0f);
        const float roomD = (rIdx == 0) ? 24.0f : ((rIdx == 1) ? 34.0f : 65.0f);
        const float roomH = (rIdx == 0) ? 8.5f  : ((rIdx == 1) ? 14.0f : 26.0f);
        const float speed = 343.0f;
        const float wallRef = (rIdx == 2) ? (wLive ? 0.76f : 0.48f)
                                          : (wLive ? 0.74f : 0.44f);
        const float wallRef2 = wallRef * (wLive ? 0.60f : 0.42f);
        const float critDistM = roomD * (wLive ? 0.22f : 0.38f);

        float srcHeightZ = 1.60f;
        float sideErGain = 1.0f;
        float floorErGain = 1.0f;
        float proxMaxDb = 2.2f;

        switch (std::clamp (cfg.sourceIdx, 0, 9))
        {
            case 0: srcHeightZ = 1.85f; sideErGain = 0.90f; floorErGain = 0.78f; proxMaxDb = 2.8f; break;
            case 1: srcHeightZ = 1.20f; sideErGain = 1.24f; floorErGain = 1.25f; proxMaxDb = 1.8f; break;
            case 2: srcHeightZ = 1.50f; sideErGain = 1.18f; floorErGain = 0.95f; proxMaxDb = 1.6f; break;
            case 3: srcHeightZ = 2.20f; sideErGain = 1.05f; floorErGain = 0.95f; proxMaxDb = 2.0f; break;
            case 7: srcHeightZ = 1.55f; sideErGain = 1.00f; floorErGain = 0.90f; proxMaxDb = 1.8f; break;
            case 8: srcHeightZ = 0.75f; sideErGain = 1.06f; floorErGain = 1.20f; proxMaxDb = 2.1f; break;
            case 9: srcHeightZ = 3.80f; sideErGain = 1.15f; floorErGain = 1.10f; proxMaxDb = 1.8f; break;
            default: srcHeightZ = 1.05f; sideErGain = 1.08f; floorErGain = 1.15f; proxMaxDb = 2.4f; break;
        }
        const float micHeightZ = 1.65f;
        const float fs = static_cast<float> (sr);

        std::uint8_t effectiveMask = cfg.soloMask;
        if (cfg.modeIdx == 0)
            effectiveMask &= static_cast<std::uint8_t> (~0x01u);
        const bool anySoloActive = (effectiveMask != 0);

        std::array<float, 4> distMeters {};
        std::array<float, 4> targetPanL {}, targetPanR {};
        std::array<float, 4> targetDelay {};
        std::array<float, 4> targetGain {};
        std::array<float, 4> targetMicY {};
        std::array<float, 4> targetDirWeight {};
        std::array<float, 4> targetAmbWeight {};
        std::array<float, 4> targetWallDelayL {}, targetWallDelayR {}, targetWallGainL {}, targetWallGainR {};

        std::array<std::array<float, 6>, 4> targetStandEr {};
        const float ceilImageZ  = std::max (2.5f, 2.0f * roomH - srcHeightZ - micHeightZ);
        const float floorImageZ = srcHeightZ + micHeightZ;

        for (size_t s = 0; s < 4; ++s)
        {
            const bool mutedByReverb = (cfg.modeIdx == 0 && s == 0);
            const bool bitSet        = ((effectiveMask >> s) & 0x01u) != 0;
            const bool mutedBySolo   = anySoloActive && (! bitSet);

            targetGain[s] = (mutedBySolo || mutedByReverb) ? 0.0f : cfg.micGain[s];
            targetMicY[s] = cfg.micY[s];

            const float depthFactor = juce::jmap (cfg.micY[s], 0.0f, 1.0f, 0.45f, 1.0f);
            const float mx = cfg.micX[s] * (roomW * 0.42f) * depthFactor;
            const float my = juce::jmap (cfg.micY[s], 0.0f, 1.0f, 0.60f, roomD * 0.72f);
            distMeters[s] = std::hypot (mx, my);

            // Reflexiones tempranas 3D de 1er orden independientes por atril (paredes, piso, techo y fondo)
            const float dLW  = std::hypot (roomW + mx, my);
            const float dRW  = std::hypot (roomW - mx, my);
            const float dFl  = std::hypot (distMeters[s], floorImageZ);
            const float dCl  = std::hypot (distMeters[s], ceilImageZ);
            const float dBkL = std::hypot (mx + roomW * 0.20f, std::max (4.0f, 1.85f * roomD - my));
            const float dBkR = std::hypot (mx - roomW * 0.20f, std::max (4.0f, 1.85f * roomD - my));

            targetStandEr[s] = {
                (dLW  / speed) * fs, (dRW  / speed) * fs,
                (dFl  / speed) * fs, (dCl  / speed) * fs,
                (dBkL / speed) * fs, (dBkR / speed) * fs
            };

            const float dcFactor = distMeters[s] / std::max (1.5f, critDistM);
            const float rawDirW = 1.0f / (1.0f + dcFactor * (s == 0 ? 0.48f : 0.90f));
            // Piso sutil (0.42) en FOH / Shotguns para que no se apaguen al fondo del estadio
            targetDirWeight[s] = (s == 0) ? rawDirW : std::max (0.42f, rawDirW);
            targetAmbWeight[s] = std::clamp (0.24f + (1.0f - rawDirW) * 1.22f, 0.20f, 1.45f);

            const float distWallL = std::max (0.80f, (roomW * 0.5f) + mx);
            const float distWallR = std::max (0.80f, (roomW * 0.5f) - mx);
            const float latBase   = (wLive ? 0.34f : 0.16f) * sideErGain;
            targetWallDelayL[s] = ((distMeters[s] + distWallL * 1.25f) / speed) * fs;
            targetWallDelayR[s] = ((distMeters[s] + distWallR * 1.25f) / speed) * fs;
            targetWallGainL[s]  = latBase / (1.0f + distWallL * 0.22f);
            targetWallGainR[s]  = latBase / (1.0f + distWallR * 0.22f);

            const float panScale = (s == 0) ? 0.55f : (s == 1 ? 0.75f : 0.94f);
            const float pan = std::clamp (cfg.micX[s] * panScale, -0.96f, 0.96f);
            const float ang = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
            targetPanL[s] = std::cos (ang) * 1.414f;
            targetPanR[s] = std::sin (ang) * 1.414f;

            targetDelay[s] = cfg.phaseSafe ? 0.0f : ((distMeters[s] / speed) * fs);
        }

        // Suma aditiva pura de consola: subir FOH o SHOTGUN L/R nunca baja la presencia de 1:STAGE CLOSE!
        constexpr float targetSumNorm = 1.0f;

        const float proxDb = juce::jmap (std::clamp (distMeters[0], 0.6f, 3.0f), 0.6f, 3.0f, proxMaxDb, 0.0f);
        if (std::abs (proxDb - lastProxDb) > 0.05f)
        {
            mainProxShelf.setLowShelf (135.0f, proxDb);
            lastProxDb = proxDb;
        }

        // Nube difusa de 2do orden (8 rebotes) anclada al centro acustico fijo del recinto:
        // mover 2:FOH PAIR o 3/4:SHOTGUN nunca desplaza ni altera el timbre de 1:STAGE CLOSE
        const float centerY  = roomD * 0.35f;
        const float dCenterW = std::hypot (roomW, centerY);
        const float dBackC   = std::hypot (roomW * 0.20f, std::max (4.0f, 1.85f * roomD - centerY));
        const float ceil2Z   = std::max (2.5f, 1.6f * roomH - srcHeightZ - micHeightZ);

        const float dWLR        = std::hypot (1.85f * roomW, centerY + 2.0f);
        const float dWRL        = std::hypot (1.85f * roomW, centerY + 2.4f);
        const float dWL_Ceil    = std::hypot (dCenterW,        ceil2Z);
        const float dWR_Ceil    = std::hypot (dCenterW + 0.5f, ceil2Z);
        const float dWL_Floor   = std::hypot (dCenterW,        floorImageZ);
        const float dWR_Floor   = std::hypot (dCenterW + 0.5f, floorImageZ);
        const float dBack_CeilL = std::hypot (dBackC,          roomH * 1.15f);
        const float dBack_CeilR = std::hypot (dBackC,          roomH * 1.25f);

        std::array<float, 8> targetEr2Samples {
            (dWLR        / speed) * fs, (dWRL        / speed) * fs,
            (dWL_Ceil    / speed) * fs, (dWR_Ceil    / speed) * fs,
            (dWL_Floor   / speed) * fs, (dWR_Floor   / speed) * fs,
            (dBack_CeilL / speed) * fs, (dBack_CeilR / speed) * fs
        };

        const int numSamples = buffer.getNumSamples();

        if (! smoothInitialized)
        {
            smDelay      = targetDelay;
            smPanL       = targetPanL;
            smPanR       = targetPanR;
            smGain       = targetGain;
            smMicY       = targetMicY;
            smDirWeight  = targetDirWeight;
            smAmbWeight  = targetAmbWeight;
            smWallDelayL = targetWallDelayL;
            smWallDelayR = targetWallDelayR;
            smWallGainL  = targetWallGainL;
            smWallGainR  = targetWallGainR;
            smStandEr    = targetStandEr;
            smEr2Samples = targetEr2Samples;
            smSumNorm    = targetSumNorm;
            smLowDb      = targetLowDb;
            smMidDb      = targetMidDb;
            smHighDb     = targetHighDb;
            roomLowShelf.setLowShelf (lowFreq, smLowDb);
            roomMidPeak.setPeak (midFreq, smMidDb, midQ);
            roomHighShelf.setHighShelf (highFreq, smHighDb);
            smoothInitialized = true;
        }
        else
        {
            const float blockAlpha = 1.0f - std::exp (-static_cast<float> (numSamples) / (0.030f * fs));
            const bool eqMoving = roomOrWallChanged
                               || std::abs (targetLowDb  - smLowDb)  > 0.005f
                               || std::abs (targetMidDb  - smMidDb)  > 0.005f
                               || std::abs (targetHighDb - smHighDb) > 0.005f;
            if (eqMoving)
            {
                smLowDb  += blockAlpha * (targetLowDb  - smLowDb);
                smMidDb  += blockAlpha * (targetMidDb  - smMidDb);
                smHighDb += blockAlpha * (targetHighDb - smHighDb);
                if (std::abs (targetLowDb  - smLowDb)  <= 0.005f) smLowDb  = targetLowDb;
                if (std::abs (targetMidDb  - smMidDb)  <= 0.005f) smMidDb  = targetMidDb;
                if (std::abs (targetHighDb - smHighDb) <= 0.005f) smHighDb = targetHighDb;

                roomLowShelf.setLowShelf (lowFreq, smLowDb);
                roomMidPeak.setPeak (midFreq, smMidDb, midQ);
                roomHighShelf.setHighShelf (highFreq, smHighDb);
            }
        }

        const float pairW = std::clamp (cfg.pairSpread, 0.0f, 1.5f);
        const float polaritySign = cfg.phaseInvert ? -1.0f : 1.0f;

        const float airMax44 = (rIdx == 2) ? (wLive ? 0.56f : 0.70f)
                                           : ((rIdx == 1) ? 0.50f : 0.46f);
        const float airMaxCoeff     = std::pow (airMax44, srScale44k);
        const float pairAirMaxCoeff = std::pow (airMax44 * 0.90f, srScale44k);
        const float mainAirMaxCoeff = std::pow (0.34f, srScale44k);

        const float lfoIncL = juce::MathConstants<float>::twoPi * 0.37f / fs;
        const float lfoIncR = juce::MathConstants<float>::twoPi * 0.43f / fs;
        const float modDepthSamps = 0.00028f * fs;

        const float mainCloseAmbFloor = wLive ? 0.12f : 0.03f;
        constexpr float reMicUnityMakeup = 1.38f;
        constexpr float twoPi = juce::MathConstants<float>::twoPi;
        const float oneMinusErDamp  = 1.0f - erDampCoeff;
        const float oneMinusEr2Damp = 1.0f - er2DampCoeff;
        const float oneMinusTransF  = 1.0f - transFastCoeff;
        const float oneMinusTransS  = 1.0f - transSlowCoeff;
        const float outGainSign     = polaritySign * reMicUnityMakeup;

        auto* left  = buffer.getWritePointer (0);
        auto* right = buffer.getWritePointer (1);
        float* erBufL = erStorage.data();
        float* erBufR = erBufL + erBufSize;
        float dummyGr = 0.0f;

        // Deteccion granular por atril y para ER2:
        // - ER2 (8 taps) esta anclado al centro del recinto -> casi SIEMPRE estatico incluso con 360 Motion ON!
        // - Los atriles inactivos (gain == 0) o estacionarios (ej. 1:CLOSE fijo mientras 3/4 orbitan)
        //   usan ruta estatica precalculada (0 clamps, 0 casts, 0 suavizado por muestra)!
        const bool sumNormMoving = (std::abs (targetSumNorm - smSumNorm) > 1e-4f);
        if (! sumNormMoving)
            smSumNorm = targetSumNorm;

        bool er2Moving = false;
        for (size_t e2 = 0; e2 < 8; ++e2)
        {
            if (std::abs (targetEr2Samples[e2] - smEr2Samples[e2]) > 1e-3f)
            {
                er2Moving = true;
                break;
            }
        }
        if (! er2Moving)
            smEr2Samples = targetEr2Samples;

        std::array<bool, 4> standActive {
            (targetGain[0] > 0.0005f || smGain[0] > 0.0005f),
            (targetGain[1] > 0.0005f || smGain[1] > 0.0005f),
            (targetGain[2] > 0.0005f || smGain[2] > 0.0005f),
            (targetGain[3] > 0.0005f || smGain[3] > 0.0005f)
        };

        std::array<bool, 4> standMoving { false, false, false, false };
        for (size_t s = 0; s < 4; ++s)
        {
            if (! standActive[s])
            {
                // Atril silenciado: fija su estado al objetivo sin gastar ciclos en el bucle de muestras!
                smDelay[s]      = targetDelay[s];
                smPanL[s]       = targetPanL[s];
                smPanR[s]       = targetPanR[s];
                smGain[s]       = targetGain[s];
                smMicY[s]       = targetMicY[s];
                smDirWeight[s]  = targetDirWeight[s];
                smAmbWeight[s]  = targetAmbWeight[s];
                smWallDelayL[s] = targetWallDelayL[s];
                smWallDelayR[s] = targetWallDelayR[s];
                smWallGainL[s]  = targetWallGainL[s];
                smWallGainR[s]  = targetWallGainR[s];
                smStandEr[s]    = targetStandEr[s];
                continue;
            }

            bool mv = (std::abs (targetDelay[s]      - smDelay[s])      > 1e-3f
                    || std::abs (targetPanL[s]       - smPanL[s])       > 1e-4f
                    || std::abs (targetPanR[s]       - smPanR[s])       > 1e-4f
                    || std::abs (targetGain[s]       - smGain[s])       > 1e-4f
                    || std::abs (targetMicY[s]       - smMicY[s])       > 1e-4f
                    || std::abs (targetWallDelayL[s] - smWallDelayL[s]) > 1e-3f
                    || std::abs (targetWallDelayR[s] - smWallDelayR[s]) > 1e-3f);
            if (! mv)
            {
                for (size_t e = 0; e < 6; ++e)
                    if (std::abs (targetStandEr[s][e] - smStandEr[s][e]) > 1e-3f) { mv = true; break; }
            }

            standMoving[s] = mv;
            if (! mv)
            {
                smDelay[s]      = targetDelay[s];
                smPanL[s]       = targetPanL[s];
                smPanR[s]       = targetPanR[s];
                smGain[s]       = targetGain[s];
                smMicY[s]       = targetMicY[s];
                smDirWeight[s]  = targetDirWeight[s];
                smAmbWeight[s]  = targetAmbWeight[s];
                smWallDelayL[s] = targetWallDelayL[s];
                smWallDelayR[s] = targetWallDelayR[s];
                smWallGainL[s]  = targetWallGainL[s];
                smWallGainR[s]  = targetWallGainR[s];
                smStandEr[s]    = targetStandEr[s];
            }
        }

        const bool stand0Active    = standActive[0];
        const bool stand1Active    = standActive[1];
        const bool stand2Active    = standActive[2];
        const bool stand3Active    = standActive[3];
        const bool anyAmbMicActive = stand1Active || stand2Active || stand3Active;
        const bool needRoomFdn     = anyAmbMicActive
                                  || (stand0Active && (targetMicY[0] > 0.04f || mainCloseAmbFloor > 0.01f));
        const bool doPhaseSafe     = cfg.phaseSafe;
        const bool doMainStereo    = cfg.mainStereo;
        const bool doDeMud         = cfg.deMudOn;
        const bool doParCrush      = cfg.roomParallelCrush && (cfg.roomParallelAmt > 0.001f);
        const bool doMainParCrush  = cfg.mainParallelCrush && (cfg.roomParallelAmt > 0.001f) && stand0Active;
        const float roomAtk        = std::clamp (cfg.roomAttack, 0.0f, 1.0f);
        const float atkRampSec     = 0.015f + std::pow (roomAtk, 1.30f) * 0.165f;
        const float atkRampInc     = 1.0f / (atkRampSec * fs);
        const float atkMinGain     = 1.0f - 0.88f * roomAtk;
        const int  srcMode         = cfg.sourceIdx;

        const bool captureMainTap = (mainTapOut != nullptr)
                                 && (cfg.modeIdx == 1)
                                 && (mainTapOut->getNumChannels() >= 2)
                                 && (mainTapOut->getNumSamples() >= numSamples);
        float* mainTapL = captureMainTap ? mainTapOut->getWritePointer (0) : nullptr;
        float* mainTapR = captureMainTap ? mainTapOut->getWritePointer (1) : nullptr;

        constexpr int kChunk = 64;
        const float maxErD = static_cast<float> (erBufSize > static_cast<size_t> (kChunk + 10) ? (erBufSize - kChunk - 6) : 4);

        // Acota todos los retardos objetivo 1 sola vez por bloque -> garantiza lectura segura sin std::clamp por muestra!
        for (size_t s = 0; s < 4; ++s)
        {
            targetDelay[s]      = std::clamp (targetDelay[s],      0.0f, maxErD);
            targetWallDelayL[s] = std::clamp (targetWallDelayL[s], 0.0f, maxErD);
            targetWallDelayR[s] = std::clamp (targetWallDelayR[s], 0.0f, maxErD);
            for (size_t e = 0; e < 6; ++e)
                targetStandEr[s][e] = std::clamp (targetStandEr[s][e], 0.0f, maxErD);
            if (! standMoving[s])
            {
                smDelay[s]      = targetDelay[s];
                smWallDelayL[s] = targetWallDelayL[s];
                smWallDelayR[s] = targetWallDelayR[s];
                smStandEr[s]    = targetStandEr[s];
            }
            else
            {
                smDelay[s]      = std::clamp (smDelay[s],      0.0f, maxErD);
                smWallDelayL[s] = std::clamp (smWallDelayL[s], 0.0f, maxErD);
                smWallDelayR[s] = std::clamp (smWallDelayR[s], 0.0f, maxErD);
                for (size_t e = 0; e < 6; ++e)
                    smStandEr[s][e] = std::clamp (smStandEr[s][e], 0.0f, maxErD);
            }
        }
        for (size_t e2 = 0; e2 < 8; ++e2)
        {
            targetEr2Samples[e2] = std::clamp (targetEr2Samples[e2], 0.0f, maxErD);
            if (! er2Moving) smEr2Samples[e2] = targetEr2Samples[e2];
            else             smEr2Samples[e2] = std::clamp (smEr2Samples[e2], 0.0f, maxErD);
        }

        // Helpers precalculados de lectura rapida (0 clamps en ruta estatica Y en ruta movil acotada!)
        struct StaticTap { size_t dInt = 0; float frac = 0.0f; };
        auto makeTap = [maxErD] (float dSamps) noexcept -> StaticTap
        {
            const float d = std::clamp (dSamps, 0.0f, maxErD);
            const auto di = static_cast<size_t> (d);
            return { di, d - static_cast<float> (di) };
        };
        auto readTap = [lMask = erMask] (const float* buf, size_t wPos, StaticTap t) noexcept -> float
        {
            const size_t i0 = (wPos - t.dInt) & lMask;
            const size_t i1 = (i0 - 1) & lMask;
            return buf[i0] + t.frac * (buf[i1] - buf[i0]);
        };
        auto readTapHermite = [lMask = erMask] (const float* buf, size_t wPos, StaticTap t) noexcept -> float
        {
            if (t.dInt == 0)
            {
                const size_t i0 = wPos & lMask;
                const size_t i1 = (i0 - 1) & lMask;
                return buf[i0] + t.frac * (buf[i1] - buf[i0]);
            }
            const size_t i0  = (wPos - t.dInt) & lMask;
            const size_t im1 = (i0 + 1) & lMask;
            const size_t i1  = (i0 - 1) & lMask;
            const size_t i2  = (i1 - 1) & lMask;
            const float ym1 = buf[im1], y0 = buf[i0], y1 = buf[i1], y2 = buf[i2];
            const float c1 = 0.5f * (y1 - ym1);
            const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
            const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
            return ((c3 * t.frac + c2) * t.frac + c1) * t.frac + y0;
        };
        // Hermite cubica 4-pt segura (d < 1.0 usa lineal -> 0.000 ms exacto en PHASE SAFE, 0 clics!)
        auto readFracFast = [lMask = erMask] (const float* buf, size_t wPos, float d) noexcept -> float
        {
            if (d < 1.0f)
            {
                const float frac = std::max (0.0f, d);
                const size_t i0 = wPos & lMask;
                const size_t i1 = (i0 - 1) & lMask;
                return buf[i0] + frac * (buf[i1] - buf[i0]);
            }
            const auto dInt = static_cast<size_t> (d);
            const float t = d - static_cast<float> (dInt);
            const size_t i0  = (wPos - dInt) & lMask;
            const size_t im1 = (i0 + 1) & lMask;
            const size_t i1  = (i0 - 1) & lMask;
            const size_t i2  = (i1 - 1) & lMask;
            const float ym1 = buf[im1], y0 = buf[i0], y1 = buf[i1], y2 = buf[i2];
            const float c1 = 0.5f * (y1 - ym1);
            const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
            const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
            return ((c3 * t + c2) * t + c1) * t + y0;
        };

        std::array<StaticTap, 8> stEr2Tap {};
        if (! er2Moving)
            for (size_t e2 = 0; e2 < 8; ++e2) stEr2Tap[e2] = makeTap (smEr2Samples[e2]);

        std::array<StaticTap, 4> stDelTap {}, stWallLTap {}, stWallRTap {};
        std::array<std::array<StaticTap, 6>, 4> stStandErTap {};
        std::array<float, 4> stG {}, stDirW {}, stAmbW {}, stAirC {}, stLatScale {};
        const float pairSideDirScale = juce::jmap (pairW, 0.0f, 1.5f, 0.5f, 1.25f);
        const bool  isMonoSrcFold    = (((srcMode == 0 || srcMode == 7 || srcMode == 8 || srcMode == 9) && ! doMainStereo) || srcMode == 4 || srcMode == 6);
        const bool  isMonCrossSrc    = (srcMode == 3);

        auto updateStandDerivedWeights = [&] (size_t s) noexcept
        {
            const float ys = smMicY[s];
            if (s == 0)
            {
                stG[0]        = smGain[0] * smDirWeight[0];
                stDirW[0]     = juce::jmap (ys, 0.0f, 1.0f, 0.98f, 0.32f);
                stAmbW[0]     = juce::jmap (ys, 0.0f, 1.0f, mainCloseAmbFloor, 0.72f) * smAmbWeight[0];
                stAirC[0]     = ys * mainAirMaxCoeff;
                stLatScale[0] = juce::jmap (ys, 0.0f, 1.0f, wLive ? 0.22f : 0.05f, 0.45f);
            }
            else if (s == 1)
            {
                stG[1]        = smGain[1] * 0.88f * smDirWeight[1];
                stDirW[1]     = juce::jmap (ys, 0.0f, 1.0f, 0.76f, 0.16f);
                stAmbW[1]     = juce::jmap (ys, 0.0f, 1.0f, 0.28f, 0.98f) * smAmbWeight[1];
                stAirC[1]     = juce::jmap (ys, 0.0f, 1.0f, 0.0f, pairAirMaxCoeff);
                stLatScale[1] = juce::jmap (ys, 0.0f, 1.0f, 0.35f, 1.15f);
            }
            else
            {
                stG[s]        = smGain[s] * 0.86f * smDirWeight[s];
                stDirW[s]     = juce::jmap (ys, 0.0f, 1.0f, 0.72f, 0.22f);
                stAmbW[s]     = juce::jmap (ys, 0.0f, 1.0f, 0.26f, 1.08f) * smAmbWeight[s];
                stAirC[s]     = juce::jmap (ys, 0.0f, 1.0f, 0.0f, airMaxCoeff);
                stLatScale[s] = juce::jmap (ys, 0.0f, 1.0f, 0.35f, 1.0f);
            }
        };

        for (size_t s = 0; s < 4; ++s)
        {
            if (! standActive[s]) continue;
            updateStandDerivedWeights (s);
            if (! standMoving[s])
            {
                stDelTap[s]   = makeTap (smDelay[s]);
                stWallLTap[s] = makeTap (smWallDelayL[s]);
                stWallRTap[s] = makeTap (smWallDelayR[s]);
                for (size_t e = 0; e < 6; ++e) stStandErTap[s][e] = makeTap (smStandEr[s][e]);
            }
        }

        // Procesamiento en mini-bloques de 64 muestras (vive en L1 + FDN y Difusor SIMD por bloque!)
        const bool doMic2Eq = stand1Active && mic2Eq.isActive();
        const bool doMic3Eq = stand2Active && mic3Eq.isActive();
        const bool doMic4Eq = stand3Active && mic4Eq.isActive();

        const float chunkWeightAlpha = 1.0f - std::exp (-static_cast<float> (kChunk) / (0.030f * fs));
        alignas(16) float mainBufL[kChunk];
        alignas(16) float mainBufR[kChunk];
        alignas(16) float ambBufL[kChunk];
        alignas(16) float ambBufR[kChunk];
        alignas(16) float mic2BufL[kChunk];
        alignas(16) float mic2BufR[kChunk];
        alignas(16) float mic3Buf[kChunk];
        alignas(16) float mic3PanLG[kChunk];
        alignas(16) float mic3PanRG[kChunk];
        alignas(16) float mic4Buf[kChunk];
        alignas(16) float mic4PanLG[kChunk];
        alignas(16) float mic4PanRG[kChunk];
        alignas(16) float er2BufL[kChunk];
        alignas(16) float er2BufR[kChunk];
        alignas(16) float fdnInBufL[kChunk];
        alignas(16) float fdnInBufR[kChunk];
        alignas(16) float fdnOutBufL[kChunk];
        alignas(16) float fdnOutBufR[kChunk];
        alignas(16) float fdnRoomOutL[kChunk];
        alignas(16) float fdnRoomOutR[kChunk];
        alignas(16) float fdnFarOutL[kChunk];
        alignas(16) float fdnFarOutR[kChunk];
        alignas(16) float dryRefBuf[kChunk];
        alignas(16) float normBuf[kChunk];

        for (int offset = 0; offset < numSamples; offset += kChunk)
        {
            const int chunk = std::min (kChunk, numSamples - offset);
            const size_t chunkStartWp = erWritePos;

            // Fase 1: Escribir fuente en buffer ER + calcular nube de 2do orden (8 taps) y entrada del FDN
            {
                size_t wp = chunkStartWp;
                float lSmEr2[8];
                if (er2Moving)
                    for (size_t e2 = 0; e2 < 8; ++e2) lSmEr2[e2] = smEr2Samples[e2];

                for (int k = 0; k < chunk; ++k)
                {
                    const int i = offset + k;
                    const float dryL = left[i];
                    const float dryR = right[i];
                    dryRefBuf[k] = 0.5f * (std::abs (dryL) + std::abs (dryR));

                    float srcL = dryL, srcR = dryR;
                    if (isMonoSrcFold)
                        srcL = srcR = 0.5f * (dryL + dryR);
                    else if (isMonCrossSrc)
                    {
                        srcL = dryL * 0.82f + dryR * 0.18f;
                        srcR = dryR * 0.82f + dryL * 0.18f;
                    }

                    erBufL[wp] = srcL;
                    erBufR[wp] = srcR;

                    if (needRoomFdn)
                    {
                        float r2_0L, r2_1R, r2_2L, r2_3R, r2_4R, r2_5L, r2_6L, r2_7R;
                        if (! er2Moving)
                        {
                            r2_0L = readTap (erBufL, wp, stEr2Tap[0]);
                            r2_1R = readTap (erBufR, wp, stEr2Tap[1]);
                            r2_2L = readTap (erBufL, wp, stEr2Tap[2]);
                            r2_3R = readTap (erBufR, wp, stEr2Tap[3]);
                            r2_4R = readTap (erBufR, wp, stEr2Tap[4]);
                            r2_5L = readTap (erBufL, wp, stEr2Tap[5]);
                            r2_6L = readTap (erBufL, wp, stEr2Tap[6]);
                            r2_7R = readTap (erBufR, wp, stEr2Tap[7]);
                        }
                        else
                        {
                            for (size_t e2 = 0; e2 < 8; ++e2)
                                lSmEr2[e2] += smoothCoeff * (targetEr2Samples[e2] - lSmEr2[e2]);
                            r2_0L = readFracFast (erBufL, wp, lSmEr2[0]);
                            r2_1R = readFracFast (erBufR, wp, lSmEr2[1]);
                            r2_2L = readFracFast (erBufL, wp, lSmEr2[2]);
                            r2_3R = readFracFast (erBufR, wp, lSmEr2[3]);
                            r2_4R = readFracFast (erBufR, wp, lSmEr2[4]);
                            r2_5L = readFracFast (erBufL, wp, lSmEr2[5]);
                            r2_6L = readFracFast (erBufL, wp, lSmEr2[6]);
                            r2_7R = readFracFast (erBufR, wp, lSmEr2[7]);
                        }

                        const float rawEr2L = (r2_0L * 0.22f + r2_1R * 0.18f + r2_2L * 0.20f + r2_4R * 0.18f + r2_6L * 0.15f) * wallRef2;
                        const float rawEr2R = (r2_1R * 0.22f + r2_0L * 0.18f + r2_3R * 0.20f + r2_5L * 0.18f + r2_7R * 0.15f) * wallRef2;

                        er2DampLpL = rawEr2L * oneMinusEr2Damp + er2DampLpL * er2DampCoeff;
                        er2DampLpR = rawEr2R * oneMinusEr2Damp + er2DampLpR * er2DampCoeff;
                        er2BufL[k]   = er2DampLpL;
                        er2BufR[k]   = er2DampLpR;
                        fdnInBufL[k] = srcL + er2DampLpL * 0.58f;
                        fdnInBufR[k] = srcR + er2DampLpR * 0.58f;
                    }
                    else
                    {
                        er2BufL[k] = er2BufR[k] = 0.0f;
                    }

                    wp = (wp + 1) & erMask;
                }
                if (er2Moving && needRoomFdn)
                    for (size_t e2 = 0; e2 < 8; ++e2) smEr2Samples[e2] = lSmEr2[e2];
            }

            // Fase 2: Difusor AllPass + Hadamard FDN SIMD en bloque de 64 muestras (100% registros CPU!)
            if (needRoomFdn)
            {
                roomDiffuser.processStereoBlock (fdnInBufL, fdnInBufR, chunk, roomDiffAmt);
                roomFdn.processBlockMultiTap (fdnInBufL, fdnInBufR,
                                              fdnOutBufL, fdnOutBufR,
                                              fdnRoomOutL, fdnRoomOutR,
                                              fdnFarOutL, fdnFarOutR, chunk);
            }
            else
            {
                const size_t clrBytes = static_cast<size_t> (chunk) * sizeof (float);
                std::memset (fdnOutBufL,  0, clrBytes);
                std::memset (fdnOutBufR,  0, clrBytes);
                std::memset (fdnRoomOutL, 0, clrBytes);
                std::memset (fdnRoomOutR, 0, clrBytes);
                std::memset (fdnFarOutL,  0, clrBytes);
                std::memset (fdnFarOutR,  0, clrBytes);
            }

            // Actualiza pesos escalares suaves (air/lat/dirW/ambW) 1 vez por bloque de 64 muestras (~1.3 ms)
            // mientras los retardos/paneo/ganancia siguen 100% muestra por muestra (0 zipper, 0 jmaps internos!)
            const float cAlpha = (chunk == kChunk) ? chunkWeightAlpha
                                                   : (1.0f - std::exp (-static_cast<float> (chunk) / (0.030f * fs)));
            for (size_t s = 0; s < 4; ++s)
            {
                if (! standActive[s] || ! standMoving[s]) continue;
                smMicY[s]      += cAlpha * (targetMicY[s]      - smMicY[s]);
                smDirWeight[s] += cAlpha * (targetDirWeight[s] - smDirWeight[s]);
                smAmbWeight[s] += cAlpha * (targetAmbWeight[s] - smAmbWeight[s]);
                smWallGainL[s] += cAlpha * (targetWallGainL[s] - smWallGainL[s]);
                smWallGainR[s] += cAlpha * (targetWallGainR[s] - smWallGainR[s]);
                updateStandDerivedWeights (s);
            }

            const bool mv0 = standMoving[0];
            const bool mv1 = standMoving[1];
            const bool mv2 = standMoving[2];
            const bool mv3 = standMoving[3];

            // Fase 3: Mezcla de los 4 atriles (suavizado selectivo solo en atriles activos en movimiento!)
            erWritePos = chunkStartWp;
            for (int k = 0; k < chunk; ++k)
            {
                if (sumNormMoving)
                    smSumNorm += smoothCoeff * (targetSumNorm - smSumNorm);

                lfoPhaseL += lfoIncL;
                if (lfoPhaseL >= twoPi) lfoPhaseL -= twoPi;
                lfoPhaseR += lfoIncR;
                if (lfoPhaseR >= twoPi) lfoPhaseR -= twoPi;

                normBuf[k] = smSumNorm * outGainSign;

                const float er2L = er2BufL[k];
                const float er2R = er2BufR[k];
                const float fdnL     = fdnOutBufL[k];
                const float fdnR     = fdnOutBufR[k];
                const float fdnRoomL = fdnRoomOutL[k];
                const float fdnRoomR = fdnRoomOutR[k];
                const float fdnFarL  = fdnFarOutL[k];
                const float fdnFarR  = fdnFarOutR[k];
                const size_t wp  = erWritePos;

                float mL = 0.0f, mR = 0.0f;
                float aL = 0.0f, aR = 0.0f;

                // ATRIL 1: STAGE CLOSE
                if (stand0Active)
                {
                    if (mv0)
                    {
                        smDelay[0]      += smoothCoeff * (targetDelay[0]      - smDelay[0]);
                        smPanL[0]       += smoothCoeff * (targetPanL[0]       - smPanL[0]);
                        smPanR[0]       += smoothCoeff * (targetPanR[0]       - smPanR[0]);
                        smGain[0]       += smoothCoeff * (targetGain[0]       - smGain[0]);
                        smWallDelayL[0] += smoothCoeff * (targetWallDelayL[0] - smWallDelayL[0]);
                        smWallDelayR[0] += smoothCoeff * (targetWallDelayR[0] - smWallDelayR[0]);
                        if (needRoomFdn)
                            for (size_t e = 0; e < 6; ++e)
                                smStandEr[0][e] += smoothCoeff * (targetStandEr[0][e] - smStandEr[0][e]);
                    }

                    const float g            = mv0 ? (smGain[0] * smDirWeight[0]) : stG[0];
                    const float dirW         = stDirW[0];
                    const float ambW         = stAmbW[0];
                    const float mainAirCoeff = stAirC[0];
                    const float latScale     = stLatScale[0];

                    float dirL = mainProxShelf.processSample (0, mv0 ? readFracFast (erBufL, wp, smDelay[0]) : readTapHermite (erBufL, wp, stDelTap[0]));
                    float dirR = mainProxShelf.processSample (1, mv0 ? readFracFast (erBufR, wp, smDelay[0]) : readTapHermite (erBufR, wp, stDelTap[0]));

                    mainAirLpL = dirL * (1.0f - mainAirCoeff) + mainAirLpL * mainAirCoeff;
                    mainAirLpR = dirR * (1.0f - mainAirCoeff) + mainAirLpR * mainAirCoeff;
                    dirL = mainAirLpL;
                    dirR = mainAirLpR;

                    const float latL = (mv0 ? readFracFast (erBufL, wp, smWallDelayL[0]) : readTap (erBufL, wp, stWallLTap[0])) * smWallGainL[0] * latScale;
                    const float latR = (mv0 ? readFracFast (erBufR, wp, smWallDelayR[0]) : readTap (erBufR, wp, stWallRTap[0])) * smWallGainR[0] * latScale;

                    float erCardL = 0.0f, erCardR = 0.0f;
                    if (needRoomFdn)
                    {
                        float rLW, rRW, rFlL, rFlR, rClL, rClR, rBkL, rBkR;
                        if (! mv0)
                        {
                            const auto& t0 = stStandErTap[0];
                            rLW  = readTap (erBufL, wp, t0[0]); rRW  = readTap (erBufR, wp, t0[1]);
                            rFlL = readTap (erBufL, wp, t0[2]); rFlR = readTap (erBufR, wp, t0[2]);
                            rClL = readTap (erBufL, wp, t0[3]); rClR = readTap (erBufR, wp, t0[3]);
                            rBkL = readTap (erBufL, wp, t0[4]); rBkR = readTap (erBufR, wp, t0[5]);
                        }
                        else
                        {
                            const auto& e0 = smStandEr[0];
                            rLW  = readFracFast (erBufL, wp, e0[0]); rRW  = readFracFast (erBufR, wp, e0[1]);
                            rFlL = readFracFast (erBufL, wp, e0[2]); rFlR = readFracFast (erBufR, wp, e0[2]);
                            rClL = readFracFast (erBufL, wp, e0[3]); rClR = readFracFast (erBufR, wp, e0[3]);
                            rBkL = readFracFast (erBufL, wp, e0[4]); rBkR = readFracFast (erBufR, wp, e0[5]);
                        }

                        const float erSideL = (rLW * 0.44f + rRW * 0.26f) * sideErGain;
                        const float erSideR = (rRW * 0.44f + rLW * 0.26f) * sideErGain;
                        const float erVertL = rFlL * 0.26f * floorErGain + rClR * 0.22f;
                        const float erVertR = rFlR * 0.26f * floorErGain + rClL * 0.22f;
                        const float erBackL = rBkL * 0.22f + rBkR * 0.14f;
                        const float erBackR = rBkR * 0.22f + rBkL * 0.14f;

                        const float rawC_L = (erSideL * 0.65f + erVertL * 0.85f + erBackL * 0.25f) * wallRef + er2L * 0.65f;
                        const float rawC_R = (erSideR * 0.65f + erVertR * 0.85f + erBackR * 0.25f) * wallRef + er2R * 0.65f;
                        standErLpL[0] = rawC_L * oneMinusErDamp + standErLpL[0] * erDampCoeff;
                        standErLpR[0] = rawC_R * oneMinusErDamp + standErLpR[0] * erDampCoeff;
                        erCardL = standErLpL[0];
                        erCardR = standErLpR[0];
                    }

                    float sL = dirL * dirW + latL + (erCardL * 0.72f + fdnL * 0.46f) * ambW;
                    float sR = dirR * dirW + latR + (erCardR * 0.72f + fdnR * 0.46f) * ambW;

                    if (! doMainStereo)
                        sL = sR = 0.5f * (sL + sR);

                    mL = sL * smPanL[0] * g;
                    mR = sR * smPanR[0] * g;
                }

                // ATRIL 2: FOH PAIR
                if (stand1Active)
                {
                    if (mv1)
                    {
                        smDelay[1]      += smoothCoeff * (targetDelay[1]      - smDelay[1]);
                        smPanL[1]       += smoothCoeff * (targetPanL[1]       - smPanL[1]);
                        smPanR[1]       += smoothCoeff * (targetPanR[1]       - smPanR[1]);
                        smGain[1]       += smoothCoeff * (targetGain[1]       - smGain[1]);
                        smWallDelayL[1] += smoothCoeff * (targetWallDelayL[1] - smWallDelayL[1]);
                        smWallDelayR[1] += smoothCoeff * (targetWallDelayR[1] - smWallDelayR[1]);
                        for (size_t e = 0; e < 6; ++e)
                            smStandEr[1][e] += smoothCoeff * (targetStandEr[1][e] - smStandEr[1][e]);
                    }

                    const float g            = mv1 ? (smGain[1] * 0.88f * smDirWeight[1]) : stG[1];
                    const float fig8DirW     = stDirW[1];
                    const float fig8AmbW     = stAmbW[1];
                    const float pairAirCoeff = stAirC[1];
                    const float latScale     = stLatScale[1];

                    float dirL = mv1 ? readFracFast (erBufL, wp, smDelay[1]) : readTapHermite (erBufL, wp, stDelTap[1]);
                    float dirR = mv1 ? readFracFast (erBufR, wp, smDelay[1]) : readTapHermite (erBufR, wp, stDelTap[1]);

                    airLpL = dirL * (1.0f - pairAirCoeff) + airLpL * pairAirCoeff;
                    airLpR = dirR * (1.0f - pairAirCoeff) + airLpR * pairAirCoeff;
                    dirL = airLpL;
                    dirR = airLpR;

                    const float midDir  = 0.5f * (dirL + dirR);
                    const float sideDir = 0.5f * (dirL - dirR) * pairSideDirScale;
                    const float pL = (midDir + sideDir) * fig8DirW;
                    const float pR = (midDir - sideDir) * fig8DirW;

                    const float latL = (mv1 ? readFracFast (erBufL, wp, smWallDelayL[1]) : readTap (erBufL, wp, stWallLTap[1])) * smWallGainL[1] * latScale;
                    const float latR = (mv1 ? readFracFast (erBufR, wp, smWallDelayR[1]) : readTap (erBufR, wp, stWallRTap[1])) * smWallGainR[1] * latScale;

                    float rLW, rRW, rFlL, rFlR, rClL, rClR, rBkL, rBkR;
                    if (! mv1)
                    {
                        const auto& t1 = stStandErTap[1];
                        rLW  = readTap (erBufL, wp, t1[0]); rRW  = readTap (erBufR, wp, t1[1]);
                        rFlL = readTap (erBufL, wp, t1[2]); rFlR = readTap (erBufR, wp, t1[2]);
                        rClL = readTap (erBufL, wp, t1[3]); rClR = readTap (erBufR, wp, t1[3]);
                        rBkL = readTap (erBufL, wp, t1[4]); rBkR = readTap (erBufR, wp, t1[5]);
                    }
                    else
                    {
                        const auto& e1 = smStandEr[1];
                        rLW  = readFracFast (erBufL, wp, e1[0]); rRW  = readFracFast (erBufR, wp, e1[1]);
                        rFlL = readFracFast (erBufL, wp, e1[2]); rFlR = readFracFast (erBufR, wp, e1[2]);
                        rClL = readFracFast (erBufL, wp, e1[3]); rClR = readFracFast (erBufR, wp, e1[3]);
                        rBkL = readFracFast (erBufL, wp, e1[4]); rBkR = readFracFast (erBufR, wp, e1[5]);
                    }

                    const float erSideL = (rLW * 0.44f + rRW * 0.26f) * sideErGain;
                    const float erSideR = (rRW * 0.44f + rLW * 0.26f) * sideErGain;
                    const float erVertL = rFlL * 0.26f * floorErGain + rClR * 0.22f;
                    const float erVertR = rFlR * 0.26f * floorErGain + rClL * 0.22f;
                    const float erBackL = rBkL * 0.22f + rBkR * 0.14f;
                    const float erBackR = rBkR * 0.22f + rBkL * 0.14f;

                    const float rawF8_L = (erSideL * 1.25f + erVertL * 0.45f + erBackL * 0.80f) * wallRef + er2L * 1.05f;
                    const float rawF8_R = (erSideR * 1.25f + erVertR * 0.45f + erBackR * 0.80f) * wallRef + er2R * 1.05f;
                    standErLpL[1] = rawF8_L * oneMinusErDamp + standErLpL[1] * erDampCoeff;
                    standErLpR[1] = rawF8_R * oneMinusErDamp + standErLpR[1] * erDampCoeff;

                    float rL = latL + (standErLpL[1] * 0.78f + fdnRoomL * 0.94f) * fig8AmbW;
                    float rR = latR + (standErLpR[1] * 0.78f + fdnRoomR * 0.94f) * fig8AmbW;

                    if (doPhaseSafe)
                    {
                        rL = pairDecorL2.processSample (pairDecorL.processSample (midPhaseHpf.processSample (0, rL)));
                        rR = pairDecorR2.processSample (pairDecorR.processSample (midPhaseHpf.processSample (1, rR)));
                    }

                    const float rMid  = 0.5f * (rL + rR);
                    const float rSide = 0.5f * (rL - rR) * pairW;
                    const float m2L = (pL + rMid + rSide) * smPanL[1] * g;
                    const float m2R = (pR + rMid - rSide) * smPanR[1] * g;
                    if (doMic2Eq)
                    {
                        mic2BufL[k] = m2L;
                        mic2BufR[k] = m2R;
                    }
                    else
                    {
                        aL += m2L;
                        aR += m2R;
                    }
                }

                // ATRIL 3: SHOTGUN L
                if (stand2Active)
                {
                    if (mv2)
                    {
                        smDelay[2]      += smoothCoeff * (targetDelay[2]      - smDelay[2]);
                        smPanL[2]       += smoothCoeff * (targetPanL[2]       - smPanL[2]);
                        smPanR[2]       += smoothCoeff * (targetPanR[2]       - smPanR[2]);
                        smGain[2]       += smoothCoeff * (targetGain[2]       - smGain[2]);
                        smWallDelayL[2] += smoothCoeff * (targetWallDelayL[2] - smWallDelayL[2]);
                        smWallDelayR[2] += smoothCoeff * (targetWallDelayR[2] - smWallDelayR[2]);
                        for (size_t e = 0; e < 6; ++e)
                            smStandEr[2][e] += smoothCoeff * (targetStandEr[2][e] - smStandEr[2][e]);
                    }

                    const float g           = mv2 ? (smGain[2] * 0.86f * smDirWeight[2]) : stG[2];
                    const float farDirW     = stDirW[2];
                    const float farAmbW     = stAmbW[2];
                    const float farAirCoeff = stAirC[2];
                    const float latScale    = stLatScale[2];

                    float dirMonoL;
                    if (! mv2 && doPhaseSafe)
                        dirMonoL = 0.65f * readTapHermite (erBufL, wp, stDelTap[2]) + 0.35f * readTapHermite (erBufR, wp, stDelTap[2]);
                    else
                    {
                        const float modL = doPhaseSafe ? 0.0f : (AnalogDspFast::fastSin (lfoPhaseL) * modDepthSamps);
                        const float dFarL = smDelay[2] + modL;
                        dirMonoL = 0.65f * readFracPtr (erBufL, dFarL) + 0.35f * readFracPtr (erBufR, dFarL);
                    }
                    farAirLpL = dirMonoL * (1.0f - farAirCoeff) + farAirLpL * farAirCoeff;
                    dirMonoL = farAirLpL;

                    float latL, erSide2, erVert2, erBack2;
                    if (! mv2)
                    {
                        latL = (readTap (erBufL, wp, stWallLTap[2]) * smWallGainL[2]
                              + readTap (erBufR, wp, stWallRTap[2]) * smWallGainR[2] * 0.55f) * latScale;
                        const auto& t2 = stStandErTap[2];
                        erSide2 = (readTap (erBufL, wp, t2[0]) * 0.44f + readTap (erBufR, wp, t2[1]) * 0.26f) * sideErGain;
                        erVert2 = readTap (erBufL, wp, t2[2]) * 0.26f * floorErGain + readTap (erBufR, wp, t2[3]) * 0.22f;
                        erBack2 = readTap (erBufL, wp, t2[4]) * 0.22f + readTap (erBufR, wp, t2[5]) * 0.14f;
                    }
                    else
                    {
                        latL = (readFracFast (erBufL, wp, smWallDelayL[2]) * smWallGainL[2]
                              + readFracFast (erBufR, wp, smWallDelayR[2]) * smWallGainR[2] * 0.55f) * latScale;
                        const auto& e2 = smStandEr[2];
                        erSide2 = (readFracFast (erBufL, wp, e2[0]) * 0.44f + readFracFast (erBufR, wp, e2[1]) * 0.26f) * sideErGain;
                        erVert2 = readFracFast (erBufL, wp, e2[2]) * 0.26f * floorErGain + readFracFast (erBufR, wp, e2[3]) * 0.22f;
                        erBack2 = readFracFast (erBufL, wp, e2[4]) * 0.22f + readFracFast (erBufR, wp, e2[5]) * 0.14f;
                    }
                    const float rawEr2 = (erSide2 + erVert2 + erBack2) * wallRef + er2L;
                    standErLpL[2] = rawEr2 * oneMinusErDamp + standErLpL[2] * erDampCoeff;

                    const float rL = latL + (standErLpL[2] * 0.76f + fdnFarL * 0.98f) * farAmbW;
                    float capsuleL = dirMonoL * farDirW + rL;

                    if (doPhaseSafe)
                        capsuleL = farLDecor2.processSample (farLDecor.processSample (airPhaseHpf.processSample (0, capsuleL)));
                    if (doMic3Eq)
                    {
                        mic3Buf[k]   = capsuleL;
                        mic3PanLG[k] = smPanL[2] * g;
                        mic3PanRG[k] = smPanR[2] * g;
                    }
                    else
                    {
                        aL += capsuleL * smPanL[2] * g;
                        aR += capsuleL * smPanR[2] * g;
                    }
                }

                // ATRIL 4: SHOTGUN R
                if (stand3Active)
                {
                    if (mv3)
                    {
                        smDelay[3]      += smoothCoeff * (targetDelay[3]      - smDelay[3]);
                        smPanL[3]       += smoothCoeff * (targetPanL[3]       - smPanL[3]);
                        smPanR[3]       += smoothCoeff * (targetPanR[3]       - smPanR[3]);
                        smGain[3]       += smoothCoeff * (targetGain[3]       - smGain[3]);
                        smWallDelayL[3] += smoothCoeff * (targetWallDelayL[3] - smWallDelayL[3]);
                        smWallDelayR[3] += smoothCoeff * (targetWallDelayR[3] - smWallDelayR[3]);
                        for (size_t e = 0; e < 6; ++e)
                            smStandEr[3][e] += smoothCoeff * (targetStandEr[3][e] - smStandEr[3][e]);
                    }

                    const float g           = mv3 ? (smGain[3] * 0.86f * smDirWeight[3]) : stG[3];
                    const float farDirW     = stDirW[3];
                    const float farAmbW     = stAmbW[3];
                    const float farAirCoeff = stAirC[3];
                    const float latScale    = stLatScale[3];

                    float dirMonoR;
                    if (! mv3 && doPhaseSafe)
                        dirMonoR = 0.35f * readTapHermite (erBufL, wp, stDelTap[3]) + 0.65f * readTapHermite (erBufR, wp, stDelTap[3]);
                    else
                    {
                        const float modR = doPhaseSafe ? 0.0f : (AnalogDspFast::fastSin (lfoPhaseR) * modDepthSamps);
                        const float dFarR = smDelay[3] + modR;
                        dirMonoR = 0.35f * readFracPtr (erBufL, dFarR) + 0.65f * readFracPtr (erBufR, dFarR);
                    }
                    farAirLpR = dirMonoR * (1.0f - farAirCoeff) + farAirLpR * farAirCoeff;
                    dirMonoR = farAirLpR;

                    float latR, erSide3, erVert3, erBack3;
                    if (! mv3)
                    {
                        latR = (readTap (erBufR, wp, stWallRTap[3]) * smWallGainR[3]
                              + readTap (erBufL, wp, stWallLTap[3]) * smWallGainL[3] * 0.55f) * latScale;
                        const auto& t3 = stStandErTap[3];
                        erSide3 = (readTap (erBufR, wp, t3[1]) * 0.44f + readTap (erBufL, wp, t3[0]) * 0.26f) * sideErGain;
                        erVert3 = readTap (erBufR, wp, t3[2]) * 0.26f * floorErGain + readTap (erBufL, wp, t3[3]) * 0.22f;
                        erBack3 = readTap (erBufR, wp, t3[5]) * 0.22f + readTap (erBufL, wp, t3[4]) * 0.14f;
                    }
                    else
                    {
                        latR = (readFracFast (erBufR, wp, smWallDelayR[3]) * smWallGainR[3]
                              + readFracFast (erBufL, wp, smWallDelayL[3]) * smWallGainL[3] * 0.55f) * latScale;
                        const auto& e3 = smStandEr[3];
                        erSide3 = (readFracFast (erBufR, wp, e3[1]) * 0.44f + readFracFast (erBufL, wp, e3[0]) * 0.26f) * sideErGain;
                        erVert3 = readFracFast (erBufR, wp, e3[2]) * 0.26f * floorErGain + readFracFast (erBufL, wp, e3[3]) * 0.22f;
                        erBack3 = readFracFast (erBufR, wp, e3[5]) * 0.22f + readFracFast (erBufL, wp, e3[4]) * 0.14f;
                    }
                    const float rawEr3 = (erSide3 + erVert3 + erBack3) * wallRef + er2R;
                    standErLpR[3] = rawEr3 * oneMinusErDamp + standErLpR[3] * erDampCoeff;

                    const float rR = latR + (standErLpR[3] * 0.76f + fdnFarR * 0.98f) * farAmbW;
                    float capsuleR = dirMonoR * farDirW + rR;

                    if (doPhaseSafe)
                        capsuleR = farRDecor2.processSample (farRDecor.processSample (deccaPhaseHpf.processSample (1, capsuleR)));
                    if (doMic4Eq)
                    {
                        mic4Buf[k]   = capsuleR;
                        mic4PanLG[k] = smPanL[3] * g;
                        mic4PanRG[k] = smPanR[3] * g;
                    }
                    else
                    {
                        aL += capsuleR * smPanL[3] * g;
                        aR += capsuleR * smPanR[3] * g;
                    }
                }

                mainBufL[k] = mL;
                mainBufR[k] = mR;
                ambBufL[k]  = aL;
                ambBufR[k]  = aR;

                erWritePos = (wp + 1) & erMask;
            }

            if (anyAmbMicActive)
            {
                // EQ independiente 1x por microfono ambiental (Mic 2 estereo, Mic 3/4 mono -> ~0.15% CPU solo si ON!)
                if (doMic2Eq)
                {
                    mic2Eq.processStereoBlock (mic2BufL, mic2BufR, chunk);
                    for (int k = 0; k < chunk; ++k)
                    {
                        ambBufL[k] += mic2BufL[k];
                        ambBufR[k] += mic2BufR[k];
                    }
                }
                if (doMic3Eq)
                {
                    mic3Eq.processMonoBlock (mic3Buf, chunk);
                    for (int k = 0; k < chunk; ++k)
                    {
                        const float c = mic3Buf[k];
                        ambBufL[k] += c * mic3PanLG[k];
                        ambBufR[k] += c * mic3PanRG[k];
                    }
                }
                if (doMic4Eq)
                {
                    mic4Eq.processMonoBlock (mic4Buf, chunk);
                    for (int k = 0; k < chunk; ++k)
                    {
                        const float c = mic4Buf[k];
                        ambBufL[k] += c * mic4PanLG[k];
                        ambBufR[k] += c * mic4PanRG[k];
                    }
                }

                for (int k = 0; k < chunk; ++k)
                {
                    const float absL = std::abs (ambBufL[k]);
                    const float absR = std::abs (ambBufR[k]);
                    ambTransFastL = transFastCoeff * absL + oneMinusTransF * ambTransFastL;
                    ambTransSlowL = transSlowCoeff * absL + oneMinusTransS * ambTransSlowL;
                    ambTransFastR = transFastCoeff * absR + oneMinusTransF * ambTransFastR;
                    ambTransSlowR = transSlowCoeff * absR + oneMinusTransS * ambTransSlowR;

                    ambBufL[k] /= (1.0f + std::max (0.0f, ambTransFastL - ambTransSlowL) * 1.45f);
                    ambBufR[k] /= (1.0f + std::max (0.0f, ambTransFastR - ambTransSlowR) * 1.45f);
                }

                // STAGE ATTACK: fade-in real sobre Mics 2-4 llegando a 1.000 neutro exacto (0.0 dB perdida!)
                if (roomAtk > 0.002f)
                {
                    float lFast = atkFastEnv, lSlow = atkSlowEnv;
                    float lPos  = atkFadePos, lGain = atkSmGain;
                    bool  lArm  = atkArmed;

                    const float lFAtk = atkFastCoeff, lFRel = atkFastRelCoeff;
                    const float lSAtk = atkSlowCoeff, lSRel = atkSlowRelCoeff;
                    const float lDipC = atkDipSmCoeff, lInc = atkRampInc, lMin = atkMinGain;

                    for (int k = 0; k < chunk; ++k)
                    {
                        const float x = dryRefBuf[k];
                        lFast += ((x > lFast) ? lFAtk : lFRel) * (x - lFast);
                        lSlow += ((x > lSlow) ? lSAtk : lSRel) * (x - lSlow);

                        if (lArm)
                        {
                            if (lFast > 0.012f && lFast > lSlow * 1.55f + 0.008f)
                            {
                                lPos = 0.0f;
                                lArm = false;
                            }
                        }
                        else if (lFast <= lSlow * 1.12f + 0.004f)
                        {
                            lArm = true;
                        }

                        if (lPos < 1.0f)
                            lPos = std::min (1.0f, lPos + lInc);

                        const float curve   = lPos * lPos * (3.0f - 2.0f * lPos);
                        const float targetG = lMin + (1.0f - lMin) * curve;
                        lGain = (targetG < lGain) ? (lGain + lDipC * (targetG - lGain)) : targetG;

                        ambBufL[k] *= lGain;
                        ambBufR[k] *= lGain;
                    }

                    atkFastEnv = lFast; atkSlowEnv = lSlow;
                    atkFadePos = lPos;  atkSmGain  = lGain;
                    atkArmed   = lArm;
                }
                else
                {
                    atkFadePos = 1.0f;
                    atkSmGain  = 1.0f;
                    atkArmed   = true;
                }

                roomWetCleaner.processStereoBlock (ambBufL, ambBufR, dryRefBuf, chunk);

                ambMicVoice.processStereoBlock      (ambBufL, ambBufR, chunk);
                roomSubHpf.processStereoBlock       (ambBufL, ambBufR, chunk);
                roomBoomDip.processStereoBlock      (ambBufL, ambBufR, chunk);
                roomLowShelf.processStereoBlock     (ambBufL, ambBufR, chunk);
                roomMidPeak.processStereoBlock      (ambBufL, ambBufR, chunk);
                roomHighShelf.processStereoBlock    (ambBufL, ambBufR, chunk);
                roomAirTailShelf.processStereoBlock (ambBufL, ambBufR, chunk);

                if (doDeMud)
                {
                    deMudHpf.processStereoBlock (ambBufL, ambBufR, chunk);
                    deMudDip.processStereoBlock (ambBufL, ambBufR, chunk);
                }

                if (doParCrush)
                    roomAmbComp.processStereoBlock (ambBufL, ambBufR, chunk, cfg.roomParallelAmt, dummyGr);
            }

            // Compresion paralela dedicada exclusivamente a 1:STAGE CLOSE (PAR ROUTE = Close Mic)
            if (doMainParCrush)
                mainParComp.processStereoBlock (mainBufL, mainBufR, chunk, cfg.roomParallelAmt, dummyGr);

            if (anyAmbMicActive)
            {
                if (captureMainTap)
                {
                    for (int k = 0; k < chunk; ++k)
                    {
                        const float scale = normBuf[k];
                        mainTapL[offset + k] = mainBufL[k] * scale;
                        mainTapR[offset + k] = mainBufR[k] * scale;
                        left[offset + k]     = (mainBufL[k] + ambBufL[k]) * scale;
                        right[offset + k]    = (mainBufR[k] + ambBufR[k]) * scale;
                    }
                }
                else
                {
                    for (int k = 0; k < chunk; ++k)
                    {
                        const float scale = normBuf[k];
                        left[offset + k]  = (mainBufL[k] + ambBufL[k]) * scale;
                        right[offset + k] = (mainBufR[k] + ambBufR[k]) * scale;
                    }
                }
            }
            else
            {
                if (captureMainTap)
                {
                    for (int k = 0; k < chunk; ++k)
                    {
                        const float scale = normBuf[k];
                        const float oL = mainBufL[k] * scale;
                        const float oR = mainBufR[k] * scale;
                        mainTapL[offset + k] = oL;
                        mainTapR[offset + k] = oR;
                        left[offset + k]     = oL;
                        right[offset + k]    = oR;
                    }
                }
                else
                {
                    for (int k = 0; k < chunk; ++k)
                    {
                        const float scale = normBuf[k];
                        left[offset + k]  = mainBufL[k] * scale;
                        right[offset + k] = mainBufR[k] * scale;
                    }
                }
            }
        }
    }

    void processChamber (const juce::AudioBuffer<float>& feedBuffer,
                         juce::AudioBuffer<float>& outputBuffer,
                         juce::AudioBuffer<float>& scratchBuffer,
                         bool enabled, int chamberIdx, float sendMix,
                         float decayNorm, float preDelayMs, float stereoWidth,
                         bool chamberParallelCrush, float parallelAmt)
    {
        if (! enabled || sendMix <= 0.001f || feedBuffer.getNumChannels() < 2 || outputBuffer.getNumChannels() < 2)
        {
            if (wasChamberActive)
            {
                resetChamberScalarStates();
                chErClearCursor = 0;
                preDelay.beginProgressiveClear();
                chamberDiffuser.beginProgressiveClear();
                chamberFdn.beginProgressiveClear();
                wasChamberActive = false;
            }
            stepChamberProgressiveClear (2048);
            return;
        }

        if (! wasChamberActive)
        {
            ensureChamberCleared();
            wasChamberActive = true;
        }

        const int numSamples = outputBuffer.getNumSamples();
        if (scratchBuffer.getNumChannels() < 2 || scratchBuffer.getNumSamples() < numSamples)
            scratchBuffer.setSize (2, numSamples, false, false, true);

        scratchBuffer.copyFrom (0, 0, feedBuffer, 0, 0, numSamples);
        scratchBuffer.copyFrom (1, 0, feedBuffer, 1, 0, numSamples);

        const float targetDelaySamples = std::clamp (preDelayMs * 0.001f * static_cast<float> (sr),
                                                     0.0f, preDelay.getMaxDelaySamples());
        if (! preDelayInitialized)
        {
            smPreDelaySamples = targetDelaySamples;
            preDelayInitialized = true;
        }

        const bool preMoving = std::abs (targetDelaySamples - smPreDelaySamples) > 0.05f;
        if (! preMoving)
            smPreDelaySamples = targetDelaySamples;

        preDelay.processBlock (scratchBuffer.getWritePointer (0),
                               scratchBuffer.getWritePointer (1),
                               numSamples, targetDelaySamples, smPreDelaySamples,
                               smoothCoeff, preMoving);

        if (chamberIdx == 4 && customIRLoaded.load (std::memory_order_acquire) && customConvolver != nullptr)
        {
            juce::dsp::AudioBlock<float> block (scratchBuffer.getArrayOfWritePointers(), 2, static_cast<size_t> (numSamples));
            juce::dsp::ProcessContextReplacing<float> ctx (block);
            customConvolver->process (ctx);
        }
        else
        {
            const int cIdx = (chamberIdx == 4) ? 1 : std::clamp (chamberIdx, 0, 3);

            if (cIdx != lastChamberIdx)
            {
                if (cIdx == 0)
                {
                    chamberInHpf.setHighPass (300.0f, 0.72f);
                    chamberInLpf.setLowPass  (11500.0f, 0.72f);
                    chamberVoicePeak.setPeak (4200.0f, 3.8f, 0.90f);
                }
                else if (cIdx == 1)
                {
                    chamberInHpf.setHighPass (140.0f, 0.72f);
                    chamberInLpf.setLowPass  (8200.0f, 0.78f);
                    chamberVoicePeak.setPeak (1650.0f, 2.2f, 0.85f);
                }
                else if (cIdx == 2)
                {
                    chamberInHpf.setHighPass (85.0f, 0.70f);
                    chamberInLpf.setLowPass  (4800.0f, 0.84f);
                    chamberVoicePeak.setPeak (580.0f, 2.4f, 0.80f);
                }
                else
                {
                    chamberInHpf.setHighPass (185.0f, 0.72f);
                    chamberInLpf.setLowPass  (10800.0f, 0.74f);
                    chamberVoicePeak.setPeak (2800.0f, 2.0f, 0.90f);
                }
                lastChamberIdx = cIdx;
            }

            static constexpr std::array<std::array<float, 8>, 4> chamberDelays {{
                { 18.7f, 24.1f, 30.7f, 37.9f, 45.7f, 54.1f, 63.3f, 73.1f },
                { 31.7f, 39.3f, 48.1f, 58.7f, 68.3f, 79.7f, 92.9f, 107.3f },
                { 39.1f, 48.7f, 59.9f, 72.3f, 85.9f, 100.3f, 115.7f, 132.1f },
                { 26.3f, 33.7f, 41.9f, 49.9f, 60.7f, 72.7f, 85.3f, 99.1f }
            }};

            static constexpr std::array<std::array<float, 4>, 4> chErMsL {{
                {  9.7f, 15.3f, 21.1f, 28.9f },
                { 14.3f, 21.7f, 31.1f, 41.9f },
                { 19.3f, 29.1f, 41.7f, 54.3f },
                { 12.1f, 24.7f, 33.9f, 47.3f }
            }};
            static constexpr std::array<std::array<float, 4>, 4> chErMsR {{
                { 11.3f, 17.9f, 24.7f, 32.3f },
                { 16.9f, 24.5f, 34.7f, 44.3f },
                { 22.7f, 33.5f, 46.1f, 58.7f },
                { 15.7f, 28.3f, 39.1f, 52.9f }
            }};

            static constexpr std::array<float, 4> naturalRt60  { 1.9f,  3.8f,  5.6f,  3.4f };
            static constexpr std::array<float, 4> chamberDamp  { 0.16f, 0.32f, 0.56f, 0.24f };
            static constexpr std::array<float, 4> chamberLfCut { 280.0f, 150.0f, 90.0f, 185.0f };
            static constexpr std::array<float, 4> chamberDiff  { 0.50f, 0.60f, 0.58f, 0.67f };
            static constexpr std::array<float, 4> chamberMod   { 0.32f, 0.52f, 0.45f, 1.15f };

            const size_t idx = static_cast<size_t> (cIdx);

            if (cIdx != lastChamberFdnIdx || std::abs (decayNorm - lastChamberFdnDecay) > 0.003f)
            {
                chamberFdn.setProfile (chamberDelays[idx], naturalRt60[idx] * decayNorm,
                                       chamberDamp[idx], chamberMod[idx], chamberLfCut[idx]);
                lastChamberFdnIdx   = cIdx;
                lastChamberFdnDecay = decayNorm;
            }

            const float fs = static_cast<float> (sr);
            const std::array<float, 4> tapL {
                chErMsL[idx][0] * 0.001f * fs, chErMsL[idx][1] * 0.001f * fs,
                chErMsL[idx][2] * 0.001f * fs, chErMsL[idx][3] * 0.001f * fs
            };
            const std::array<float, 4> tapR {
                chErMsR[idx][0] * 0.001f * fs, chErMsR[idx][1] * 0.001f * fs,
                chErMsR[idx][2] * 0.001f * fs, chErMsR[idx][3] * 0.001f * fs
            };

            auto* chL = scratchBuffer.getWritePointer (0);
            auto* chR = scratchBuffer.getWritePointer (1);
            const float diffAmt = chamberDiff[idx];

            struct ChTap { size_t dInt = 0; float frac = 0.0f; };
            const float maxChD = static_cast<float> (chErBufSize - 4);
            auto mkChTap = [maxChD] (float dS) noexcept -> ChTap
            {
                const float d = std::clamp (dS, 0.0f, maxChD);
                const auto di = static_cast<size_t> (d);
                return { di, d - static_cast<float> (di) };
            };
            const std::array<ChTap, 4> cTapL { mkChTap (tapL[0]), mkChTap (tapL[1]), mkChTap (tapL[2]), mkChTap (tapL[3]) };
            const std::array<ChTap, 4> cTapR { mkChTap (tapR[0]), mkChTap (tapR[1]), mkChTap (tapR[2]), mkChTap (tapR[3]) };
            const float* chErPtr = chErBuf.data();
            const size_t lChMask = chErMask;
            auto rdChTap = [chErPtr, lChMask] (size_t wp, ChTap t) noexcept -> float
            {
                const size_t i0 = (wp - t.dInt) & lChMask;
                const size_t i1 = (i0 - 1) & lChMask;
                return chErPtr[i0] + t.frac * (chErPtr[i1] - chErPtr[i0]);
            };

            constexpr int kChChunk = 64;
            alignas(16) float cInL[kChChunk], cInR[kChChunk], cOutL[kChChunk], cOutR[kChChunk];
            alignas(16) float cErL[kChChunk], cErR[kChChunk];

            size_t wp = chErWritePos;
            for (int off = 0; off < numSamples; off += kChChunk)
            {
                const int n = std::min (kChChunk, numSamples - off);
                for (int k = 0; k < n; ++k)
                {
                    const int i = off + k;
                    float spkMono = 0.5f * (chL[i] + chR[i]);
                    spkMono = chamberVoicePeak.processSample (0, chamberInLpf.processSample (0, chamberInHpf.processSample (0, spkMono)));
                    spkMono = AnalogDspFast::fastTanh (spkMono * 1.12f) * 0.90f;

                    chErBuf[wp] = spkMono;

                    const float erChL = rdChTap (wp, cTapL[0]) * 0.36f - rdChTap (wp, cTapL[1]) * 0.28f
                                      + rdChTap (wp, cTapL[2]) * 0.22f - rdChTap (wp, cTapL[3]) * 0.16f;
                    const float erChR = rdChTap (wp, cTapR[0]) * 0.36f + rdChTap (wp, cTapR[1]) * 0.28f
                                      - rdChTap (wp, cTapR[2]) * 0.22f + rdChTap (wp, cTapR[3]) * 0.16f;

                    cErL[k] = erChL;
                    cErR[k] = erChR;
                    cInL[k] = spkMono * 0.65f + erChL * 0.72f;
                    cInR[k] = spkMono * 0.65f + erChR * 0.72f;

                    wp = (wp + 1) & lChMask;
                }

                chamberDiffuser.processStereoBlock (cInL, cInR, n, diffAmt);
                chamberFdn.processBlock (cInL, cInR, cOutL, cOutR, n);

                for (int k = 0; k < n; ++k)
                {
                    chL[off + k] = cOutL[k] + cErL[k] * 0.24f;
                    chR[off + k] = cOutR[k] + cErR[k] * 0.24f;
                }
            }
            chErWritePos = wp;
        }

        auto* sL = scratchBuffer.getWritePointer (0);
        auto* sR = scratchBuffer.getWritePointer (1);
        auto* mL = outputBuffer.getWritePointer (0);
        auto* mR = outputBuffer.getWritePointer (1);
        float dummyGr = 0.0f;

        chamberSubHpf.processStereoBlock  (sL, sR, numSamples);
        chamberBoomDip.processStereoBlock (sL, sR, numSamples);

        if (chamberParallelCrush && parallelAmt > 0.001f)
            chamberAmbComp.processStereoBlock (sL, sR, numSamples, parallelAmt, dummyGr);

        const float midGain  = 0.5f * sendMix;
        const float sideGain = 0.5f * stereoWidth * sendMix;
        for (int i = 0; i < numSamples; ++i)
        {
            const float cL = sL[i];
            const float cR = sR[i];
            const float mid  = (cL + cR) * midGain;
            const float side = (cL - cR) * sideGain;
            mL[i] += mid + side;
            mR[i] += mid - side;
        }
    }

private:
    void resetRoomScalarStates() noexcept
    {
        erWritePos = 0;
        smoothInitialized = false;
        smSumNorm = 1.0f;
        pairDecorL.reset(); pairDecorL2.reset(); pairDecorR.reset(); pairDecorR2.reset();
        farLDecor.reset(); farLDecor2.reset(); farRDecor.reset(); farRDecor2.reset();
        ambMicVoice.reset();
        mic2Eq.reset(); mic3Eq.reset(); mic4Eq.reset();
        roomAmbComp.reset();
        mainParComp.reset();
        roomWetCleaner.reset();
        midPhaseHpf.reset(); airPhaseHpf.reset(); deccaPhaseHpf.reset();
        mainProxShelf.reset();
        roomLowShelf.reset(); roomMidPeak.reset(); roomHighShelf.reset(); roomAirTailShelf.reset();
        roomBoomDip.reset(); roomSubHpf.reset();
        deMudHpf.reset(); deMudDip.reset();
        mainAirLpL = mainAirLpR = 0.0f;
        airLpL = airLpR = 0.0f;
        farAirLpL = farAirLpR = 0.0f;
        standErLpL.fill (0.0f);
        standErLpR.fill (0.0f);
        er2DampLpL = er2DampLpR = 0.0f;
        ambTransFastL = ambTransFastR = 0.0f;
        ambTransSlowL = ambTransSlowR = 0.0f;
        atkFastEnv = atkSlowEnv = 0.0f; atkFadePos = 1.0f; atkSmGain = 1.0f; atkArmed = true;
    }

    void resetChamberScalarStates() noexcept
    {
        chErWritePos = 0;
        preDelayInitialized = false;
        smPreDelaySamples = 0.0f;
        chamberAmbComp.reset();
        chamberInHpf.reset(); chamberInLpf.reset(); chamberVoicePeak.reset();
        chamberBoomDip.reset(); chamberSubHpf.reset();
        if (customConvolver != nullptr) customConvolver->reset();
    }

    void stepRoomProgressiveClear (size_t budgetFloats) noexcept
    {
        if (erClearCursor < erStorage.size())
        {
            const size_t n = std::min (budgetFloats, erStorage.size() - erClearCursor);
            std::memset (erStorage.data() + erClearCursor, 0, n * sizeof (float));
            erClearCursor += n;
            return;
        }
        roomDiffuser.stepProgressiveClear (budgetFloats);
        roomFdn.stepProgressiveClear (budgetFloats);
    }

    void ensureRoomCleared() noexcept
    {
        if (erClearCursor < erStorage.size())
        {
            std::memset (erStorage.data() + erClearCursor, 0, (erStorage.size() - erClearCursor) * sizeof (float));
            erClearCursor = erStorage.size();
        }
        roomDiffuser.ensureCleared();
        roomFdn.ensureCleared();
    }

    void stepChamberProgressiveClear (size_t budgetFloats) noexcept
    {
        if (chErClearCursor < chErBuf.size())
        {
            const size_t n = std::min (budgetFloats, chErBuf.size() - chErClearCursor);
            std::memset (chErBuf.data() + chErClearCursor, 0, n * sizeof (float));
            chErClearCursor += n;
            return;
        }
        preDelay.stepProgressiveClear (budgetFloats);
        chamberDiffuser.stepProgressiveClear (budgetFloats);
        chamberFdn.stepProgressiveClear (budgetFloats);
    }

    void ensureChamberCleared() noexcept
    {
        if (chErClearCursor < chErBuf.size())
        {
            std::memset (chErBuf.data() + chErClearCursor, 0, (chErBuf.size() - chErClearCursor) * sizeof (float));
            chErClearCursor = chErBuf.size();
        }
        preDelay.ensureCleared();
        chamberDiffuser.ensureCleared();
        chamberFdn.ensureCleared();
    }

    inline float readFracPtr (const float* buf, float delaySamples) const noexcept
    {
        const float d = std::clamp (delaySamples, 0.0f, static_cast<float> (erBufSize > 74 ? (erBufSize - 70) : 4));
        if (d < 1.0f)
        {
            const size_t idx0 = erWritePos & erMask;
            const size_t idx1 = (idx0 - 1) & erMask;
            return buf[idx0] + d * (buf[idx1] - buf[idx0]);
        }
        const auto dInt = static_cast<size_t> (d);
        const float t = d - static_cast<float> (dInt);
        const size_t idx0  = (erWritePos - dInt) & erMask;
        const size_t idxM1 = (idx0 + 1) & erMask;
        const size_t idx1  = (idx0 - 1) & erMask;
        const size_t idx2  = (idx1 - 1) & erMask;
        const float ym1 = buf[idxM1], y0 = buf[idx0], y1 = buf[idx1], y2 = buf[idx2];
        const float c1 = 0.5f * (y1 - ym1);
        const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
        const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
        return ((c3 * t + c2) * t + c1) * t + y0;
    }

    inline float readChEr (float delaySamples) const noexcept
    {
        const float d = std::clamp (delaySamples, 0.0f, static_cast<float> (chErBufSize - 4));
        const auto dInt = static_cast<size_t> (d);
        const float frac = d - static_cast<float> (dInt);
        const size_t idx0 = (chErWritePos - dInt) & chErMask;
        const size_t idx1 = (idx0 - 1) & chErMask;
        return chErBuf[idx0] + frac * (chErBuf[idx1] - chErBuf[idx0]);
    }

    double sr = 44100.0;
    float srScale44k = 1.0f;
    size_t erBufSize = 32768, erMask = 32767, erWritePos = 0, erClearCursor = 0;
    std::vector<float> erStorage;

    size_t chErBufSize = 4096, chErMask = 4095, chErWritePos = 0, chErClearCursor = 0;
    std::vector<float> chErBuf;

    float mainAirLpL = 0.0f, mainAirLpR = 0.0f;
    float airLpL = 0.0f, airLpR = 0.0f;
    float farAirLpL = 0.0f, farAirLpR = 0.0f;
    std::array<float, 4> standErLpL {}, standErLpR {};
    float er2DampLpL = 0.0f, er2DampLpR = 0.0f;

    float transFastCoeff = 0.01f, transSlowCoeff = 0.001f;
    float ambTransFastL = 0.0f, ambTransFastR = 0.0f;
    float ambTransSlowL = 0.0f, ambTransSlowR = 0.0f;
    float atkFastCoeff = 0.008f, atkFastRelCoeff = 0.001f;
    float atkSlowCoeff = 0.0007f, atkSlowRelCoeff = 0.00015f, atkDipSmCoeff = 0.007f;
    float atkFastEnv = 0.0f, atkSlowEnv = 0.0f;
    float atkFadePos = 1.0f, atkSmGain = 1.0f;
    bool  atkArmed   = true;

    float smLowDb = 0.0f, smMidDb = 0.0f, smHighDb = 0.0f;
    float smSumNorm = 1.0f;
    float smPreDelaySamples = 0.0f;
    bool preDelayInitialized = false;
    bool wasRoomActive = false;
    bool wasChamberActive = false;

    float lastProxDb = -99.0f;
    float lastAirTail = -1.0f;
    int lastRoomProfileIdx = -1;
    int lastRoomProfileWalls = -1;
    float lastRoomProfileAir = -1.0f;
    int lastChamberIdx = -1;
    int lastChamberFdnIdx = -1;
    float lastChamberFdnDecay = -1.0f;
    int lastPhaseSrcIdx = -1;

    float lfoPhaseL = 0.0f, lfoPhaseR = 1.5707963f;

    float smoothCoeff = 0.001f;
    bool smoothInitialized = false;
    std::array<float, 4> smDelay {}, smPanL {}, smPanR {}, smGain {}, smMicY {};
    std::array<float, 4> smDirWeight {}, smAmbWeight {};
    std::array<float, 4> smWallDelayL {}, smWallDelayR {}, smWallGainL {}, smWallGainR {};
    std::array<std::array<float, 6>, 4> smStandEr {};
    std::array<float, 8> smEr2Samples {};

    FirstOrderAllPass pairDecorL, pairDecorL2, pairDecorR, pairDecorR2;
    FirstOrderAllPass farLDecor, farLDecor2, farRDecor, farRDecor2;
    StereoAllPassDiffuserN<4> roomDiffuser;
    StereoAllPassDiffuserN<2> chamberDiffuser;
    WetDynamicCleaner roomWetCleaner;
    StereoBiquad ambMicVoice;
    ChannelConsoleEq1x mic2Eq, mic3Eq, mic4Eq;
    StereoBiquad midPhaseHpf, airPhaseHpf, deccaPhaseHpf, mainProxShelf;
    StereoBiquad roomLowShelf, roomMidPeak, roomHighShelf, roomAirTailShelf;
    StereoBiquad roomBoomDip, roomSubHpf, deMudHpf, deMudDip;
    StereoBiquad chamberInHpf, chamberInLpf, chamberVoicePeak;
    StereoBiquad chamberBoomDip, chamberSubHpf;
    HadamardFDN roomFdn, chamberFdn;
    VintageCompressor roomAmbComp, mainParComp, chamberAmbComp;

    TightStereoDelay preDelay;
    juce::dsp::ProcessSpec convolverSpec { 44100.0, 512u, 2u };
    std::unique_ptr<juce::dsp::Convolution> customConvolver;
    std::atomic<bool> customIRLoaded { false };
    juce::String loadedIRName { "No IR Loaded" };
};
