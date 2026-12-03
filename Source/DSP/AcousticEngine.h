#pragma once
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "AnalogModules.h"
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>
#include <atomic>

//==============================================================================
// Filtro All-Pass de 1er Orden (Decorrelación de fase transparente)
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
// Difusor All-Pass Estéreo de 4 Etapas (Calibrado para recintos grandes)
//==============================================================================
class StereoAllPassDiffuser
{
public:
    static constexpr int NumStages = 4;

    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        static constexpr std::array<float, NumStages> delayMsL { 5.3f, 8.9f, 13.7f, 21.1f };
        static constexpr std::array<float, NumStages> delayMsR { 5.9f, 9.7f, 14.9f, 22.7f };

        for (size_t s = 0; s < NumStages; ++s)
        {
            const size_t lenL = std::max<size_t> (16, static_cast<size_t> (delayMsL[s] * 0.001f * static_cast<float> (sr)));
            const size_t lenR = std::max<size_t> (16, static_cast<size_t> (delayMsR[s] * 0.001f * static_cast<float> (sr)));
            bufL[s].assign (lenL, 0.0f);
            bufR[s].assign (lenR, 0.0f);
            posL[s] = 0;
            posR[s] = 0;
        }
    }

    void reset()
    {
        for (size_t s = 0; s < NumStages; ++s)
        {
            std::fill (bufL[s].begin(), bufL[s].end(), 0.0f);
            std::fill (bufR[s].begin(), bufR[s].end(), 0.0f);
            posL[s] = 0;
            posR[s] = 0;
        }
    }

    inline void processStereo (float& l, float& r, float diffusion) noexcept
    {
        const float g = std::clamp (diffusion, 0.0f, 0.68f);
        if (g < 0.005f) return;

        for (size_t s = 0; s < NumStages; ++s)
        {
            auto& bL = bufL[s];
            const size_t pL = posL[s];
            const float dL = bL[pL];
            const float vL = l - g * dL;
            bL[pL] = vL;
            l = dL + g * vL;
            posL[s] = (pL + 1 < bL.size()) ? (pL + 1) : 0;

            auto& bR = bufR[s];
            const size_t pR = posR[s];
            const float dR = bR[pR];
            const float vR = r - g * dR;
            bR[pR] = vR;
            r = dR + g * vR;
            posR[s] = (pR + 1 < bR.size()) ? (pR + 1) : 0;
        }
    }

private:
    double sr = 44100.0;
    std::array<std::vector<float>, NumStages> bufL, bufR;
    std::array<size_t, NumStages> posL {}, posR {};
};

//==============================================================================
// Supresor Dinámico Relativo de Barro y Aspereza para Señal Wet (Estilo Soothe 0ms)
//==============================================================================
class WetDynamicCleaner
{
public:
    void prepare (double sampleRate)
    {
        const double sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        const float fs = static_cast<float> (sr);

        mudHp.prepare (sr);   mudHp.setHighPass (190.0f, 0.7071f);
        mudLp.prepare (sr);   mudLp.setLowPass  (400.0f, 0.7071f);
        harshHp.prepare (sr); harshHp.setHighPass (2400.0f, 0.7071f);
        harshLp.prepare (sr); harshLp.setLowPass  (5200.0f, 0.7071f);

        atkCoeff = 1.0f - std::exp (-1.0f / (0.0040f * fs));
        relCoeff = 1.0f - std::exp (-1.0f / (0.0550f * fs));
        reset();
    }

    void reset()
    {
        mudHp.reset(); mudLp.reset();
        harshHp.reset(); harshLp.reset();
        refEnv = 0.0f;
        mudEnv.fill (0.0f);
        harshEnv.fill (0.0f);
    }

    inline void processStereo (float& wetL, float& wetR, float dryRefLevel) noexcept
    {
        const float rCoeff = (dryRefLevel > refEnv) ? atkCoeff : relCoeff;
        refEnv += rCoeff * (dryRefLevel - refEnv);
        const float activeGate = std::clamp (refEnv * 24.0f, 0.0f, 1.0f);
        const float invRefNorm = 1.0f / (refEnv + 0.035f);
        const float mudThresh   = 0.005f + refEnv * 0.22f;
        const float harshThresh = 0.004f + refEnv * 0.18f;

        auto cleanChannel = [&] (int ch, float& w) noexcept
        {
            const auto c = static_cast<size_t> (ch);

            const float mudBand = mudLp.processSample (ch, mudHp.processSample (ch, w));
            const float absMud = std::abs (mudBand);
            mudEnv[c] += ((absMud > mudEnv[c]) ? atkCoeff : relCoeff) * (absMud - mudEnv[c]);
            const float mudOver = std::max (0.0f, mudEnv[c] - mudThresh);
            const float mudDuck = std::clamp (mudOver * invRefNorm * 1.95f * activeGate, 0.0f, 0.36f);
            w -= mudBand * mudDuck;

            const float harshBand = harshLp.processSample (ch, harshHp.processSample (ch, w));
            const float absHarsh = std::abs (harshBand);
            harshEnv[c] += ((absHarsh > harshEnv[c]) ? atkCoeff : relCoeff) * (absHarsh - harshEnv[c]);
            const float harshOver = std::max (0.0f, harshEnv[c] - harshThresh);
            const float harshDuck = std::clamp (harshOver * invRefNorm * 1.85f * activeGate, 0.0f, 0.30f);
            w -= harshBand * harshDuck;
        };

        cleanChannel (0, wetL);
        cleanChannel (1, wetR);
    }

private:
    StereoBiquad mudHp, mudLp, harshHp, harshLp;
    float atkCoeff = 0.005f, relCoeff = 0.0004f;
    float refEnv = 0.0f;
    std::array<float, 2> mudEnv   { 0.0f, 0.0f };
    std::array<float, 2> harshEnv { 0.0f, 0.0f };
};

//==============================================================================
// Hadamard FDN de 8 Líneas (2 Bandas + LFO fastSin + Buffer ampliado para Estadios)
//==============================================================================
class HadamardFDN
{
public:
    static constexpr int NumLines = 8;

    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 44100.0;
        const float fs = static_cast<float> (sr);

        size_t needed = static_cast<size_t> (sr * 0.35);
        bufSize = 1;
        while (bufSize < needed) bufSize <<= 1;
        mask = bufSize - 1;

        for (auto& line : lines) line.assign (bufSize, 0.0f);
        for (size_t i = 0; i < NumLines; ++i)
            lfoInc[i] = juce::MathConstants<float>::twoPi * lfoRates[i] / fs;

