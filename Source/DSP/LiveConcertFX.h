#pragma once
#include "AnalogModules.h"
#include <array>
#include <vector>
#include <cmath>
#include <cstring>
#include <algorithm>

//==============================================================================
// LiveConcertFX v2.0 (Pro CPU / RAM):
// - Buffers ajustados al milimetro: Slap 340 ms (128 KB) + Throw 1.36 s (512 KB)
//   = 640 KB totales @ 48 kHz (vs 2.0 MB en v1.0, ahorra 1.36 MB por instancia)
// - Almacenamiento contiguo L1/L2 friendly + limpieza progresiva en bypass (0 picos)
// - Ejecuta SOLO Slap o SOLO Throw cuando el modo lo permite + fast-path smoothing
//==============================================================================
class LiveConcertFX
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        const float fs = static_cast<float> (sr);

        // Slap max ~320 ms (160 ms + 11.5 ms + extraPreDelay) -> 16384 muestras @ 48 kHz (128 KB estereo)
        const size_t slapNeed = std::max<size_t> (256, static_cast<size_t> (sr * 0.34) + 32);
        slapBufSize = 1;
        while (slapBufSize < slapNeed) slapBufSize <<= 1;
        slapMask = slapBufSize - 1;
        slapStorage.assign (slapBufSize * 2, 0.0f);
        slapClearCursor = slapStorage.size();

        // Throw max ~850 ms (690 ms + extraPreDelay) -> 65536 muestras @ 48 kHz (512 KB estereo)
        const size_t throwNeed = std::max<size_t> (512, static_cast<size_t> (sr * 1.05) + 32);
        throwBufSize = 1;
        while (throwBufSize < throwNeed) throwBufSize <<= 1;
        throwMask = throwBufSize - 1;
        throwStorage.assign (throwBufSize * 2, 0.0f);
        throwClearCursor = throwStorage.size();

        slapHp.prepare (sr);
        slapLp.prepare (sr);
        throwHp.prepare (sr);
        throwLp.prepare (sr);
        sibBp.prepare (sr);
        sibBp.setBandPass (6800.0f, 1.35f);

        smoothCoeff  = 1.0f - std::exp (-1.0f / (0.025f * fs));
        duckAtkCoeff = 1.0f - std::exp (-1.0f / (0.004f * fs));
        duckRelCoeff = 1.0f - std::exp (-1.0f / (0.140f * fs));
        sibAtkCoeff  = 1.0f - std::exp (-1.0f / (0.0018f * fs));
        sibRelCoeff  = 1.0f - std::exp (-1.0f / (0.0320f * fs));
        lfoInc = juce::MathConstants<float>::twoPi * 0.42f / fs;

        lastToneIdx = -1;
        wasEnabled = false;
        reset();
    }

    void reset()
    {
        std::fill (slapStorage.begin(), slapStorage.end(), 0.0f);
        std::fill (throwStorage.begin(), throwStorage.end(), 0.0f);
        slapClearCursor  = slapStorage.size();
        throwClearCursor = throwStorage.size();
        resetScalarStates();
    }

    void updateTone (int toneIdx)
    {
        const int t = std::clamp (toneIdx, 0, 2);
        if (t == lastToneIdx) return;
        lastToneIdx = t;

        if (t == 0) // Tape / Warm
        {
            slapHp.setHighPass  (220.0f, 0.7071f);
            slapLp.setLowPass   (3900.0f, 0.75f);
            throwHp.setHighPass (260.0f, 0.7071f);
            throwLp.setLowPass  (3200.0f, 0.78f);
        }
        else if (t == 1) // PA Horn (Rock Live)
        {
            slapHp.setHighPass  (360.0f, 0.72f);
            slapLp.setLowPass   (5600.0f, 0.75f);
            throwHp.setHighPass (420.0f, 0.72f);
            throwLp.setLowPass  (4600.0f, 0.78f);
        }
        else // Bright Air (Arena — suave en sibilancias, abierto en aire)
        {
            slapHp.setHighPass  (195.0f, 0.7071f);
            slapLp.setLowPass   (7800.0f, 0.74f);
            throwHp.setHighPass (260.0f, 0.7071f);
            throwLp.setLowPass  (6400.0f, 0.76f);
        }
    }

    // Procesamiento paralelo: lee senal limpia de feedBuffer y suma solo el wet en outputBuffer
    // modeIdx: 0 = Vocal Slap, 1 = Arena Throw, 2 = Slap + Throw
    void processParallel (const juce::AudioBuffer<float>& feedBuffer,
                          juce::AudioBuffer<float>& outputBuffer,
                          bool enabled, int modeIdx, int toneIdx,
                          float slapMs, float fxMix,
                          float feedback = 0.34f, float duckAmt = 0.55f,
                          float extraPreDelayMs = 0.0f) noexcept
    {
        if (! enabled || fxMix <= 0.001f || feedBuffer.getNumChannels() < 2 || outputBuffer.getNumChannels() < 2)
        {
            if (wasEnabled)
            {
                resetScalarStates();
                slapClearCursor  = 0;
                throwClearCursor = 0;
                wasEnabled = false;
            }
            stepProgressiveClear (2048);
            return;
        }

        if (! wasEnabled)
        {
            ensureCleared();
            wasEnabled = true;
        }

        updateTone (toneIdx);

        const float fs = static_cast<float> (sr);
        const float extraMs = std::max (0.0f, extraPreDelayMs);
        const float maxSlapSamps  = static_cast<float> (slapBufSize - 32);
        const float maxThrowSamps = static_cast<float> (throwBufSize - 32);

        const float targetSlapL  = std::clamp ((slapMs + extraMs) * 0.001f * fs, 16.0f, maxSlapSamps);
        const float targetSlapR  = std::clamp ((slapMs + 11.5f + extraMs) * 0.001f * fs, 16.0f, maxSlapSamps);
        const float throwMsL     = std::clamp (slapMs * 3.2f,  135.0f, 620.0f) + extraMs;
        const float throwMsR     = std::clamp (slapMs * 3.65f, 155.0f, 690.0f) + extraMs;
        const float targetThrowL = std::clamp (throwMsL * 0.001f * fs, 32.0f, maxThrowSamps);
        const float targetThrowR = std::clamp (throwMsR * 0.001f * fs, 32.0f, maxThrowSamps);

        const float targetMix = std::clamp (fxMix, 0.0f, 1.0f);
        const float fb = std::clamp (feedback, 0.0f, 0.72f);
        const float modDepthSamps = (toneIdx == 2 ? 0.00055f : 0.00032f) * fs;

        if (! smInitialized)
        {
            smSlapL  = targetSlapL;  smSlapR  = targetSlapR;
            smThrowL = targetThrowL; smThrowR = targetThrowR;
            smMix    = targetMix;
            smInitialized = true;
        }

        const bool needsSmooth = (std::abs (targetSlapL  - smSlapL)  > 0.05f)
                              || (std::abs (targetSlapR  - smSlapR)  > 0.05f)
                              || (std::abs (targetThrowL - smThrowL) > 0.05f)
                              || (std::abs (targetThrowR - smThrowR) > 0.05f)
                              || (std::abs (targetMix    - smMix)    > 1.0e-4f);
        if (! needsSmooth)
        {
            smSlapL  = targetSlapL;  smSlapR  = targetSlapR;
            smThrowL = targetThrowL; smThrowR = targetThrowR;
            smMix    = targetMix;
        }

        const int numSamples = std::min (feedBuffer.getNumSamples(), outputBuffer.getNumSamples());
        const auto* feedL = feedBuffer.getReadPointer (0);
        const auto* feedR = feedBuffer.getReadPointer (1);
        auto* outL = outputBuffer.getWritePointer (0);
        auto* outR = outputBuffer.getWritePointer (1);
        constexpr float twoPi = juce::MathConstants<float>::twoPi;

        const bool doSlap  = (modeIdx != 1);
        const bool doThrow = (modeIdx != 0);
        const float slapWeight  = (modeIdx == 0) ? 1.00f : ((modeIdx == 1) ? 0.0f  : 0.78f);
        const float throwWeight = (modeIdx == 0) ? 0.0f  : ((modeIdx == 1) ? 0.92f : 0.72f);
        const float duckScale   = duckAmt * 6.5f;

        float* sBufL = slapStorage.data();
        float* sBufR = sBufL + slapBufSize;
        float* tBufL = throwStorage.data();
        float* tBufR = tBufL + throwBufSize;

        size_t wpSlap  = slapWritePos;
        size_t wpThrow = throwWritePos;
        const size_t lSlapMask  = slapMask;
        const size_t lThrowMask = throwMask;
        float lLfo  = lfoPhase;
        float lDuck = duckEnv;
        float lSib0 = sibEnv[0], lSib1 = sibEnv[1];
        float lRef  = sibRefEnv;
        const float lLfoInc = lfoInc;
        const float lDAtk = duckAtkCoeff, lDRel = duckRelCoeff;
        const float lSAtk = sibAtkCoeff,  lSRel = sibRelCoeff;

        for (int i = 0; i < numSamples; ++i)
        {
            if (needsSmooth)
            {
                smSlapL  += smoothCoeff * (targetSlapL  - smSlapL);
                smSlapR  += smoothCoeff * (targetSlapR  - smSlapR);
                smThrowL += smoothCoeff * (targetThrowL - smThrowL);
                smThrowR += smoothCoeff * (targetThrowR - smThrowR);
                smMix    += smoothCoeff * (targetMix    - smMix);
            }

            lLfo += lLfoInc;
            if (lLfo >= twoPi) lLfo -= twoPi;
            const float mod = AnalogDspFast::fastSin (lLfo) * modDepthSamps;

            float inL = feedL[i];
            float inR = feedR[i];

            // De-esser paralelo suave (~6.8 kHz) en la entrada del Slap/Throw:
            // evita que las "S" vocales reboten y salpiquen en los delays de estadio
            const float rawAbs = 0.5f * (std::abs (inL) + std::abs (inR));
            lRef += ((rawAbs > lRef) ? lSAtk : lSRel) * (rawAbs - lRef);
            const float sibThresh = 0.003f + lRef * 0.14f;
            const float invRef    = 1.0f / (lRef + 0.025f);

            const float sBandL = sibBp.processSample (0, inL);
            const float absSL  = std::abs (sBandL);
            lSib0 += ((absSL > lSib0) ? lSAtk : lSRel) * (absSL - lSib0);
            inL -= sBandL * std::clamp (std::max (0.0f, lSib0 - sibThresh) * invRef * 2.20f, 0.0f, 0.52f);

            const float sBandR = sibBp.processSample (1, inR);
            const float absSR  = std::abs (sBandR);
            lSib1 += ((absSR > lSib1) ? lSAtk : lSRel) * (absSR - lSib1);
            inR -= sBandR * std::clamp (std::max (0.0f, lSib1 - sibThresh) * invRef * 2.20f, 0.0f, 0.52f);

            const float monoIn = 0.5f * (inL + inR);

            float fxL = 0.0f, fxR = 0.0f;

            if (doSlap)
            {
                const float rawSlapL = readRingFrac (sBufL, wpSlap, lSlapMask, slapBufSize, smSlapL + mod);
                const float rawSlapR = readRingFrac (sBufR, wpSlap, lSlapMask, slapBufSize, smSlapR - mod);
                const float filtSlapL = slapLp.processSample (0, slapHp.processSample (0, rawSlapL));
                const float filtSlapR = slapLp.processSample (1, slapHp.processSample (1, rawSlapR));

                sBufL[wpSlap] = AnalogDspFast::fastTanh ((inL + filtSlapR * 0.14f) * 1.05f) * 0.95f;
                sBufR[wpSlap] = AnalogDspFast::fastTanh ((inR + filtSlapL * 0.14f) * 1.05f) * 0.95f;
                wpSlap = (wpSlap + 1) & lSlapMask;

                fxL += filtSlapL * slapWeight;
                fxR += filtSlapR * slapWeight;
            }

            if (doThrow)
            {
                const float absIn = std::abs (monoIn);
                lDuck += ((absIn > lDuck) ? lDAtk : lDRel) * (absIn - lDuck);
                const float duckGain = 1.0f / (1.0f + lDuck * duckScale);

                const float rawThrowL = readRingFrac (tBufL, wpThrow, lThrowMask, throwBufSize, smThrowL - mod * 1.2f);
                const float rawThrowR = readRingFrac (tBufR, wpThrow, lThrowMask, throwBufSize, smThrowR + mod * 1.2f);
                const float filtThrowL = throwLp.processSample (0, throwHp.processSample (0, rawThrowL));
                const float filtThrowR = throwLp.processSample (1, throwHp.processSample (1, rawThrowR));

                tBufL[wpThrow] = AnalogDspFast::fastTanh ((monoIn * 0.85f + filtThrowR * fb) * 1.04f) * 0.96f;
                tBufR[wpThrow] = AnalogDspFast::fastTanh ((monoIn * 0.85f + filtThrowL * fb) * 1.04f) * 0.96f;
                wpThrow = (wpThrow + 1) & lThrowMask;

                const float tw = throwWeight * duckGain;
                fxL += filtThrowL * tw;
                fxR += filtThrowR * tw;
            }

            const float outScale = smMix * 0.65f;
            outL[i] += fxL * outScale;
            outR[i] += fxR * outScale;
        }

        slapWritePos  = wpSlap;
        throwWritePos = wpThrow;
        lfoPhase      = lLfo;
        duckEnv       = lDuck;
        sibEnv[0]     = lSib0;
        sibEnv[1]     = lSib1;
        sibRefEnv     = lRef;
    }

