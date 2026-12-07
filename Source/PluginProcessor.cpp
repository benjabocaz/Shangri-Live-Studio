#include "PluginProcessor.h"
#include "PluginEditor.h"

ShangriLiveStudioProcessor::ShangriLiveStudioProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createParameterLayout())
{
    pMode            = apvts.getRawParameterValue ("mode");
    pChainOrder      = apvts.getRawParameterValue ("chainOrder");
    pPhaseAlign      = apvts.getRawParameterValue ("phaseAlign");
    pPhaseInvert     = apvts.getRawParameterValue ("phaseInvert");
    pHqMode          = apvts.getRawParameterValue ("hqMode");

    pLiveFxOn        = apvts.getRawParameterValue ("liveFxOn");
    pLiveFxMode      = apvts.getRawParameterValue ("liveFxMode");
    pLiveFxTone      = apvts.getRawParameterValue ("liveFxTone");
    pLiveFxTime      = apvts.getRawParameterValue ("liveFxTime");
    pLiveFxMix       = apvts.getRawParameterValue ("liveFxMix");

    pRoomOn          = apvts.getRawParameterValue ("roomOn");
    pRoomDeMud       = apvts.getRawParameterValue ("roomDeMud");
    pMainStereo      = apvts.getRawParameterValue ("mainStereo");
    pPairSpread      = apvts.getRawParameterValue ("pairSpread");
    pRoomAirTail     = apvts.getRawParameterValue ("roomAirTail");

    pSource          = apvts.getRawParameterValue ("source");
    pMonitorType     = apvts.getRawParameterValue ("monitorType");
    pRoom            = apvts.getRawParameterValue ("room");
    pWalls           = apvts.getRawParameterValue ("walls");
    pEqTubeModel     = apvts.getRawParameterValue ("eqTubeModel");
    pConsoleDrive    = apvts.getRawParameterValue ("consoleDrive");

    for (size_t i = 0; i < 4; ++i)
    {
        const juce::String pfx = "mic" + juce::String (static_cast<int> (i) + 1);
        pMicX[i]    = apvts.getRawParameterValue (pfx + "X");
        pMicY[i]    = apvts.getRawParameterValue (pfx + "Y");
        pMicGain[i] = apvts.getRawParameterValue (pfx + "Gain");
    }

    pChamberOn       = apvts.getRawParameterValue ("chamberOn");
    pChamberType     = apvts.getRawParameterValue ("chamberType");
    pChamberMix      = apvts.getRawParameterValue ("chamberMix");
    pChamberDecay    = apvts.getRawParameterValue ("chamberDecay");
    pChamberPreDelay = apvts.getRawParameterValue ("chamberPreDelay");
    pChamberWidth    = apvts.getRawParameterValue ("chamberWidth");

    pEqOn            = apvts.getRawParameterValue ("eqOn");
    pEqType          = apvts.getRawParameterValue ("eqType");
    pEqHpf           = apvts.getRawParameterValue ("eqHpf");
    pEqLowFreq       = apvts.getRawParameterValue ("eqLowFreq");
    pEqLow           = apvts.getRawParameterValue ("eqLow");
    pEqMidFreq       = apvts.getRawParameterValue ("eqMidFreq");
    pEqMid           = apvts.getRawParameterValue ("eqMid");
    pEqHighFreq      = apvts.getRawParameterValue ("eqHighFreq");
    pEqHigh          = apvts.getRawParameterValue ("eqHigh");

    pCompOn          = apvts.getRawParameterValue ("compOn");
    pCompType        = apvts.getRawParameterValue ("compType");
    pCompThresh      = apvts.getRawParameterValue ("compThresh");
    pCompMix         = apvts.getRawParameterValue ("compMix");
    pCompScLink      = apvts.getRawParameterValue ("compScLink");
    pCompScFilter    = apvts.getRawParameterValue ("compScFilter");

    pParCompOn       = apvts.getRawParameterValue ("parCompOn");
    pParCompAmt      = apvts.getRawParameterValue ("parCompAmt");
    pParCompRoute    = apvts.getRawParameterValue ("parCompRoute");

    pInputGain       = apvts.getRawParameterValue ("inputGain");
    pOutputGain      = apvts.getRawParameterValue ("outputGain");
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
    p.push_back (std::make_unique<juce::AudioParameterBool> ("hqMode", "Mixing 2x HQ (OFF = Tracking 0ms)", true));

    // Live Concert FX (Slapback / Throw Delay paralelo)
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

    // Recinto 3D, 7 Fuentes, Estereo, DE-MUD y AIR / TAIL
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
        "walls", "Acoustics", juce::StringArray { "Crowd Damped", "Live / Empty" }, 1));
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

    // Camaras / IR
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
        "eqMidFreq", "Mid Freq", juce::StringArray { "350 Hz", "700 Hz", "1.6 kHz", "3.2 kHz", "4.8 kHz" }, 2));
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

    // Master Input & Output
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("inputGain",  "Input (dB)",  -18.0f, 18.0f, 0.0f));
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

    liveConcertFX.prepare  (sampleRate);
    consoleChain.prepare   (sampleRate, samplesPerBlock);
    acousticEngine.prepare (sampleRate, samplesPerBlock);

    // Pre-asignacion holgada para evitar realocaciones en el hilo de audio ante bloques variables de Logic
    const int safeScratchSamples = std::max (4096, samplesPerBlock * 2);
    chamberScratch.setSize (2, safeScratchSamples, false, false, true);
    dryTapBuffer.setSize   (2, safeScratchSamples, false, false, true);

    smoothedInGain.reset  (sampleRate, 0.020);
    smoothedInGain.setCurrentAndTargetValue  (AnalogDspFast::fastDbToGain (loadParam (pInputGain)));
    smoothedOutGain.reset (sampleRate, 0.020);
    smoothedOutGain.setCurrentAndTargetValue (AnalogDspFast::fastDbToGain (loadParam (pOutputGain)));

    const bool hqMode = loadParam (pHqMode) >= 0.5f;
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
    const int srcIdx   = static_cast<int> (loadParam (pSource));
    const int monIdx   = static_cast<int> (loadParam (pMonitorType));
    const float drvAmt = loadParam (pConsoleDrive);

    const float mic1X = loadParam (pMicX[0]);
    const float mic1Y = loadParam (pMicY[0]);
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

    const int eqType      = static_cast<int> (loadParam (pEqType));
    const float hpf       = loadParam (pEqHpf);
    const int lowFreqIdx  = static_cast<int> (loadParam (pEqLowFreq));
    const float low       = loadParam (pEqLow);
    const int midFreqIdx  = static_cast<int> (loadParam (pEqMidFreq));
    const float mid       = loadParam (pEqMid);
    const int highFreqIdx = static_cast<int> (loadParam (pEqHighFreq));
    const float high      = loadParam (pEqHigh);

    if (force || eqType != lastEqType
        || lowFreqIdx != lastLowF || midFreqIdx != lastMidF || highFreqIdx != lastHighF
        || std::abs (hpf - lastHpf) > 0.05f || std::abs (low - lastLow) > 0.01f
        || std::abs (mid - lastMid) > 0.01f || std::abs (high - lastHigh) > 0.01f)
    {
        consoleChain.updateEq (eqType, hpf, lowFreqIdx, low, midFreqIdx, mid, highFreqIdx, high);
        lastEqType = eqType;
        lastLowF = lowFreqIdx; lastMidF = midFreqIdx; lastHighF = highFreqIdx;
        lastHpf = hpf; lastLow = low; lastMid = mid; lastHigh = high;
    }

    const int compType  = static_cast<int> (loadParam (pCompType));
    const float thresh  = loadParam (pCompThresh);
    const bool scLink   = loadParam (pCompScLink) >= 0.5f;
    const bool scFilter = loadParam (pCompScFilter) >= 0.5f;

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