        dcCoeff = std::exp (-juce::MathConstants<float>::twoPi * 24.0f / fs);
        reset();
    }

    void reset()
    {
        for (auto& line : lines) std::fill (line.begin(), line.end(), 0.0f);
        lpState.fill (0.0f);
        hpState.fill (0.0f);
        dcIn.fill (0.0f);
        dcOut.fill (0.0f);
        writePos = 0;
        for (int i = 0; i < NumLines; ++i)
            lfoPhase[static_cast<size_t> (i)] = static_cast<float> (i) * 0.785f;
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
            baseDelaySamples[i] = std::clamp (delayMs[i] * 0.001f * fs,
                                              32.0f, static_cast<float> (bufSize - 64));
            const float delaySec = baseDelaySamples[i] / fs;
            lineGain[i] = std::min (0.992f, std::pow (10.0f, -3.0f * delaySec / rt60));
        }
    }

    inline void processStereo (float inL, float inR, float& outL, float& outR) noexcept
    {
        const float oneMinusDamp = 1.0f - damp;
        constexpr float twoPi = juce::MathConstants<float>::twoPi;
        std::array<float, NumLines> delayed {};

        for (size_t i = 0; i < NumLines; ++i)
        {
            lfoPhase[i] += lfoInc[i];
            if (lfoPhase[i] >= twoPi)
                lfoPhase[i] -= twoPi;

            const float d = baseDelaySamples[i] + AnalogDspFast::fastSin (lfoPhase[i]) * modDepthSamples;
            const auto dInt = static_cast<size_t> (d);
            const float frac = d - static_cast<float> (dInt);

            const size_t idx0 = (writePos - dInt) & mask;
            const size_t idx1 = (idx0 - 1) & mask;
            const float sample = lines[i][idx0] * (1.0f - frac) + lines[i][idx1] * frac;

            lpState[i] = sample * oneMinusDamp + lpState[i] * damp;

            hpState[i] += hpCoeff * (lpState[i] - hpState[i]);
            const float shaped = lpState[i] - hpState[i] * 0.32f;

            const float dc = shaped - dcIn[i] + dcCoeff * dcOut[i];
            dcIn[i] = shaped;
            dcOut[i] = dc;
            delayed[i] = dc * lineGain[i];
        }

        const float a0 = delayed[0] + delayed[1], a1 = delayed[0] - delayed[1];
        const float a2 = delayed[2] + delayed[3], a3 = delayed[2] - delayed[3];
        const float a4 = delayed[4] + delayed[5], a5 = delayed[4] - delayed[5];
        const float a6 = delayed[6] + delayed[7], a7 = delayed[6] - delayed[7];

        const float b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
        const float b4 = a4 + a6, b5 = a5 + a7, b6 = a4 - a6, b7 = a5 - a7;

        constexpr float norm = 0.35355339059f;
        std::array<float, NumLines> mixed {
            (b0 + b4) * norm, (b1 + b5) * norm, (b2 + b6) * norm, (b3 + b7) * norm,
            (b0 - b4) * norm, (b1 - b5) * norm, (b2 - b6) * norm, (b3 - b7) * norm
        };

        const float sL = inL * 0.35f, sR = inR * 0.35f;
        lines[0][writePos] = mixed[0] + sL; lines[1][writePos] = mixed[1] + sR;
        lines[2][writePos] = mixed[2] + sR; lines[3][writePos] = mixed[3] + sL;
        lines[4][writePos] = mixed[4] - sL; lines[5][writePos] = mixed[5] - sR;
        lines[6][writePos] = mixed[6] - sR; lines[7][writePos] = mixed[7] - sL;
        writePos = (writePos + 1) & mask;

        outL = 0.32f * (delayed[0] - delayed[3] + delayed[5] - delayed[6]);
        outR = 0.32f * (delayed[1] - delayed[2] + delayed[4] - delayed[7]);
    }

private:
    static constexpr std::array<float, NumLines> lfoRates {
        0.19f, 0.25f, 0.31f, 0.39f, 0.45f, 0.51f, 0.59f, 0.67f
    };

    double sr = 44100.0;
    size_t bufSize = 32768, mask = 32767, writePos = 0;
    float rt60 = 2.2f, damp = 0.35f, hpCoeff = 0.015f, dcCoeff = 0.9966f, modDepthSamples = 10.0f;
    std::array<std::vector<float>, NumLines> lines;
    std::array<float, NumLines> baseDelaySamples {}, lineGain {}, lpState {}, hpState {}, dcIn {}, dcOut {}, lfoPhase {}, lfoInc {};
};

struct MultiMicRoomConfig
{
    int modeIdx = 1;       // 0: Reverb (100% Wet), 1: Re-Mic (Live Stage)
    int sourceIdx = 0;     // 0: Vocals, 1: Drums, 2: Ensemble, 3: Monitors, 4: Guitar Mono, 5: Guitar Stereo, 6: Bass Amp
    int roomIdx = 0;       // 0: Venue (Rock Club), 1: Concert (Grand Hall), 2: Stadium (Open Arena)
    int wallsLive = 1;     // 0: Crowd / Damped, 1: Live / Empty Hall
    bool phaseSafe = true;
    bool phaseInvert = false;
    bool mainStereo = false;
    bool deMudOn = false;
    int soloStandIdx = -1;
    float pairSpread = 1.0f;
    float roomAirTail = 0.40f;

    bool roomParallelCrush = false;
    float roomParallelAmt  = 0.45f;

    std::array<float, 4> micX    { 0.0f, -0.28f, -0.58f, 0.58f };
    std::array<float, 4> micY    { 0.16f, 0.52f,  0.80f, 0.80f };
    std::array<float, 4> micGain { 1.0f,  0.30f,  0.0f,  0.0f };
};