private:
    void resetScalarStates() noexcept
    {
        slapWritePos = throwWritePos = 0;
        slapHp.reset();  slapLp.reset();
        throwHp.reset(); throwLp.reset();
        sibBp.reset();
        sibEnv.fill (0.0f);
        sibRefEnv = 0.0f;
        duckEnv = 0.0f;
        lfoPhase = 0.0f;
        smInitialized = false;
    }

    void stepProgressiveClear (size_t budget) noexcept
    {
        if (slapClearCursor < slapStorage.size())
        {
            const size_t n = std::min (budget, slapStorage.size() - slapClearCursor);
            std::memset (slapStorage.data() + slapClearCursor, 0, n * sizeof (float));
            slapClearCursor += n;
            return;
        }
        if (throwClearCursor < throwStorage.size())
        {
            const size_t n = std::min (budget, throwStorage.size() - throwClearCursor);
            std::memset (throwStorage.data() + throwClearCursor, 0, n * sizeof (float));
            throwClearCursor += n;
        }
    }

    void ensureCleared() noexcept
    {
        if (slapClearCursor < slapStorage.size())
        {
            std::memset (slapStorage.data() + slapClearCursor, 0, (slapStorage.size() - slapClearCursor) * sizeof (float));
            slapClearCursor = slapStorage.size();
        }
        if (throwClearCursor < throwStorage.size())
        {
            std::memset (throwStorage.data() + throwClearCursor, 0, (throwStorage.size() - throwClearCursor) * sizeof (float));
            throwClearCursor = throwStorage.size();
        }
    }

    static inline float readRingFrac (const float* buf, size_t wp, size_t lMask, size_t lSize, float d) noexcept
    {
        const float dc = std::clamp (d, 1.0f, static_cast<float> (lSize - 4));
        const auto dInt = static_cast<size_t> (dc);
        const float frac = dc - static_cast<float> (dInt);
        const size_t idx0 = (wp - dInt) & lMask;
        const size_t idx1 = (idx0 - 1) & lMask;
        return buf[idx0] + frac * (buf[idx1] - buf[idx0]);
    }

    double sr = 44100.0;
    size_t slapBufSize = 16384, slapMask = 16383, slapWritePos = 0, slapClearCursor = 0;
    size_t throwBufSize = 65536, throwMask = 65535, throwWritePos = 0, throwClearCursor = 0;
    std::vector<float> slapStorage, throwStorage;

    StereoBiquad slapHp, slapLp, throwHp, throwLp, sibBp;

    float smoothCoeff = 0.001f;
    float duckAtkCoeff = 0.005f, duckRelCoeff = 0.0002f;
    float sibAtkCoeff = 0.012f, sibRelCoeff = 0.0007f;
    float duckEnv = 0.0f;
    float sibRefEnv = 0.0f;
    std::array<float, 2> sibEnv { 0.0f, 0.0f };
    float lfoPhase = 0.0f, lfoInc = 0.0001f;

    float smSlapL = 0.0f, smSlapR = 0.0f, smThrowL = 0.0f, smThrowR = 0.0f, smMix = 0.0f;
    bool smInitialized = false;
    bool wasEnabled = false;
    int lastToneIdx = -1;
};