void ShangriLiveStudioProcessor::processRoomStage (juce::AudioBuffer<float>& buffer, int modeIdx, bool roomOn, juce::AudioBuffer<float>* mainTapOut)
{
    if (! roomOn)
    {
        acousticEngine.notifyRoomBypassed();
        if (modeIdx == 0)
            buffer.clear();
        return;
    }

    const bool parOn   = loadParam (pParCompOn) >= 0.5f;
    const int parRoute = static_cast<int> (loadParam (pParCompRoute));

    MultiMicRoomConfig cfg;
    cfg.modeIdx           = modeIdx;
    cfg.sourceIdx         = static_cast<int> (loadParam (pSource));
    cfg.roomIdx           = static_cast<int> (loadParam (pRoom));
    cfg.wallsLive         = static_cast<int> (loadParam (pWalls));
    cfg.phaseSafe         = loadParam (pPhaseAlign) >= 0.5f;
    cfg.phaseInvert       = loadParam (pPhaseInvert) >= 0.5f;
    cfg.mainStereo        = loadParam (pMainStereo) >= 0.5f;
    cfg.deMudOn           = loadParam (pRoomDeMud) >= 0.5f;
    cfg.soloMask          = soloMask.load (std::memory_order_relaxed);
    cfg.pairSpread        = loadParam (pPairSpread);
    cfg.roomAirTail       = loadParam (pRoomAirTail);
    cfg.roomParallelCrush = parOn && (parRoute == 1);
    cfg.roomParallelAmt   = loadParam (pParCompAmt);

    cfg.micX    = { loadParam (pMicX[0]), loadParam (pMicX[1]), loadParam (pMicX[2]), loadParam (pMicX[3]) };
    cfg.micY    = { loadParam (pMicY[0]), loadParam (pMicY[1]), loadParam (pMicY[2]), loadParam (pMicY[3]) };
    cfg.micGain = { loadParam (pMicGain[0]), loadParam (pMicGain[1]), loadParam (pMicGain[2]), loadParam (pMicGain[3]) };

    acousticEngine.processMultiMicRoom (buffer, cfg, mainTapOut);
}

