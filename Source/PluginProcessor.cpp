#include "PluginProcessor.h"
#include "PluginEditor.h"

ShangriLiveStudioProcessor::ShangriLiveStudioProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout ShangriLiveStudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "mode", "Mode", juce::StringArray { "Reverb", "Live Stage" }, 1));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "chainOrder", "Routing", juce::StringArray {
            "EQ-Comp -> Stage / FX",
            "Comp-EQ -> Stage / FX",
            "Stage -> EQ-Comp -> FX",
            "Stage -> Comp-EQ -> FX",
            "Stage / FX -> Comp-EQ"
        }, 0));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("phaseAlign", "Phase Safe Auto-Align", true));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("phaseInvert", "Polarity Invert", false));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("hqMode", "Mixing 4x HQ (OFF = Tracking 0ms)", true));

    // Live Concert FX (Slapback / Throw Delay paralelo independiente del Stage)
    p.push_back (std::make_unique<juce::AudioParameterBool> ("liveFxOn", "Live Concert FX ON", false));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "liveFxMode", "Concert FX Mode", juce::StringArray {
            "Vocal Slap", "Arena Throw", "Slap + Throw"
        }, 2));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "liveFxTone", "Concert FX Tone", juce::StringArray {
            "Tape / Warm", "PA Horn", "Bright Air"
        }, 1));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("liveFxTime", "Slap Time (ms)", 45.0f, 160.0f, 92.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("liveFxMix",  "FX Blend",        0.0f,   1.0f,  0.32f));

    // Recinto 3D, 7 Fuentes, Estéreo, DE-MUD y AIR / TAIL
    p.push_back (std::make_unique<juce::AudioParameterBool> ("roomOn", "Stage Power", true));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("roomDeMud", "Stage De-Mud", false));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("mainStereo", "Stage Close Stereo", false));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("pairSpread", "FOH Pair Width", 0.0f, 1.5f, 1.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("roomAirTail", "Venue Air / Tail", 0.0f, 1.0f, 0.40f));

    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "source", "Source", juce::StringArray {
            "Vocals", "Drums", "Ensemble", "PA / Monitors",
            "Guitar Cab (Mono)", "Guitar Cab (Stereo)", "Bass Amp (Low End)"
        }, 0));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "monitorType", "PA / Monitor", juce::StringArray { "Altec Main", "NS-10 Nearfield", "JBL PA Wedge" }, 2));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "room", "Live Venue", juce::StringArray { "Venue (Club)", "Concert Hall", "Stadium" }, 0));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "walls", "Acoustics", juce::StringArray { "Crowd / Damped", "Live / Empty Hall" }, 1));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "eqTubeModel", "Console Preamp", juce::StringArray {
            "Neve Class-A", "Pultec 12AX7", "API 2520", "SSL Clean"
        }, 0));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("consoleDrive", "Console Drive", 0.0f, 1.0f, 0.20f));

    // 4 Atriles: 1:STAGE CLOSE, 2:FOH PAIR, 3:SHOTGUN L, 4:SHOTGUN R
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic1X", "Stage Close X", -1.0f, 1.0f,  0.00f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic1Y", "Stage Close Y",  0.0f, 1.0f,  0.16f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic1Gain", "Stage Close Level", 0.0f, 1.5f, 1.00f));

    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic2X", "FOH Pair X",  -1.0f, 1.0f, -0.28f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic2Y", "FOH Pair Y",   0.0f, 1.0f,  0.52f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic2Gain", "FOH Pair Level", 0.0f, 1.5f, 0.30f));

    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic3X", "Shotgun L X", -1.0f, 1.0f, -0.58f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic3Y", "Shotgun L Y",  0.0f, 1.0f,  0.80f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic3Gain", "Shotgun L Level", 0.0f, 1.5f, 0.00f));

    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic4X", "Shotgun R X", -1.0f, 1.0f,  0.58f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic4Y", "Shotgun R Y",  0.0f, 1.0f,  0.80f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic4Gain", "Shotgun R Level", 0.0f, 1.5f, 0.00f));

    // Cámaras / IR
    p.push_back (std::make_unique<juce::AudioParameterBool> ("chamberOn", "Chamber Power", true));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "chamberType", "Chamber", juce::StringArray {
            "Chamber 1 (Bright)", "Chamber 3 (Classic)", "Chamber 5 (Deep)", "Chamber 8 (Dense)", "Custom WAV IR"
        }, 1));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("chamberMix", "Chamber Send", 0.0f, 1.0f, 0.18f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("chamberDecay", "Chamber Decay", 0.15f, 1.0f, 0.72f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("chamberPreDelay", "Pre-Delay (ms)", 0.0f, 150.0f, 24.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("chamberWidth", "Chamber Width", 0.0f, 1.5f, 1.0f));

    // Ecualizador de Consola FOH
    p.push_back (std::make_unique<juce::AudioParameterBool> ("eqOn", "EQ Power", true));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "eqType", "EQ Model", juce::StringArray {
            "Neve 1073 (British)", "Pultec EQP-1A (Tube)", "API 550A (Punch)", "SSL 4000E (Clean)"
        }, 0));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("eqHpf", "HPF (Hz)", 20.0f, 300.0f, 20.0f));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "eqLowFreq", "Low Freq", juce::StringArray { "60 Hz", "110 Hz", "220 Hz" }, 1));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("eqLow", "Low (dB)", -12.0f, 12.0f, 0.0f));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "eqMidFreq", "Mid Freq", juce::StringArray { "700 Hz", "1.6 kHz", "3.2 kHz", "4.8 kHz" }, 1));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("eqMid", "Mid (dB)", -12.0f, 12.0f, 0.0f));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "eqHighFreq", "High Freq", juce::StringArray { "10 kHz", "12 kHz", "16 kHz" }, 1));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("eqHigh", "High (dB)", -12.0f, 12.0f, 0.0f));

    // Compresor Principal + Compresor Paralelo
    p.push_back (std::make_unique<juce::AudioParameterBool> ("compOn", "Compressor Power", true));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "compType", "Comp Model", juce::StringArray {
            "1176LN (FET)", "LA-2A (Opto)", "Mastering (Tube)"
        }, 0));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("compThresh", "Threshold (dB)", -40.0f, 0.0f, -16.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("compMix", "Comp Mix", 0.0f, 1.0f, 1.0f));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("compScLink", "SC Stereo Link", true));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("compScFilter", "SC HPF Filter", false));

    p.push_back (std::make_unique<juce::AudioParameterBool> ("parCompOn", "Parallel Comp ON", false));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("parCompAmt", "Parallel Blend", 0.0f, 1.0f, 0.35f));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "parCompRoute", "Parallel Target", juce::StringArray { "All Bus", "Stage Mics", "Chamber" }, 1));

    // Master Output
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("outputGain", "Output (dB)", -18.0f, 12.0f, 0.0f));

    return { p.begin(), p.end() };
}