class AcousticEngine
{
public:
    static float computeMainDirectDelayMs (int roomIdx, float mic1X, float mic1Y) noexcept
    {
        const int rIdx = std::clamp (roomIdx, 0, 2);
        const float roomW = (rIdx == 0) ? 22.0f : ((rIdx == 1) ? 28.0f : 55.0f);
        const float roomD = (rIdx == 0) ? 24.0f : ((rIdx == 1) ? 34.0f : 65.0f);
        const float depthFactor = juce::jmap (mic1Y, 0.0f, 1.0f, 0.45f, 1.0f);
        const float mx = mic1X * (roomW * 0.42f) * depthFactor;
        const float my = juce::jmap (mic1Y, 0.0f, 1.0f, 0.60f, roomD * 0.72f);
        return (std::hypot (mx, my) / 343.0f) * 1000.0f;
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

        transFastCoeff = 1.0f - std::exp (-1.0f / (0.0018f * fs));
        transSlowCoeff = 1.0f - std::exp (-1.0f / (0.0280f * fs));

        size_t needed = static_cast<size_t> (sr * 0.60);
        erBufSize = 1;
        while (erBufSize < needed) erBufSize <<= 1;
        erMask = erBufSize - 1;

        erBufL.assign (erBufSize, 0.0f);
        erBufR.assign (erBufSize, 0.0f);
        erWritePos = 0;

        size_t chNeeded = static_cast<size_t> (sr * 0.14);
        chErBufSize = 1;
        while (chErBufSize < chNeeded) chErBufSize <<= 1;
        chErMask = chErBufSize - 1;
        chErBuf.assign (chErBufSize, 0.0f);
        chErWritePos = 0;

        roomDiffuser.prepare (sr);
        chamberDiffuser.prepare (sr);
        roomFdn.prepare (sr);
        chamberFdn.prepare (sr);

        roomAmbComp.prepare (sr);
        roomAmbComp.configure (3, -24.0f, true, true, false);
        chamberAmbComp.prepare (sr);
        chamberAmbComp.configure (3, -24.0f, true, true, false);

        roomWetCleaner.prepare (sr);
        chamberWetCleaner.prepare (sr);

        pairDecorL.prepare  (sr, 480.0f);
        pairDecorL2.prepare (sr, 1340.0f);
        pairDecorR.prepare  (sr, 730.0f);
        pairDecorR2.prepare (sr, 1890.0f);
        farLDecor.prepare   (sr, 590.0f);
        farLDecor2.prepare  (sr, 1620.0f);
        farRDecor.prepare   (sr, 890.0f);
        farRDecor2.prepare  (sr, 2240.0f);
        ensSpreadL.prepare  (sr, 380.0f);
        ensSpreadR.prepare  (sr, 1120.0f);

        mainMicVoice.prepare (sr);
        ambMicVoice.prepare (sr);

        midPhaseHpf.prepare (sr);   midPhaseHpf.setHighPass (120.0f, 0.7071f);
        airPhaseHpf.prepare (sr);   airPhaseHpf.setHighPass (160.0f, 0.7071f);
        deccaPhaseHpf.prepare (sr); deccaPhaseHpf.setHighPass (160.0f, 0.7071f);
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
        chamberBoomDip.prepare (sr);  chamberBoomDip.setPeak (240.0f, -2.2f, 1.05f);
        chamberSubHpf.prepare (sr);   chamberSubHpf.setHighPass (55.0f, 0.7071f);
        chamberDeMudHpf.prepare (sr); chamberDeMudHpf.setHighPass (165.0f, 0.7071f);
        chamberDeMudDip.prepare (sr); chamberDeMudDip.setPeak (275.0f, -3.2f, 1.1f);

        juce::dsp::ProcessSpec spec;
        spec.sampleRate = sr;
        spec.maximumBlockSize = static_cast<juce::uint32> (maxBlockSize);
        spec.numChannels = 2;

        preDelay.prepare (spec);
        customConvolver.prepare (spec);

        mainAirLpL = mainAirLpR = 0.0f;
        airLpL = airLpR = 0.0f;
        farAirLpL = farAirLpR = 0.0f;
        erDampLpL = erDampLpR = 0.0f;
        er2DampLpL = er2DampLpR = 0.0f;
        ambTransFastL = ambTransFastR = 0.0f;
        ambTransSlowL = ambTransSlowR = 0.0f;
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
        std::fill (erBufL.begin(), erBufL.end(), 0.0f);
        std::fill (erBufR.begin(), erBufR.end(), 0.0f);
        erWritePos = 0;
        smoothInitialized = false;
        smSumNorm = 1.0f;
        pairDecorL.reset(); pairDecorL2.reset(); pairDecorR.reset(); pairDecorR2.reset();
        farLDecor.reset(); farLDecor2.reset(); farRDecor.reset(); farRDecor2.reset();
        ensSpreadL.reset(); ensSpreadR.reset();
        mainMicVoice.reset(); ambMicVoice.reset();
        roomDiffuser.reset();
        roomFdn.reset();
        roomAmbComp.reset();
        roomWetCleaner.reset();
        midPhaseHpf.reset(); airPhaseHpf.reset(); deccaPhaseHpf.reset();
        mainProxShelf.reset();
        roomLowShelf.reset(); roomMidPeak.reset(); roomHighShelf.reset(); roomAirTailShelf.reset();
        roomBoomDip.reset(); roomSubHpf.reset();
        deMudHpf.reset(); deMudDip.reset();
        mainAirLpL = mainAirLpR = 0.0f;
        airLpL = airLpR = 0.0f;
        farAirLpL = farAirLpR = 0.0f;
        erDampLpL = erDampLpR = 0.0f;
        er2DampLpL = er2DampLpR = 0.0f;
        ambTransFastL = ambTransFastR = 0.0f;
        ambTransSlowL = ambTransSlowR = 0.0f;
    }