void ShangriLiveStudioProcessor::processConsoleStage (juce::AudioBuffer<float>& buffer, bool hqMode)
{
    const int order    = static_cast<int> (loadParam (pChainOrder));
    const bool parOn   = loadParam (pParCompOn) >= 0.5f;
    const int parRoute = static_cast<int> (loadParam (pParCompRoute));

    OversampledConsoleChain::ChainSettings s;
    s.hqOversampling = hqMode;
    s.routingOrder   = (order == 1 || order == 3 || order == 4) ? 1 : 0;
    s.eqOn           = loadParam (pEqOn) >= 0.5f;
    s.compOn         = loadParam (pCompOn) >= 0.5f;
    s.compMix        = loadParam (pCompMix);
    s.parallelOn     = parOn && (parRoute == 0);
    s.parallelAmount = loadParam (pParCompAmt);
    s.tubeCircuit    = static_cast<int> (loadParam (pEqTubeModel));
    s.tubeDrive      = loadParam (pConsoleDrive);

    consoleChain.processBlock (buffer, s);
}

void ShangriLiveStudioProcessor::processLiveFxStage (const juce::AudioBuffer<float>& feedBuffer,
                                                     juce::AudioBuffer<float>& outputBuffer,
                                                     float extraPreDelayMs)
{
    const bool fxOn    = loadParam (pLiveFxOn) >= 0.5f;
    const int fxMode   = static_cast<int> (loadParam (pLiveFxMode));
    const int fxTone   = static_cast<int> (loadParam (pLiveFxTone));
    const float fxTime = loadParam (pLiveFxTime);
    const float fxMix  = loadParam (pLiveFxMix);

    liveConcertFX.processParallel (feedBuffer, outputBuffer, fxOn, fxMode, fxTone, fxTime, fxMix, 0.34f, 0.55f, extraPreDelayMs);
}