void ShangriLiveStudioProcessor::loadCustomIR (const juce::File& file)
{
    if (! file.existsAsFile()) return;
    acousticEngine.loadCustomImpulseResponse (file);
    apvts.state.setProperty ("customIRPath", file.getFullPathName(), nullptr);
}

void ShangriLiveStudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;

    monitorVoicing.prepare (sampleRate);
    cabVoicing.prepare (sampleRate);

    liveConcertFX.prepare (sampleRate);
    consoleChain.prepare (sampleRate, samplesPerBlock);
    acousticEngine.prepare (sampleRate, samplesPerBlock);
    chamberScratch.setSize (2, std::max (1, samplesPerBlock));
    dryTapBuffer.setSize   (2, std::max (1, samplesPerBlock));

    smoothedOutGain.reset (sampleRate, 0.020);
    smoothedOutGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("outputGain")->load()));

    const bool hqMode = apvts.getRawParameterValue ("hqMode")->load() >= 0.5f;
    lastHqMode = hqMode;
    setLatencySamples (hqMode ? consoleChain.getOversampledLatencySamples() : 0);

    updateFiltersAndChain (true);
}

void ShangriLiveStudioProcessor::releaseResources() {}

bool ShangriLiveStudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    const auto inSet = layouts.getMainInputChannelSet();
    return inSet == juce::AudioChannelSet::stereo() || inSet == juce::AudioChannelSet::mono();
}