    void resetChamberState()
    {
        std::fill (chErBuf.begin(), chErBuf.end(), 0.0f);
        chErWritePos = 0;
        preDelayInitialized = false;
        smPreDelaySamples = 0.0f;
        preDelay.reset();
        chamberDiffuser.reset();
        chamberFdn.reset();
        chamberAmbComp.reset();
        chamberWetCleaner.reset();
        chamberInHpf.reset(); chamberInLpf.reset(); chamberVoicePeak.reset();
        chamberBoomDip.reset(); chamberSubHpf.reset();
        chamberDeMudHpf.reset(); chamberDeMudDip.reset();
        customConvolver.reset();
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
            resetRoomState();
            wasRoomActive = false;
        }
    }

    void loadCustomImpulseResponse (const juce::File& file)
    {
        if (! file.existsAsFile()) return;
        customConvolver.loadImpulseResponse (file,
                                             juce::dsp::Convolution::Stereo::yes,
                                             juce::dsp::Convolution::Trim::yes,
                                             0);
        customIRLoaded.store (true);
        loadedIRName = file.getFileNameWithoutExtension();
    }

    juce::String getLoadedIRName() const { return loadedIRName; }

    void processMultiMicRoom (juce::AudioBuffer<float>& buffer, const MultiMicRoomConfig& cfg)
    {
        if (buffer.getNumChannels() < 2) return;
        wasRoomActive = true;

        if (cfg.sourceIdx != lastPhaseSrcIdx)
        {
            float pairCut = 125.0f, farCut = 175.0f;
            switch (std::clamp (cfg.sourceIdx, 0, 6))
            {
                case 0:
                    pairCut = 165.0f; farCut = 230.0f;
                    mainMicVoice.setHighShelf (9800.0f, 1.5f);
                    ambMicVoice.setHighShelf  (8800.0f, -0.6f);
                    break;
                case 1:
                    pairCut = 100.0f; farCut = 140.0f;
                    mainMicVoice.setPeak      (3400.0f, 1.0f, 0.9f);
                    ambMicVoice.setHighShelf  (5600.0f, -2.8f);
                    break;
                case 2:
                    pairCut = 115.0f; farCut = 155.0f;
                    mainMicVoice.setHighShelf (11500.0f, 1.2f);
                    ambMicVoice.setHighShelf  (10500.0f, 1.1f);
                    break;
                case 3:
                    pairCut = 110.0f; farCut = 155.0f;
                    mainMicVoice.setBypass();
                    ambMicVoice.setBypass();
                    break;
                case 4:
                case 5:
                    pairCut = 130.0f; farCut = 180.0f;
                    mainMicVoice.setPeak      (2500.0f, 1.3f, 1.05f);
                    ambMicVoice.setHighShelf  (6200.0f, -1.8f);
                    break;
                case 6:
                    pairCut = 170.0f; farCut = 230.0f;
                    mainMicVoice.setLowShelf  (90.0f, 1.2f);
                    ambMicVoice.setHighShelf  (5200.0f, -2.2f);
                    break;
            }
            midPhaseHpf.setHighPass (pairCut, 0.7071f);
            airPhaseHpf.setHighPass (farCut, 0.7071f);
            deccaPhaseHpf.setHighPass (farCut, 0.7071f);
            lastPhaseSrcIdx = cfg.sourceIdx;
        }

        static constexpr std::array<float, 8> venueDelays   { 34.7f, 43.3f, 52.9f, 64.1f, 75.7f, 88.3f, 102.1f, 117.7f };
        static constexpr std::array<float, 8> concertDelays { 45.7f, 56.9f, 69.1f, 82.7f, 97.3f, 113.1f, 129.7f, 148.3f };
        static constexpr std::array<float, 8> stadiumDelays { 61.3f, 76.1f, 92.9f, 110.3f, 128.9f, 149.3f, 169.7f, 191.3f };

        const int rIdx = std::clamp (cfg.roomIdx, 0, 2);
        const int wLive = (cfg.wallsLive != 0) ? 1 : 0;
        const float airTail = std::clamp (cfg.roomAirTail, 0.0f, 1.0f);

        if (std::abs (airTail - lastAirTail) > 0.005f)
        {
            roomAirTailShelf.setHighShelf (6200.0f, juce::jmap (airTail, 0.0f, 1.0f, -1.8f, 3.8f));
            lastAirTail = airTail;
        }

        float targetLowDb = 0.0f, targetMidDb = 0.0f, targetHighDb = 0.0f;
        float lowFreq = 120.0f, midFreq = 1400.0f, midQ = 0.95f, highFreq = 8200.0f;
        float baseRt60 = 2.15f, damp44 = 0.35f, lfCutHz = 115.0f;
        float erDamp44  = 0.22f;
        float er2Damp44 = 0.42f;
        float fdnModMs  = 0.55f;

        if (rIdx == 0) // 0: VENUE
        {
            lowFreq = 125.0f;  midFreq = 1650.0f; midQ = 1.00f; highFreq = 8200.0f;
            targetLowDb  = wLive ?  1.5f :  0.2f;
            targetMidDb  = wLive ?  1.6f :  0.4f;
            targetHighDb = wLive ?  1.2f : -1.5f;
            baseRt60     = wLive ? 2.25f : 1.35f;
            damp44       = wLive ? 0.28f : 0.58f;
            lfCutHz      = wLive ? 110.0f : 180.0f;
            erDamp44     = wLive ? 0.18f : 0.48f;
            er2Damp44    = wLive ? 0.36f : 0.64f;
            fdnModMs     = wLive ? 0.52f : 0.28f;
        }
        else if (rIdx == 1) // 1: CONCERT
        {
            lowFreq = 110.0f;  midFreq = 1150.0f; midQ = 0.88f; highFreq = 9200.0f;
            targetLowDb  = wLive ?  2.2f :  0.8f;
            targetMidDb  = wLive ?  1.1f : -0.3f;
            targetHighDb = wLive ?  1.8f : -1.2f;
            baseRt60     = wLive ? 3.15f : 1.85f;
            damp44       = wLive ? 0.22f : 0.50f;
            lfCutHz      = wLive ? 95.0f : 155.0f;
            erDamp44     = wLive ? 0.14f : 0.40f;
            er2Damp44    = wLive ? 0.30f : 0.56f;
            fdnModMs     = wLive ? 0.68f : 0.36f;
        }
        else // 2: STADIUM
        {
            lowFreq = 100.0f;  midFreq = 920.0f;  midQ = 0.85f; highFreq = 7400.0f;
            targetLowDb  = wLive ?  2.4f :  1.0f;
            targetMidDb  = wLive ?  1.5f :  0.4f;
            targetHighDb = wLive ?  0.8f : -2.2f;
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

        switch (std::clamp (cfg.sourceIdx, 0, 6))
        {
            case 0: srcHeightZ = 1.85f; sideErGain = 0.90f; floorErGain = 0.78f; proxMaxDb = 2.8f; break;
            case 1: srcHeightZ = 1.20f; sideErGain = 1.24f; floorErGain = 1.25f; proxMaxDb = 1.8f; break;
            case 2: srcHeightZ = 1.50f; sideErGain = 1.18f; floorErGain = 0.95f; proxMaxDb = 1.6f; break;
            case 3: srcHeightZ = 2.20f; sideErGain = 1.05f; floorErGain = 0.95f; proxMaxDb = 2.0f; break;
            default: srcHeightZ = 1.05f; sideErGain = 1.08f; floorErGain = 1.15f; proxMaxDb = 2.4f; break;
        }
        const float micHeightZ = 1.65f;
        const float fs = static_cast<float> (sr);

        const int effectiveSolo = (cfg.modeIdx == 0 && cfg.soloStandIdx == 0) ? -1 : cfg.soloStandIdx;

        std::array<float, 4> distMeters {};
        std::array<float, 4> targetPanL {}, targetPanR {};
        std::array<float, 4> targetDelay {};
        std::array<float, 4> targetGain {};
        std::array<float, 4> targetMicY {};
        std::array<float, 4> targetDirWeight {};
        std::array<float, 4> targetAmbWeight {};
        std::array<float, 4> targetWallDelayL {}, targetWallDelayR {}, targetWallGainL {}, targetWallGainR {};

        float sumW = 0.0f, avgMx = 0.0f, avgMy = 0.0f;
        float totalGainSum = 0.0f;

        for (size_t s = 0; s < 4; ++s)
        {
            const bool mutedByReverb = (cfg.modeIdx == 0 && s == 0);
            const bool mutedBySolo   = (effectiveSolo >= 0 && effectiveSolo != static_cast<int> (s));
            targetGain[s] = (mutedBySolo || mutedByReverb) ? 0.0f : cfg.micGain[s];
            totalGainSum += targetGain[s];
            targetMicY[s] = cfg.micY[s];

            const float depthFactor = juce::jmap (cfg.micY[s], 0.0f, 1.0f, 0.45f, 1.0f);
            const float mx = cfg.micX[s] * (roomW * 0.42f) * depthFactor;
            const float my = juce::jmap (cfg.micY[s], 0.0f, 1.0f, 0.60f, roomD * 0.72f);
            distMeters[s] = std::hypot (mx, my);

            if (targetGain[s] > 0.005f)
            {
                avgMx += mx * targetGain[s];
                avgMy += my * targetGain[s];
                sumW  += targetGain[s];
            }

            const float dcFactor = distMeters[s] / std::max (1.5f, critDistM);
            targetDirWeight[s] = 1.0f / (1.0f + dcFactor * (s == 0 ? 0.48f : 0.90f));
            targetAmbWeight[s] = std::clamp (0.24f + (1.0f - targetDirWeight[s]) * 1.22f, 0.20f, 1.45f);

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

        const float targetSumNorm = (totalGainSum > 1.15f) ? (1.0f / std::sqrt (totalGainSum * 0.86f)) : 1.0f;

        if (sumW > 0.001f) { avgMx /= sumW; avgMy /= sumW; }
        else               { avgMx = 0.0f;  avgMy = roomD * 0.25f; }

        const float proxDb = juce::jmap (std::clamp (distMeters[0], 0.6f, 3.0f), 0.6f, 3.0f, proxMaxDb, 0.0f);
        if (std::abs (proxDb - lastProxDb) > 0.05f)
        {
            mainProxShelf.setLowShelf (135.0f, proxDb);
            lastProxDb = proxDb;
        }

        const float dLeftWall  = std::hypot (roomW + avgMx, avgMy);
        const float dRightWall = std::hypot (roomW - avgMx, avgMy);
        const float dFloor     = std::hypot (avgMy, srcHeightZ + micHeightZ);
        const float dCeil      = std::hypot (avgMy, std::max (2.5f, 2.0f * roomH - srcHeightZ - micHeightZ));
        const float dBackL     = std::hypot (avgMx + roomW * 0.20f, std::max (4.0f, 1.85f * roomD - avgMy));
        const float dBackR     = std::hypot (avgMx - roomW * 0.20f, std::max (4.0f, 1.85f * roomD - avgMy));

        const float dWLR        = std::hypot (1.85f * roomW - avgMx, avgMy + 2.0f);
        const float dWRL        = std::hypot (1.85f * roomW + avgMx, avgMy + 2.4f);
        const float dWL_Ceil    = std::hypot (dLeftWall,  std::max (2.5f, 1.6f * roomH - srcHeightZ - micHeightZ));
        const float dWR_Ceil    = std::hypot (dRightWall, std::max (2.5f, 1.6f * roomH - srcHeightZ - micHeightZ));
        const float dWL_Floor   = std::hypot (dLeftWall,  srcHeightZ + micHeightZ);
        const float dWR_Floor   = std::hypot (dRightWall, srcHeightZ + micHeightZ);
        const float dBack_CeilL = std::hypot (dBackL, roomH * 1.15f);
        const float dBack_CeilR = std::hypot (dBackR, roomH * 1.25f);

        const std::array<float, 6> targetErSamples {
            (dLeftWall  / speed) * fs,
            (dRightWall / speed) * fs,
            (dFloor     / speed) * fs,
            (dCeil      / speed) * fs,
            (dBackL     / speed) * fs,
            (dBackR     / speed) * fs
        };

        const std::array<float, 8> targetEr2Samples {
            (dWLR        / speed) * fs,
            (dWRL        / speed) * fs,
            (dWL_Ceil    / speed) * fs,
            (dWR_Ceil    / speed) * fs,
            (dWL_Floor   / speed) * fs,
            (dWR_Floor   / speed) * fs,
            (dBack_CeilL / speed) * fs,
            (dBack_CeilR / speed) * fs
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
            smErSamples  = targetErSamples;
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

        auto* left  = buffer.getWritePointer (0);
        auto* right = buffer.getWritePointer (1);
        float dummyGr = 0.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            for (size_t s = 0; s < 4; ++s)
            {
bool needsSmoothing = (std::abs (targetSumNorm - smSumNorm) > 1e-4f);
        if (! needsSmoothing)
        {
            for (size_t s = 0; s < 4; ++s)
            {
                if (std::abs (targetDelay[s] - smDelay[s]) > 1e-3f
                    || std::abs (targetPanL[s] - smPanL[s]) > 1e-4f
                    || std::abs (targetPanR[s] - smPanR[s]) > 1e-4f
                    || std::abs (targetGain[s] - smGain[s]) > 1e-4f
                    || std::abs (targetMicY[s] - smMicY[s]) > 1e-4f
                    || std::abs (targetWallDelayL[s] - smWallDelayL[s]) > 1e-3f
                    || std::abs (targetWallDelayR[s] - smWallDelayR[s]) > 1e-3f)
                {
                    needsSmoothing = true;
                    break;
                }
            }
        }
        if (! needsSmoothing)
        {
            for (size_t e = 0; e < 6; ++e)
                if (std::abs (targetErSamples[e] - smErSamples[e]) > 1e-3f) { needsSmoothing = true; break; }
        }
        if (! needsSmoothing)
        {
            for (size_t e2 = 0; e2 < 8; ++e2)
                if (std::abs (targetEr2Samples[e2] - smEr2Samples[e2]) > 1e-3f) { needsSmoothing = true; break; }
        }

        if (! needsSmoothing)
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
            smErSamples  = targetErSamples;
            smEr2Samples = targetEr2Samples;
            smSumNorm    = targetSumNorm;
        }

        for (int i = 0; i < numSamples; ++i)
        {
            if (needsSmoothing)
            {
                for (size_t s = 0; s < 4; ++s)
                {
                    smDelay[s]      += smoothCoeff * (targetDelay[s]      - smDelay[s]);
                    smPanL[s]       += smoothCoeff * (targetPanL[s]       - smPanL[s]);
                    smPanR[s]       += smoothCoeff * (targetPanR[s]       - smPanR[s]);
                    smGain[s]       += smoothCoeff * (targetGain[s]       - smGain[s]);
                    smMicY[s]       += smoothCoeff * (targetMicY[s]       - smMicY[s]);
                    smDirWeight[s]  += smoothCoeff * (targetDirWeight[s]  - smDirWeight[s]);
                    smAmbWeight[s]  += smoothCoeff * (targetAmbWeight[s]  - smAmbWeight[s]);
                    smWallDelayL[s] += smoothCoeff * (targetWallDelayL[s] - smWallDelayL[s]);
                    smWallDelayR[s] += smoothCoeff * (targetWallDelayR[s] - smWallDelayR[s]);
                    smWallGainL[s]  += smoothCoeff * (targetWallGainL[s]  - smWallGainL[s]);
                    smWallGainR[s]  += smoothCoeff * (targetWallGainR[s]  - smWallGainR[s]);
                }
                for (size_t e = 0; e < 6; ++e)
                    smErSamples[e] += smoothCoeff * (targetErSamples[e] - smErSamples[e]);
                for (size_t e2 = 0; e2 < 8; ++e2)
                    smEr2Samples[e2] += smoothCoeff * (targetEr2Samples[e2] - smEr2Samples[e2]);

                smSumNorm += smoothCoeff * (targetSumNorm - smSumNorm);
            }

            lfoPhaseL += lfoIncL;
            if (lfoPhaseL >= twoPi) lfoPhaseL -= twoPi;
            lfoPhaseR += lfoIncR;
            if (lfoPhaseR >= twoPi) lfoPhaseR -= twoPi;

            const float dryL = left[i];
            const float dryR = right[i];
            const float dryRef = 0.5f * (std::abs (dryL) + std::abs (dryR));

            float srcL = dryL, srcR = dryR;
            if (cfg.sourceIdx == 0 || cfg.sourceIdx == 4 || cfg.sourceIdx == 6)
            {
                srcL = srcR = 0.5f * (dryL + dryR);
            }
            else if (cfg.sourceIdx == 2)
            {
                srcL = 0.72f * dryL + 0.28f * ensSpreadL.processSample (dryR);
                srcR = 0.72f * dryR + 0.28f * ensSpreadR.processSample (dryL);
            }
            else if (cfg.sourceIdx == 3)
            {
                srcL = dryL * 0.82f + dryR * 0.18f;
                srcR = dryR * 0.82f + dryL * 0.18f;
            }

            erBufL[erWritePos] = srcL;
            erBufR[erWritePos] = srcR;

            const float erSideL = (readFrac (erBufL, smErSamples[0]) * 0.44f + readFrac (erBufR, smErSamples[1]) * 0.26f) * sideErGain;
            const float erSideR = (readFrac (erBufR, smErSamples[1]) * 0.44f + readFrac (erBufL, smErSamples[0]) * 0.26f) * sideErGain;
            const float erVertL = readFrac (erBufL, smErSamples[2]) * 0.26f * floorErGain + readFrac (erBufR, smErSamples[3]) * 0.22f;
            const float erVertR = readFrac (erBufR, smErSamples[2]) * 0.26f * floorErGain + readFrac (erBufL, smErSamples[3]) * 0.22f;
            const float erBackL = readFrac (erBufL, smErSamples[4]) * 0.22f + readFrac (erBufR, smErSamples[5]) * 0.14f;
            const float erBackR = readFrac (erBufR, smErSamples[5]) * 0.22f + readFrac (erBufL, smErSamples[4]) * 0.14f;

            float er2L = (readFrac (erBufL, smEr2Samples[0]) * 0.22f
                        + readFrac (erBufR, smEr2Samples[1]) * 0.18f
                        + readFrac (erBufL, smEr2Samples[2]) * 0.20f
                        + readFrac (erBufR, smEr2Samples[4]) * 0.18f
                        + readFrac (erBufL, smEr2Samples[6]) * 0.15f) * wallRef2;

            float er2R = (readFrac (erBufR, smEr2Samples[1]) * 0.22f
                        + readFrac (erBufL, smEr2Samples[0]) * 0.18f
                        + readFrac (erBufR, smEr2Samples[3]) * 0.20f
                        + readFrac (erBufL, smEr2Samples[5]) * 0.18f
                        + readFrac (erBufR, smEr2Samples[7]) * 0.15f) * wallRef2;

            er2DampLpL = er2L * oneMinusEr2Damp + er2DampLpL * er2DampCoeff;
            er2DampLpR = er2R * oneMinusEr2Damp + er2DampLpR * er2DampCoeff;
            er2L = er2DampLpL;
            er2R = er2DampLpR;

            float erFullL = (erSideL + erVertL + erBackL) * wallRef + er2L;
            float erFullR = (erSideR + erVertR + erBackR) * wallRef + er2R;

            erDampLpL = erFullL * oneMinusErDamp + erDampLpL * erDampCoeff;
            erDampLpR = erFullR * oneMinusErDamp + erDampLpR * erDampCoeff;
            const float erL = erDampLpL;
            const float erR = erDampLpR;

            const float erCardL = (erSideL * 0.65f + erVertL * 0.85f + erBackL * 0.25f) * wallRef + er2L * 0.65f;
            const float erCardR = (erSideR * 0.65f + erVertR * 0.85f + erBackR * 0.25f) * wallRef + er2R * 0.65f;
            const float erFig8L = (erSideL * 1.25f + erVertL * 0.45f + erBackL * 0.80f) * wallRef + er2L * 1.05f;
            const float erFig8R = (erSideR * 1.25f + erVertR * 0.45f + erBackR * 0.80f) * wallRef + er2R * 1.05f;

            float fdnInL = srcL + erL * 0.36f;
            float fdnInR = srcR + erR * 0.36f;
            roomDiffuser.processStereo (fdnInL, fdnInR, roomDiffAmt);

            float fdnL = 0.0f, fdnR = 0.0f;
            roomFdn.processStereo (fdnInL, fdnInR, fdnL, fdnR);

            float mainL = 0.0f, mainR = 0.0f;
            float ambL  = 0.0f, ambR  = 0.0f;

            // ATRIL 1: STAGE CLOSE
            if (smGain[0] > 0.0005f)
            {
                const float g = smGain[0] * smDirWeight[0];
                const float yDist = smMicY[0];
                const float dirW = juce::jmap (yDist, 0.0f, 1.0f, 0.98f, 0.32f);
                const float ambW = juce::jmap (yDist, 0.0f, 1.0f, mainCloseAmbFloor, 0.72f) * smAmbWeight[0];

                float dirL = mainProxShelf.processSample (0, readFrac (erBufL, smDelay[0]));
                float dirR = mainProxShelf.processSample (1, readFrac (erBufR, smDelay[0]));

                const float mainAirCoeff = yDist * mainAirMaxCoeff;
                mainAirLpL = dirL * (1.0f - mainAirCoeff) + mainAirLpL * mainAirCoeff;
                mainAirLpR = dirR * (1.0f - mainAirCoeff) + mainAirLpR * mainAirCoeff;
                dirL = mainAirLpL;
                dirR = mainAirLpR;

                const float latScale = juce::jmap (yDist, 0.0f, 1.0f, wLive ? 0.22f : 0.05f, 0.45f);
                const float latL = readFrac (erBufL, smWallDelayL[0]) * smWallGainL[0] * latScale;
                const float latR = readFrac (erBufR, smWallDelayR[0]) * smWallGainR[0] * latScale;

                float sL = dirL * dirW + latL + (erCardL * 0.72f + fdnL * 0.46f) * ambW;
                float sR = dirR * dirW + latR + (erCardR * 0.72f + fdnR * 0.46f) * ambW;

                sL = mainMicVoice.processSample (0, sL);
                sR = mainMicVoice.processSample (1, sR);

                if (! cfg.mainStereo)
                    sL = sR = 0.5f * (sL + sR);

                mainL += sL * smPanL[0] * g;
                mainR += sR * smPanR[0] * g;
            }

            // ATRIL 2: FOH PAIR (ORTF Estéreo)
            if (smGain[1] > 0.0005f)
            {
                const float g = smGain[1] * 0.85f * smDirWeight[1];
                const float yDist = smMicY[1];
                const float fig8DirW = juce::jmap (yDist, 0.0f, 1.0f, 0.76f, 0.16f);
                const float fig8AmbW = juce::jmap (yDist, 0.0f, 1.0f, 0.26f, 0.95f) * smAmbWeight[1];

                float dirL = readFrac (erBufL, smDelay[1]);
                float dirR = readFrac (erBufR, smDelay[1]);

                const float pairAirCoeff = juce::jmap (yDist, 0.0f, 1.0f, 0.0f, pairAirMaxCoeff);
                airLpL = dirL * (1.0f - pairAirCoeff) + airLpL * pairAirCoeff;
                airLpR = dirR * (1.0f - pairAirCoeff) + airLpR * pairAirCoeff;
                dirL = airLpL;
                dirR = airLpR;

                const float midDir  = 0.5f * (dirL + dirR);
                const float sideDir = 0.5f * (dirL - dirR) * juce::jmap (pairW, 0.0f, 1.5f, 0.5f, 1.25f);
                const float pL = (midDir + sideDir) * fig8DirW;
                const float pR = (midDir - sideDir) * fig8DirW;

                const float latScale = juce::jmap (yDist, 0.0f, 1.0f, 0.35f, 1.15f);
                const float latL = readFrac (erBufL, smWallDelayL[1]) * smWallGainL[1] * latScale;
                const float latR = readFrac (erBufR, smWallDelayR[1]) * smWallGainR[1] * latScale;

                float rL = latL + (erFig8L * 0.78f + fdnL * 0.92f) * fig8AmbW;
                float rR = latR + (erFig8R * 0.78f + fdnR * 0.92f) * fig8AmbW;

                if (cfg.phaseSafe)
                {
                    rL = pairDecorL2.processSample (pairDecorL.processSample (midPhaseHpf.processSample (0, rL)));
                    rR = pairDecorR2.processSample (pairDecorR.processSample (midPhaseHpf.processSample (1, rR)));
                }

                const float rMid  = 0.5f * (rL + rR);
                const float rSide = 0.5f * (rL - rR) * pairW;
                const float pairL = pL + (rMid + rSide);
                const float pairR = pR + (rMid - rSide);

                ambL += pairL * smPanL[1] * g;
                ambR += pairR * smPanR[1] * g;
            }

            // ATRIL 3: SHOTGUN L
            if (smGain[2] > 0.0005f)
            {
                const float g = smGain[2] * 0.82f * smDirWeight[2];
                const float yDist = smMicY[2];
                const float farDirW = juce::jmap (yDist, 0.0f, 1.0f, 0.72f, 0.22f);
                const float farAmbW = juce::jmap (yDist, 0.0f, 1.0f, 0.24f, 1.05f) * smAmbWeight[2];
                const float modL = cfg.phaseSafe ? 0.0f : (AnalogDspFast::fastSin (lfoPhaseL) * modDepthSamps);
                const float dFarL = smDelay[2] + modL;

                float dirMonoL = 0.65f * readFrac (erBufL, dFarL) + 0.35f * readFrac (erBufR, dFarL);
                const float farAirCoeff = juce::jmap (yDist, 0.0f, 1.0f, 0.0f, airMaxCoeff);
                farAirLpL = dirMonoL * (1.0f - farAirCoeff) + farAirLpL * farAirCoeff;
                dirMonoL = farAirLpL;

                const float latScale = juce::jmap (yDist, 0.0f, 1.0f, 0.35f, 1.0f);
                const float latL = (readFrac (erBufL, smWallDelayL[2]) * smWallGainL[2]
                                 + readFrac (erBufR, smWallDelayR[2]) * smWallGainR[2] * 0.55f) * latScale;
                float rL = latL + (erL * 0.76f + fdnL * 0.96f) * farAmbW;

                if (cfg.phaseSafe)
                    rL = farLDecor2.processSample (farLDecor.processSample (airPhaseHpf.processSample (0, rL)));

                const float capsuleL = dirMonoL * farDirW + rL;
                ambL += capsuleL * smPanL[2] * g;
                ambR += capsuleL * smPanR[2] * g;
            }

            // ATRIL 4: SHOTGUN R
            if (smGain[3] > 0.0005f)
            {
                const float g = smGain[3] * 0.82f * smDirWeight[3];
                const float yDist = smMicY[3];
                const float farDirW = juce::jmap (yDist, 0.0f, 1.0f, 0.72f, 0.22f);
                const float farAmbW = juce::jmap (yDist, 0.0f, 1.0f, 0.24f, 1.05f) * smAmbWeight[3];
                const float modR = cfg.phaseSafe ? 0.0f : (AnalogDspFast::fastSin (lfoPhaseR) * modDepthSamps);
                const float dFarR = smDelay[3] + modR;

                float dirMonoR = 0.35f * readFrac (erBufL, dFarR) + 0.65f * readFrac (erBufR, dFarR);
                const float farAirCoeff = juce::jmap (yDist, 0.0f, 1.0f, 0.0f, airMaxCoeff);
                farAirLpR = dirMonoR * (1.0f - farAirCoeff) + farAirLpR * farAirCoeff;
                dirMonoR = farAirLpR;

                const float latScale = juce::jmap (yDist, 0.0f, 1.0f, 0.35f, 1.0f);
                const float latR = (readFrac (erBufR, smWallDelayR[3]) * smWallGainR[3]
                                 + readFrac (erBufL, smWallDelayL[3]) * smWallGainL[3] * 0.55f) * latScale;
                float rR = latR + (erR * 0.76f + fdnR * 0.96f) * farAmbW;

                if (cfg.phaseSafe)
                    rR = farRDecor2.processSample (farRDecor.processSample (deccaPhaseHpf.processSample (1, rR)));

                const float capsuleR = dirMonoR * farDirW + rR;
                ambL += capsuleR * smPanL[3] * g;
                ambR += capsuleR * smPanR[3] * g;
            }

            const float absAmbL = std::abs (ambL);
            const float absAmbR = std::abs (ambR);
            ambTransFastL = transFastCoeff * absAmbL + oneMinusTransF * ambTransFastL;
            ambTransSlowL = transSlowCoeff * absAmbL + oneMinusTransS * ambTransSlowL;
            ambTransFastR = transFastCoeff * absAmbR + oneMinusTransF * ambTransFastR;
            ambTransSlowR = transSlowCoeff * absAmbR + oneMinusTransS * ambTransSlowR;

            const float excessL = std::max (0.0f, ambTransFastL - ambTransSlowL);
            const float excessR = std::max (0.0f, ambTransFastR - ambTransSlowR);
            ambL /= (1.0f + excessL * 1.45f);
            ambR /= (1.0f + excessR * 1.45f);

            roomWetCleaner.processStereo (ambL, ambR, dryRef);

            ambL = ambMicVoice.processSample (0, ambL);
            ambR = ambMicVoice.processSample (1, ambR);

            ambL = roomAirTailShelf.processSample (0, roomHighShelf.processSample (0, roomMidPeak.processSample (0,
                   roomLowShelf.processSample (0, roomBoomDip.processSample (0, roomSubHpf.processSample (0, ambL))))));
            ambR = roomAirTailShelf.processSample (1, roomHighShelf.processSample (1, roomMidPeak.processSample (1,
                   roomLowShelf.processSample (1, roomBoomDip.processSample (1, roomSubHpf.processSample (1, ambR))))));

            if (cfg.deMudOn)
            {
                ambL = deMudDip.processSample (0, deMudHpf.processSample (0, ambL));
                ambR = deMudDip.processSample (1, deMudHpf.processSample (1, ambR));
            }

            if (cfg.roomParallelCrush && cfg.roomParallelAmt > 0.001f)
                roomAmbComp.processStereoSample (ambL, ambR, cfg.roomParallelAmt, dummyGr);

            const float mixL = (mainL + ambL) * smSumNorm;
            const float mixR = (mainR + ambR) * smSumNorm;

            left[i]  = mixL * polaritySign * reMicUnityMakeup;
            right[i] = mixR * polaritySign * reMicUnityMakeup;

            erWritePos = (erWritePos + 1) & erMask;
        }
    }

    void processChamber (const juce::AudioBuffer<float>& feedBuffer,
                         juce::AudioBuffer<float>& outputBuffer,
                         juce::AudioBuffer<float>& scratchBuffer,
                         bool enabled, int chamberIdx, float sendMix,
                         float decayNorm, float preDelayMs, float stereoWidth,
                         bool deMudOn, bool chamberParallelCrush, float parallelAmt)
    {
        if (! enabled || sendMix <= 0.001f || feedBuffer.getNumChannels() < 2 || outputBuffer.getNumChannels() < 2)
        {
            if (wasChamberActive)
            {
                resetChamberState();
                wasChamberActive = false;
            }
            return;
        }
        wasChamberActive = true;

        const int numSamples = outputBuffer.getNumSamples();
        if (scratchBuffer.getNumChannels() < 2 || scratchBuffer.getNumSamples() < numSamples)
            scratchBuffer.setSize (2, numSamples, false, false, true);

        scratchBuffer.copyFrom (0, 0, feedBuffer, 0, 0, numSamples);
        scratchBuffer.copyFrom (1, 0, feedBuffer, 1, 0, numSamples);

        const float targetDelaySamples = std::clamp (preDelayMs * 0.001f * static_cast<float> (sr), 0.0f, 65530.0f);
        if (! preDelayInitialized)
        {
            smPreDelaySamples = targetDelaySamples;
            preDelayInitialized = true;
        }

        {
            auto* pL = scratchBuffer.getWritePointer (0);
            auto* pR = scratchBuffer.getWritePointer (1);
            for (int i = 0; i < numSamples; ++i)
            {
                smPreDelaySamples += smoothCoeff * (targetDelaySamples - smPreDelaySamples);
                preDelay.setDelay (smPreDelaySamples);
                preDelay.pushSample (0, pL[i]);
                pL[i] = preDelay.popSample (0);
                preDelay.pushSample (1, pR[i]);
                pR[i] = preDelay.popSample (1);
            }
        }

        if (chamberIdx == 4 && customIRLoaded.load())
        {
            juce::dsp::AudioBlock<float> block (scratchBuffer.getArrayOfWritePointers(), 2, static_cast<size_t> (numSamples));
            juce::dsp::ProcessContextReplacing<float> ctx (block);
            customConvolver.process (ctx);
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
            for (int i = 0; i < numSamples; ++i)
            {
                float spkMono = 0.5f * (chL[i] + chR[i]);
                spkMono = chamberVoicePeak.processSample (0, chamberInLpf.processSample (0, chamberInHpf.processSample (0, spkMono)));
                spkMono = AnalogDspFast::fastTanh (spkMono * 1.12f) * 0.90f;

                chErBuf[chErWritePos] = spkMono;

                const float erChL = readChEr (tapL[0]) * 0.36f - readChEr (tapL[1]) * 0.28f
                                  + readChEr (tapL[2]) * 0.22f - readChEr (tapL[3]) * 0.16f;
                const float erChR = readChEr (tapR[0]) * 0.36f + readChEr (tapR[1]) * 0.28f
                                  - readChEr (tapR[2]) * 0.22f + readChEr (tapR[3]) * 0.16f;

                float inL = spkMono * 0.65f + erChL * 0.72f;
                float inR = spkMono * 0.65f + erChR * 0.72f;

                chamberDiffuser.processStereo (inL, inR, chamberDiff[idx]);

                float outL = 0.0f, outR = 0.0f;
                chamberFdn.processStereo (inL, inR, outL, outR);
                chL[i] = outL + erChL * 0.24f;
                chR[i] = outR + erChR * 0.24f;

                chErWritePos = (chErWritePos + 1) & chErMask;
            }
        }

        const auto* fL = feedBuffer.getReadPointer (0);
        const auto* fR = feedBuffer.getReadPointer (1);
        auto* sL = scratchBuffer.getWritePointer (0);
        auto* sR = scratchBuffer.getWritePointer (1);
        auto* mL = outputBuffer.getWritePointer (0);
        auto* mR = outputBuffer.getWritePointer (1);
        float dummyGr = 0.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            const float dryRef = 0.5f * (std::abs (fL[i]) + std::abs (fR[i]));
            float cL = chamberBoomDip.processSample (0, chamberSubHpf.processSample (0, sL[i]));
            float cR = chamberBoomDip.processSample (1, chamberSubHpf.processSample (1, sR[i]));

            chamberWetCleaner.processStereo (cL, cR, dryRef);

            if (deMudOn)
            {
                cL = chamberDeMudDip.processSample (0, chamberDeMudHpf.processSample (0, cL));
                cR = chamberDeMudDip.processSample (1, chamberDeMudHpf.processSample (1, cR));
            }
            if (chamberParallelCrush && parallelAmt > 0.001f)
                chamberAmbComp.processStereoSample (cL, cR, parallelAmt, dummyGr);

            const float mid  = 0.5f * (cL + cR);
            const float side = 0.5f * (cL - cR) * stereoWidth;
            mL[i] += (mid + side) * sendMix;
            mR[i] += (mid - side) * sendMix;
        }
    }

private:
    inline float readFrac (const std::vector<float>& buf, float delaySamples) const noexcept
    {
        const float d = std::clamp (delaySamples, 0.0f, static_cast<float> (erBufSize - 4));
        const auto dInt = static_cast<size_t> (d);
        const float frac = d - static_cast<float> (dInt);
        const size_t idx0 = (erWritePos - dInt) & erMask;
        const size_t idx1 = (idx0 - 1) & erMask;
        return buf[idx0] * (1.0f - frac) + buf[idx1] * frac;
    }

    inline float readChEr (float delaySamples) const noexcept
    {
        const float d = std::clamp (delaySamples, 0.0f, static_cast<float> (chErBufSize - 4));
        const auto dInt = static_cast<size_t> (d);
        const float frac = d - static_cast<float> (dInt);
        const size_t idx0 = (chErWritePos - dInt) & chErMask;
        const size_t idx1 = (idx0 - 1) & chErMask;
        return chErBuf[idx0] * (1.0f - frac) + chErBuf[idx1] * frac;
    }

    double sr = 44100.0;
    float srScale44k = 1.0f;
    size_t erBufSize = 32768, erMask = 32767, erWritePos = 0;
    std::vector<float> erBufL, erBufR;

    size_t chErBufSize = 8192, chErMask = 8191, chErWritePos = 0;
    std::vector<float> chErBuf;

    float mainAirLpL = 0.0f, mainAirLpR = 0.0f;
    float airLpL = 0.0f, airLpR = 0.0f;
    float farAirLpL = 0.0f, farAirLpR = 0.0f;
    float erDampLpL = 0.0f, erDampLpR = 0.0f;
    float er2DampLpL = 0.0f, er2DampLpR = 0.0f;

    float transFastCoeff = 0.01f, transSlowCoeff = 0.001f;
    float ambTransFastL = 0.0f, ambTransFastR = 0.0f;
    float ambTransSlowL = 0.0f, ambTransSlowR = 0.0f;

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
    std::array<float, 6> smErSamples {};
    std::array<float, 8> smEr2Samples {};

    FirstOrderAllPass pairDecorL, pairDecorL2, pairDecorR, pairDecorR2;
    FirstOrderAllPass farLDecor, farLDecor2, farRDecor, farRDecor2;
    FirstOrderAllPass ensSpreadL, ensSpreadR;
    StereoAllPassDiffuser roomDiffuser, chamberDiffuser;
    WetDynamicCleaner roomWetCleaner, chamberWetCleaner;
    StereoBiquad mainMicVoice, ambMicVoice;
    StereoBiquad midPhaseHpf, airPhaseHpf, deccaPhaseHpf, mainProxShelf;
    StereoBiquad roomLowShelf, roomMidPeak, roomHighShelf, roomAirTailShelf;
    StereoBiquad roomBoomDip, roomSubHpf, deMudHpf, deMudDip;
    StereoBiquad chamberInHpf, chamberInLpf, chamberVoicePeak;
    StereoBiquad chamberBoomDip, chamberSubHpf, chamberDeMudHpf, chamberDeMudDip;
    HadamardFDN roomFdn, chamberFdn;
    VintageCompressor roomAmbComp, chamberAmbComp;

    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> preDelay { 65536 };
    juce::dsp::Convolution customConvolver;
    std::atomic<bool> customIRLoaded { false };
    juce::String loadedIRName { "No IR Loaded" };
};