void ShangriLiveStudioProcessor::processChamberStage (const juce::AudioBuffer<float>& feedBuffer,
                                                      juce::AudioBuffer<float>& outputBuffer,
                                                      float extraPreDelayMs)
{
    const bool enabled  = loadParam (pChamberOn) >= 0.5f;
    const int chType    = static_cast<int> (loadParam (pChamberType));
    const float chMix   = loadParam (pChamberMix);
    const float chDec   = loadParam (pChamberDecay);
    const float chPre   = loadParam (pChamberPreDelay) + extraPreDelayMs;
    const float chWid   = loadParam (pChamberWidth);
    const bool parOn    = loadParam (pParCompOn) >= 0.5f;
    const int parRoute  = static_cast<int> (loadParam (pParCompRoute));
    const float parAmt  = loadParam (pParCompAmt);

    acousticEngine.processChamber (feedBuffer, outputBuffer, chamberScratch, enabled, chType, chMix, chDec, chPre, chWid,
                                   parOn && (parRoute == 2), parAmt);
}

void ShangriLiveStudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0) return;

    if (getTotalNumInputChannels() == 1 && buffer.getNumChannels() >= 2)
        buffer.copyFrom (1, 0, buffer, 0, 0, numSamples);

    const float targetInGain = AnalogDspFast::fastDbToGain (loadParam (pInputGain));
    smoothedInGain.setTargetValue (targetInGain);
    if (smoothedInGain.isSmoothing() || std::abs (targetInGain - 1.0f) > 1.0e-5f)
        smoothedInGain.applyGain (buffer, numSamples);

    const bool hqMode = loadParam (pHqMode) >= 0.5f;
    if (hqMode != lastHqMode)
    {
        lastHqMode = hqMode;
        setLatencySamples (hqMode ? consoleChain.getOversampledLatencySamples() : 0);
    }

    updateFiltersAndChain (false);

    if (buffer.getNumChannels() >= 2)
    {
        const int modeIdx       = static_cast<int> (loadParam (pMode));
        const int order         = static_cast<int> (loadParam (pChainOrder));
        const bool roomOn       = loadParam (pRoomOn) >= 0.5f;
        const bool phaseOk      = loadParam (pPhaseAlign) >= 0.5f;
        const std::uint8_t mask = soloMask.load (std::memory_order_relaxed);

        const bool liveFxActive = (loadParam (pLiveFxOn) >= 0.5f)
                                  && (loadParam (pLiveFxMix) > 0.001f);
        const bool chamberActive = (loadParam (pChamberOn) >= 0.5f)
                                   && (loadParam (pChamberMix) > 0.001f);
        const bool needParallelTap = liveFxActive || chamberActive;

        if (needParallelTap && (dryTapBuffer.getNumChannels() < 2 || dryTapBuffer.getNumSamples() < numSamples))
            dryTapBuffer.setSize (2, numSamples, false, false, true);

        (void) phaseOk;
        (void) mask;

        // En Live Stage con STAGE ON, LiveConcertFX y Chambers se alimentan del tap limpio de 1:STAGE CLOSE
        // (post-EQ/Comp/Drive + nivel/distancia/solo de 1:STAGE CLOSE, sin barro de los atriles 2/3/4).
        // En Reverb 100% Wet o con STAGE OFF, toman el tap directo post-EQ/Comp.
        const bool useCloseMainTap = needParallelTap && roomOn && (modeIdx == 1);

        if (order == 0 || order == 1)
        {
            processConsoleStage (buffer, hqMode);
            processSourceVoicingStage (buffer, roomOn);

            if (needParallelTap && ! useCloseMainTap)
            {
                dryTapBuffer.copyFrom (0, 0, buffer, 0, 0, numSamples);
                dryTapBuffer.copyFrom (1, 0, buffer, 1, 0, numSamples);
            }

            processRoomStage (buffer, modeIdx, roomOn, useCloseMainTap ? &dryTapBuffer : nullptr);
            processLiveFxStage (dryTapBuffer, buffer, 0.0f);
            processChamberStage (dryTapBuffer, buffer, 0.0f);
        }
        else if (order == 2 || order == 3)
        {
            processSourceVoicingStage (buffer, roomOn);
            processRoomStage (buffer, modeIdx, roomOn, nullptr);
            processConsoleStage (buffer, hqMode);

            if (needParallelTap)
            {
                dryTapBuffer.copyFrom (0, 0, buffer, 0, 0, numSamples);
                dryTapBuffer.copyFrom (1, 0, buffer, 1, 0, numSamples);
            }

            processLiveFxStage (dryTapBuffer, buffer, 0.0f);
            processChamberStage (dryTapBuffer, buffer, 0.0f);
        }
        else
        {
            processSourceVoicingStage (buffer, roomOn);

            if (needParallelTap && ! useCloseMainTap)
            {
                dryTapBuffer.copyFrom (0, 0, buffer, 0, 0, numSamples);
                dryTapBuffer.copyFrom (1, 0, buffer, 1, 0, numSamples);
            }

            processRoomStage (buffer, modeIdx, roomOn, useCloseMainTap ? &dryTapBuffer : nullptr);
            processLiveFxStage (dryTapBuffer, buffer, 0.0f);
            processChamberStage (dryTapBuffer, buffer, 0.0f);
            processConsoleStage (buffer, hqMode);
        }
    }

    const float targetOutGain = AnalogDspFast::fastDbToGain (loadParam (pOutputGain));
    smoothedOutGain.setTargetValue (targetOutGain);
    if (smoothedOutGain.isSmoothing() || std::abs (targetOutGain - 1.0f) > 1.0e-5f)
        smoothedOutGain.applyGain (buffer, numSamples);

    // Techo de seguridad suave (-0.3 dBFS) + medicion RMS fusionados en 1 sola pasada sobre memoria
    constexpr float softThresh  = 0.89125f;
    constexpr float softCeiling = 0.96605f;
    constexpr float softHead    = softCeiling - softThresh;
    constexpr float invSoftHead = 1.0f / softHead;

    const int numCh = std::min (2, buffer.getNumChannels());
    float sumSqL = 0.0f;
    float sumSqR = 0.0f;

    if (numCh == 2)
    {
        auto* dataL = buffer.getWritePointer (0);
        auto* dataR = buffer.getWritePointer (1);
        for (int i = 0; i < numSamples; ++i)
        {
            float xL = dataL[i];
            const float axL = std::abs (xL);
            if (axL > softThresh)
            {
                const float sh = softThresh + softHead * AnalogDspFast::fastTanh ((axL - softThresh) * invSoftHead);
                xL = (xL >= 0.0f) ? sh : -sh;
                dataL[i] = xL;
            }
            sumSqL += xL * xL;

            float xR = dataR[i];
            const float axR = std::abs (xR);
            if (axR > softThresh)
            {
                const float sh = softThresh + softHead * AnalogDspFast::fastTanh ((axR - softThresh) * invSoftHead);
                xR = (xR >= 0.0f) ? sh : -sh;
                dataR[i] = xR;
            }
            sumSqR += xR * xR;
        }
    }
    else if (numCh == 1)
    {
        auto* dataL = buffer.getWritePointer (0);
        for (int i = 0; i < numSamples; ++i)
        {
            float xL = dataL[i];
            const float axL = std::abs (xL);
            if (axL > softThresh)
            {
                const float sh = softThresh + softHead * AnalogDspFast::fastTanh ((axL - softThresh) * invSoftHead);
                xL = (xL >= 0.0f) ? sh : -sh;
                dataL[i] = xL;
            }
            sumSqL += xL * xL;
        }
    }

    const float invN = 1.0f / static_cast<float> (numSamples);
    const float rms = 0.5f * (std::sqrt (sumSqL * invN) + std::sqrt (sumSqR * invN));
    outputVuDb.store (AnalogDspFast::fastGainToDb (rms + 1e-6f), std::memory_order_relaxed);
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