void ShangriLiveStudioProcessor::updateFiltersAndChain (bool force)
{
    const int srcIdx   = static_cast<int> (apvts.getRawParameterValue ("source")->load());
    const int monIdx   = static_cast<int> (apvts.getRawParameterValue ("monitorType")->load());
    const float drvAmt = apvts.getRawParameterValue ("consoleDrive")->load();

    const float mic1X = apvts.getRawParameterValue ("mic1X")->load();
    const float mic1Y = apvts.getRawParameterValue ("mic1Y")->load();
    const float offAxisAngle = std::atan2 (std::abs (mic1X), 0.25f + mic1Y);
    const float offAxisNorm  = std::clamp (offAxisAngle / (juce::MathConstants<float>::pi * 0.42f), 0.0f, 1.0f);

    if (force || srcIdx != lastSrcIdx || monIdx != lastMonIdx
        || std::abs (drvAmt - lastDrvAmt) > 0.002f || std::abs (offAxisNorm - lastOffAxis) > 0.01f)
    {
        monitorVoicing.configure (srcIdx == 3, monIdx, drvAmt, offAxisNorm);
        cabVoicing.configure (srcIdx, drvAmt, offAxisNorm);
        lastSrcIdx  = srcIdx;
        lastMonIdx  = monIdx;
        lastDrvAmt  = drvAmt;
        lastOffAxis = offAxisNorm;
    }

    const int eqType      = static_cast<int> (apvts.getRawParameterValue ("eqType")->load());
    const int tubeModel   = static_cast<int> (apvts.getRawParameterValue ("eqTubeModel")->load());
    const float hpf       = apvts.getRawParameterValue ("eqHpf")->load();
    const int lowFreqIdx  = static_cast<int> (apvts.getRawParameterValue ("eqLowFreq")->load());
    const float low       = apvts.getRawParameterValue ("eqLow")->load();
    const int midFreqIdx  = static_cast<int> (apvts.getRawParameterValue ("eqMidFreq")->load());
    const float mid       = apvts.getRawParameterValue ("eqMid")->load();
    const int highFreqIdx = static_cast<int> (apvts.getRawParameterValue ("eqHighFreq")->load());
    const float high      = apvts.getRawParameterValue ("eqHigh")->load();

    if (force || eqType != lastEqType || tubeModel != lastTubeModel
        || lowFreqIdx != lastLowF || midFreqIdx != lastMidF || highFreqIdx != lastHighF
        || std::abs (hpf - lastHpf) > 0.05f || std::abs (low - lastLow) > 0.01f
        || std::abs (mid - lastMid) > 0.01f || std::abs (high - lastHigh) > 0.01f)
    {
        consoleChain.updateEq (eqType, hpf, lowFreqIdx, low, midFreqIdx, mid, highFreqIdx, high, false, tubeModel);
        lastEqType = eqType; lastTubeModel = tubeModel;
        lastLowF = lowFreqIdx; lastMidF = midFreqIdx; lastHighF = highFreqIdx;
        lastHpf = hpf; lastLow = low; lastMid = mid; lastHigh = high;
    }

    const int compType  = static_cast<int> (apvts.getRawParameterValue ("compType")->load());
    const float thresh  = apvts.getRawParameterValue ("compThresh")->load();
    const bool scLink   = apvts.getRawParameterValue ("compScLink")->load() >= 0.5f;
    const bool scFilter = apvts.getRawParameterValue ("compScFilter")->load() >= 0.5f;

    if (force || compType != lastCompType || std::abs (thresh - lastThresh) > 0.02f
        || scLink != lastScLink || scFilter != lastScFilter)
    {
        consoleChain.configureComps (compType, thresh, scFilter, scLink);
        lastCompType = compType; lastThresh = thresh;
        lastScLink = scLink; lastScFilter = scFilter;
    }
}

void ShangriLiveStudioProcessor::processSourceVoicingStage (juce::AudioBuffer<float>& buffer, bool roomOn)
{
    if (! roomOn) return;
    monitorVoicing.processBuffer (buffer);
    cabVoicing.processBuffer (buffer);
}

