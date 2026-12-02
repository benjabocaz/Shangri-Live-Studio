#pragma once
#include "AnalogModules.h"
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>

class LiveConcertFX
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        const float fs = static_cast<float> (sr);

        // Buffer de hasta 1.5 segundos por canal
        size_t needed = static_cast<size_t> (sr * 1.5);
        bufSize = 1;
        while (bufSize < needed) bufSize <<= 1;
        mask = bufSize - 1;

        slapBufL.assign (bufSize, 0.0f);
        slapBufR.assign (bufSize, 0.0f);
        throwBufL.assign (bufSize, 0.0f);
        throwBufR.assign (bufSize, 0.0f);

        slapHp.prepare (sr);
        slapLp.prepare (sr);
        throwHp.prepare (sr);
        throwLp.prepare (sr);

        smoothCoeff = 1.0f - std::exp (-1.0f / (0.025f * fs));
        duckAtkCoeff = 1.0f - std::exp (-1.0f / (0.004f * fs));
        duckRelCoeff = 1.0f - std::exp (-1.0f / (0.140f * fs));
        lfoInc = juce::MathConstants<float>::twoPi * 0.42f / fs;

        lastToneIdx = -1;
        wasEnabled = false;
        reset();
    }

    void reset()
    {
        std::fill (slapBufL.begin(), slapBufL.end(), 0.0f);
        std::fill (slapBufR.begin(), slapBufR.end(), 0.0f);
        std::fill (throwBufL.begin(), throwBufL.end(), 0.0f);
        std::fill (throwBufR.begin(), throwBufR.end(), 0.0f);
        writePos = 0;

        slapHp.reset();
        slapLp.reset();
        throwHp.reset();
        throwLp.reset();

        duckEnv = 0.0f;
        lfoPhase = 0.0f;
        smInitialized = false;
    }

    void updateTone (int toneIdx)
    {
        const int t = std::clamp (toneIdx, 0, 2);
        if (t == lastToneIdx) return;
        lastToneIdx = t;

        if (t == 0) // Tape / Warm
        {
            slapHp.setHighPass (220.0f, 0.7071f);
            slapLp.setLowPass  (3900.0f, 0.75f);
            throwHp.setHighPass (260.0f, 0.7071f);
            throwLp.setLowPass  (3200.0f, 0.78f);
        }
        else if (t == 1) // PA Horn (Rock Live)
        {
            slapHp.setHighPass (360.0f, 0.72f);
            slapLp.setLowPass  (5600.0f, 0.75f);
            throwHp.setHighPass (420.0f, 0.72f);
            throwLp.setLowPass  (4600.0f, 0.78f);
        }
        else // Bright Air (Arena)
        {
            slapHp.setHighPass (180.0f, 0.7071f);
            slapLp.setLowPass  (8800.0f, 0.7071f);
            throwHp.setHighPass (240.0f, 0.7071f);
            throwLp.setLowPass  (7400.0f, 0.72f);
        }
    }

    // Procesamiento paralelo: lee señal limpia de feedBuffer y suma solo el wet en outputBuffer
    // modeIdx: 0 = Vocal Slap, 1 = Arena Throw, 2 = Slap + Throw
    // slapMs: 45..160 ms, fxMix: 0..1, feedback: 0..0.72, duckAmt: 0..1
    void processParallel (const juce::AudioBuffer<float>& feedBuffer,
                          juce::AudioBuffer<float>& outputBuffer,
                          bool enabled, int modeIdx, int toneIdx,
                          float slapMs, float fxMix,
                          float feedback = 0.34f, float duckAmt = 0.55f,
                          float extraPreDelayMs = 0.0f)
    {
        if (! enabled || fxMix <= 0.001f || feedBuffer.getNumChannels() < 2 || outputBuffer.getNumChannels() < 2)
        {
            if (wasEnabled)
            {
                reset();
                wasEnabled = false;
            }
            return;
        }

        if (! wasEnabled)
        {
            reset();
            wasEnabled = true;
        }

        updateTone (toneIdx);

        const float fs = static_cast<float> (sr);
        const float extraMs = std::max (0.0f, extraPreDelayMs);
        const float targetSlapL = std::clamp ((slapMs + extraMs) * 0.001f * fs, 16.0f, static_cast<float> (bufSize - 64));
        const float targetSlapR = std::clamp ((slapMs + 11.5f + extraMs) * 0.001f * fs, 16.0f, static_cast<float> (bufSize - 64));

        // Throw delay relacionado musicalmente al slap en todo el rango (45..160 ms)
        const float throwMsL = std::clamp (slapMs * 3.2f,  135.0f, 620.0f) + extraMs;
        const float throwMsR = std::clamp (slapMs * 3.65f, 155.0f, 690.0f) + extraMs;
        const float targetThrowL = std::clamp (throwMsL * 0.001f * fs, 32.0f, static_cast<float> (bufSize - 64));
        const float targetThrowR = std::clamp (throwMsR * 0.001f * fs, 32.0f, static_cast<float> (bufSize - 64));

        const float targetMix = std::clamp (fxMix, 0.0f, 1.0f);
        const float fb = std::clamp (feedback, 0.0f, 0.72f);
        const float modDepthSamps = (toneIdx == 2 ? 0.00055f : 0.00032f) * fs;

        if (! smInitialized)
        {
            smSlapL = targetSlapL;   smSlapR = targetSlapR;
            smThrowL = targetThrowL; smThrowR = targetThrowR;
            smMix = targetMix;
            smInitialized = true;
        }

        const int numSamples = std::min (feedBuffer.getNumSamples(), outputBuffer.getNumSamples());
        const auto* feedL = feedBuffer.getReadPointer (0);
        const auto* feedR = feedBuffer.getReadPointer (1);
        auto* outL = outputBuffer.getWritePointer (0);
        auto* outR = outputBuffer.getWritePointer (1);
        constexpr float twoPi = juce::MathConstants<float>::twoPi;

        const float slapWeight  = (modeIdx == 0) ? 1.00f : ((modeIdx == 1) ? 0.0f  : 0.78f);
        const float throwWeight = (modeIdx == 0) ? 0.0f  : ((modeIdx == 1) ? 0.92f : 0.72f);

        for (int i = 0; i < numSamples; ++i)
        {
            smSlapL  += smoothCoeff * (targetSlapL  - smSlapL);
            smSlapR  += smoothCoeff * (targetSlapR  - smSlapR);
            smThrowL += smoothCoeff * (targetThrowL - smThrowL);
            smThrowR += smoothCoeff * (targetThrowR - smThrowR);
            smMix    += smoothCoeff * (targetMix    - smMix);

            lfoPhase += lfoInc;
            if (lfoPhase >= twoPi) lfoPhase -= twoPi;
            const float mod = AnalogDspFast::fastSin (lfoPhase) * modDepthSamps;

            const float inL = feedL[i];
            const float inR = feedR[i];
            const float monoIn = 0.5f * (inL + inR);

            // Detector de envolvente para Auto-Ducking (limpia la voz y abre los finales de frase)
            const float absIn = std::abs (monoIn);
            duckEnv += ((absIn > duckEnv) ? duckAtkCoeff : duckRelCoeff) * (absIn - duckEnv);
            const float duckGain = 1.0f / (1.0f + duckEnv * duckAmt * 6.5f);

            // 1. Slapback estéreo (rebote frontal de PA / muro trasero)
            const float rawSlapL = readFrac (slapBufL, smSlapL + mod);
            const float rawSlapR = readFrac (slapBufR, smSlapR - mod);
            const float filtSlapL = slapLp.processSample (0, slapHp.processSample (0, rawSlapL));
            const float filtSlapR = slapLp.processSample (1, slapHp.processSample (1, rawSlapR));

            slapBufL[writePos] = AnalogDspFast::fastTanh ((inL + filtSlapR * 0.14f) * 1.05f) * 0.95f;
            slapBufR[writePos] = AnalogDspFast::fastTanh ((inR + filtSlapL * 0.14f) * 1.05f) * 0.95f;

            // 2. Arena Throw Delay (ping-pong suave con saturación de cinta/PA)
            const float rawThrowL = readFrac (throwBufL, smThrowL - mod * 1.2f);
            const float rawThrowR = readFrac (throwBufR, smThrowR + mod * 1.2f);
            const float filtThrowL = throwLp.processSample (0, throwHp.processSample (0, rawThrowL));
            const float filtThrowR = throwLp.processSample (1, throwHp.processSample (1, rawThrowR));

            throwBufL[writePos] = AnalogDspFast::fastTanh ((monoIn * 0.85f + filtThrowR * fb) * 1.04f) * 0.96f;
            throwBufR[writePos] = AnalogDspFast::fastTanh ((monoIn * 0.85f + filtThrowL * fb) * 1.04f) * 0.96f;

            writePos = (writePos + 1) & mask;

            const float fxL = (filtSlapL * slapWeight) + (filtThrowL * throwWeight * duckGain);
            const float fxR = (filtSlapR * slapWeight) + (filtThrowR * throwWeight * duckGain);

            outL[i] += fxL * smMix * 0.65f;
            outR[i] += fxR * smMix * 0.65f;
        }
    }

private:
    inline float readFrac (const std::vector<float>& buf, float delaySamples) const noexcept
    {
        const float d = std::clamp (delaySamples, 1.0f, static_cast<float> (bufSize - 4));
        const auto dInt = static_cast<size_t> (d);
        const float frac = d - static_cast<float> (dInt);
        const size_t idx0 = (writePos - dInt) & mask;
        const size_t idx1 = (idx0 - 1) & mask;
        return buf[idx0] * (1.0f - frac) + buf[idx1] * frac;
    }

    double sr = 44100.0;
    size_t bufSize = 65536, mask = 65535, writePos = 0;
    std::vector<float> slapBufL, slapBufR, throwBufL, throwBufR;

    StereoBiquad slapHp, slapLp, throwHp, throwLp;

    float smoothCoeff = 0.001f;
    float duckAtkCoeff = 0.005f, duckRelCoeff = 0.0002f;
    float duckEnv = 0.0f;
    float lfoPhase = 0.0f, lfoInc = 0.0001f;

    float smSlapL = 0.0f, smSlapR = 0.0f, smThrowL = 0.0f, smThrowR = 0.0f, smMix = 0.0f;
    bool smInitialized = false;
    bool wasEnabled = false;
    int lastToneIdx = -1;
};