void ShangriLiveStudioProcessor::processRoomStage (juce::AudioBuffer<float>& buffer, int modeIdx, bool roomOn)
{
    if (! roomOn)
    {
        acousticEngine.notifyRoomBypassed();
        if (modeIdx == 0)
            buffer.clear();
        return;
    }

    const int sourceIdx = static_cast<int> (apvts.getRawParameterValue ("source")->load());
    const bool parOn    = apvts.getRawParameterValue ("parCompOn")->load() >= 0.5f;
    const int parRoute  = static_cast<int> (apvts.getRawParameterValue ("parCompRoute")->load());
    const float parAmt  = apvts.getRawParameterValue ("parCompAmt")->load();

    MultiMicRoomConfig cfg;
    cfg.modeIdx           = modeIdx;
    cfg.sourceIdx         = sourceIdx;
    cfg.roomIdx           = static_cast<int> (apvts.getRawParameterValue ("room")->load());
    cfg.wallsLive         = static_cast<int> (apvts.getRawParameterValue ("walls")->load());
    cfg.phaseSafe         = apvts.getRawParameterValue ("phaseAlign")->load() >= 0.5f;
    cfg.phaseInvert       = apvts.getRawParameterValue ("phaseInvert")->load() >= 0.5f;
    cfg.mainStereo        = apvts.getRawParameterValue ("mainStereo")->load() >= 0.5f;
    cfg.deMudOn           = apvts.getRawParameterValue ("roomDeMud")->load() >= 0.5f;
    cfg.soloStandIdx      = soloStandIndex.load();
    cfg.pairSpread        = apvts.getRawParameterValue ("pairSpread")->load();
    cfg.roomAirTail       = apvts.getRawParameterValue ("roomAirTail")->load();
    cfg.roomParallelCrush = parOn && (parRoute == 1);
    cfg.roomParallelAmt   = parAmt;

    cfg.micX    = { apvts.getRawParameterValue ("mic1X")->load(), apvts.getRawParameterValue ("mic2X")->load(),
                    apvts.getRawParameterValue ("mic3X")->load(), apvts.getRawParameterValue ("mic4X")->load() };
    cfg.micY    = { apvts.getRawParameterValue ("mic1Y")->load(), apvts.getRawParameterValue ("mic2Y")->load(),
                    apvts.getRawParameterValue ("mic3Y")->load(), apvts.getRawParameterValue ("mic4Y")->load() };
    cfg.micGain = { apvts.getRawParameterValue ("mic1Gain")->load(), apvts.getRawParameterValue ("mic2Gain")->load(),
                    apvts.getRawParameterValue ("mic3Gain")->load(), apvts.getRawParameterValue ("mic4Gain")->load() };

    acousticEngine.processMultiMicRoom (buffer, cfg);
}

void ShangriLiveStudioProcessor::processConsoleStage (juce::AudioBuffer<float>& buffer, bool speakerBreakup, bool hqMode)
{
    const int order     = static_cast<int> (apvts.getRawParameterValue ("chainOrder")->load());
    const bool parOn    = apvts.getRawParameterValue ("parCompOn")->load() >= 0.5f;
    const int parRoute  = static_cast<int> (apvts.getRawParameterValue ("parCompRoute")->load());

    OversampledConsoleChain::ChainSettings s;
    s.hqOversampling = hqMode;
    s.routingOrder   = (order == 1 || order == 3 || order == 4) ? 1 : 0;
    s.eqOn           = apvts.getRawParameterValue ("eqOn")->load() >= 0.5f;
    s.compOn         = apvts.getRawParameterValue ("compOn")->load() >= 0.5f;
    s.compMix        = apvts.getRawParameterValue ("compMix")->load();
    s.parallelOn     = parOn && (parRoute == 0);
    s.parallelAmount = apvts.getRawParameterValue ("parCompAmt")->load();
    s.tubeCircuit    = static_cast<int> (apvts.getRawParameterValue ("eqTubeModel")->load());
    s.tubeDrive      = apvts.getRawParameterValue ("consoleDrive")->load();
    s.speakerBreakup = speakerBreakup;

    consoleChain.processBlock (buffer, s);
}

void ShangriLiveStudioProcessor::processLiveFxStage (const juce::AudioBuffer<float>& feedBuffer,
                                                     juce::AudioBuffer<float>& outputBuffer)
{
    const bool fxOn    = apvts.getRawParameterValue ("liveFxOn")->load() >= 0.5f;
    const int fxMode   = static_cast<int> (apvts.getRawParameterValue ("liveFxMode")->load());
    const int fxTone   = static_cast<int> (apvts.getRawParameterValue ("liveFxTone")->load());
    const float fxTime = apvts.getRawParameterValue ("liveFxTime")->load();
    const float fxMix  = apvts.getRawParameterValue ("liveFxMix")->load();

    float extraDelayMs = 0.0f;
    const int modeIdx  = static_cast<int> (apvts.getRawParameterValue ("mode")->load());
    const int order    = static_cast<int> (apvts.getRawParameterValue ("chainOrder")->load());
    const bool roomOn  = apvts.getRawParameterValue ("roomOn")->load() >= 0.5f;
    const bool phaseOk = apvts.getRawParameterValue ("phaseAlign")->load() >= 0.5f;
    const bool hqMode  = apvts.getRawParameterValue ("hqMode")->load() >= 0.5f;
    const int soloIdx  = soloStandIndex.load();

    const bool mainActive = roomOn && (modeIdx == 1)
                            && (apvts.getRawParameterValue ("mic1Gain")->load() > 0.005f)
                            && (soloIdx < 0 || soloIdx == 0);
    if (mainActive && ! phaseOk)
    {
        extraDelayMs += AcousticEngine::computeMainDirectDelayMs (
            static_cast<int> (apvts.getRawParameterValue ("room")->load()),
            apvts.getRawParameterValue ("mic1X")->load(),
            apvts.getRawParameterValue ("mic1Y")->load());
    }
    if ((order == 2 || order == 3) && hqMode && currentSampleRate > 0.0)
    {
        extraDelayMs += (static_cast<float> (consoleChain.getOversampledLatencySamples())
                         / static_cast<float> (currentSampleRate)) * 1000.0f;
    }

    liveConcertFX.processParallel (feedBuffer, outputBuffer, fxOn, fxMode, fxTone, fxTime, fxMix, 0.34f, 0.55f, extraDelayMs);
}

void ShangriLiveStudioProcessor::processChamberStage (const juce::AudioBuffer<float>& feedBuffer,
                                                      juce::AudioBuffer<float>& outputBuffer,
                                                      float extraPreDelayMs)
{
    const bool enabled  = apvts.getRawParameterValue ("chamberOn")->load() >= 0.5f;
    const int chType    = static_cast<int> (apvts.getRawParameterValue ("chamberType")->load());
    const float chMix   = apvts.getRawParameterValue ("chamberMix")->load();
    const float chDec   = apvts.getRawParameterValue ("chamberDecay")->load();
    const float chPre   = apvts.getRawParameterValue ("chamberPreDelay")->load() + extraPreDelayMs;
    const float chWid   = apvts.getRawParameterValue ("chamberWidth")->load();
    const bool parOn    = apvts.getRawParameterValue ("parCompOn")->load() >= 0.5f;
    const int parRoute  = static_cast<int> (apvts.getRawParameterValue ("parCompRoute")->load());
    const float parAmt  = apvts.getRawParameterValue ("parCompAmt")->load();

    acousticEngine.processChamber (feedBuffer, outputBuffer, chamberScratch, enabled, chType, chMix, chDec, chPre, chWid,
                                   false, parOn && (parRoute == 2), parAmt);
}

void ShangriLiveStudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0) return;

    if (getTotalNumInputChannels() == 1 && buffer.getNumChannels() >= 2)
        buffer.copyFrom (1, 0, buffer, 0, 0, numSamples);

    const bool hqMode = apvts.getRawParameterValue ("hqMode")->load() >= 0.5f;
    if (hqMode != lastHqMode)
    {
        lastHqMode = hqMode;
        setLatencySamples (hqMode ? consoleChain.getOversampledLatencySamples() : 0);
    }

    updateFiltersAndChain (false);

    if (buffer.getNumChannels() >= 2)
    {
        const int modeIdx  = static_cast<int> (apvts.getRawParameterValue ("mode")->load());
        const int order    = static_cast<int> (apvts.getRawParameterValue ("chainOrder")->load());
        const bool roomOn  = apvts.getRawParameterValue ("roomOn")->load() >= 0.5f;
        const bool phaseOk = apvts.getRawParameterValue ("phaseAlign")->load() >= 0.5f;
        const int soloIdx  = soloStandIndex.load();

        const bool liveFxActive = (apvts.getRawParameterValue ("liveFxOn")->load() >= 0.5f)
                                  && (apvts.getRawParameterValue ("liveFxMix")->load() > 0.001f);
        const bool chamberActive = (apvts.getRawParameterValue ("chamberOn")->load() >= 0.5f)
                                   && (apvts.getRawParameterValue ("chamberMix")->load() > 0.001f);
        const bool needParallelTap = liveFxActive || chamberActive;
        constexpr bool hasSpeaker = false;

        if (needParallelTap && (dryTapBuffer.getNumChannels() < 2 || dryTapBuffer.getNumSamples() < numSamples))
            dryTapBuffer.setSize (2, numSamples, false, false, true);

        float extraPreDelayMs = 0.0f;
        const bool mainActive = roomOn && (modeIdx == 1)
                                && (apvts.getRawParameterValue ("mic1Gain")->load() > 0.005f)
                                && (soloIdx < 0 || soloIdx == 0);
        if (mainActive && ! phaseOk)
        {
            extraPreDelayMs += AcousticEngine::computeMainDirectDelayMs (
                static_cast<int> (apvts.getRawParameterValue ("room")->load()),
                apvts.getRawParameterValue ("mic1X")->load(),
                apvts.getRawParameterValue ("mic1Y")->load());
        }
        if ((order == 2 || order == 3) && hqMode && currentSampleRate > 0.0)
        {
            extraPreDelayMs += (static_cast<float> (consoleChain.getOversampledLatencySamples())
                                / static_cast<float> (currentSampleRate)) * 1000.0f;
        }

        if (order == 0 || order == 1)
        {
            processConsoleStage (buffer, hasSpeaker, hqMode);
            processSourceVoicingStage (buffer, roomOn);

            if (needParallelTap)
            {
                dryTapBuffer.copyFrom (0, 0, buffer, 0, 0, numSamples);
                dryTapBuffer.copyFrom (1, 0, buffer, 1, 0, numSamples);
            }

            processRoomStage (buffer, modeIdx, roomOn);
            processLiveFxStage (dryTapBuffer, buffer);
            processChamberStage (dryTapBuffer, buffer, extraPreDelayMs);
        }
        else if (order == 2 || order == 3)
        {
            processSourceVoicingStage (buffer, roomOn);

            if (needParallelTap)
            {
                dryTapBuffer.copyFrom (0, 0, buffer, 0, 0, numSamples);
                dryTapBuffer.copyFrom (1, 0, buffer, 1, 0, numSamples);
            }

            processRoomStage (buffer, modeIdx, roomOn);
            processConsoleStage (buffer, hasSpeaker, hqMode);
            processLiveFxStage (dryTapBuffer, buffer);
            processChamberStage (dryTapBuffer, buffer, extraPreDelayMs);
        }
        else
        {
            processSourceVoicingStage (buffer, roomOn);

            if (needParallelTap)
            {
                dryTapBuffer.copyFrom (0, 0, buffer, 0, 0, numSamples);
                dryTapBuffer.copyFrom (1, 0, buffer, 1, 0, numSamples);
            }

            processRoomStage (buffer, modeIdx, roomOn);
            processLiveFxStage (dryTapBuffer, buffer);
            processChamberStage (dryTapBuffer, buffer, extraPreDelayMs);
            processConsoleStage (buffer, hasSpeaker, hqMode);
        }
    }

    const float targetOutGain = juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("outputGain")->load());
    smoothedOutGain.setTargetValue (targetOutGain);
    smoothedOutGain.applyGain (buffer, numSamples);

    const float rms = 0.5f * (buffer.getRMSLevel (0, 0, numSamples)
                            + (buffer.getNumChannels() > 1 ? buffer.getRMSLevel (1, 0, numSamples) : 0.0f));
    outputVuDb.store (juce::Decibels::gainToDecibels (rms + 1e-6f));
}

juce::AudioProcessorEditor* ShangriLiveStudioProcessor::createEditor()
{
    return new ShangriLiveStudioEditor (*this);
}

void ShangriLiveStudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void ShangriLiveStudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState && xmlState->hasTagName (apvts.state.getType()))
    {
        apvts.replaceState (juce::ValueTree::fromXml (*xmlState));

        const juce::String irPath = apvts.state.getProperty ("customIRPath").toString();
        if (irPath.isNotEmpty())
        {
            const juce::File irFile (irPath);
            if (irFile.existsAsFile())
                acousticEngine.loadCustomImpulseResponse (irFile);
        }

        updateFiltersAndChain (true);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ShangriLiveStudioProcessor();
}
