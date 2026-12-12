#include "PluginProcessor.h"
#include "PluginEditor.h"

ShangriLiveStudioProcessor::ShangriLiveStudioProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, &undoManager, "Parameters", createParameterLayout())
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
    pRoomAttack      = apvts.getRawParameterValue ("roomAttack");
    pRoomAirTail     = apvts.getRawParameterValue ("roomAirTail");

    pMotionOn        = apvts.getRawParameterValue ("motionOn");
    pMotionMode      = apvts.getRawParameterValue ("motionMode");
    pMotionShape     = apvts.getRawParameterValue ("motionShape");
    pMotionMic[0]    = apvts.getRawParameterValue ("motionMic1");
    pMotionMic[1]    = apvts.getRawParameterValue ("motionMic2");
    pMotionMic[2]    = apvts.getRawParameterValue ("motionMic3");
    pMotionMic[3]    = apvts.getRawParameterValue ("motionMic4");
    pMotionMirror    = apvts.getRawParameterValue ("motionMirror");
    pMotionRev       = apvts.getRawParameterValue ("motionRev");
    pMotionRetrig    = apvts.getRawParameterValue ("motionRetrig");
    pMotionSync      = apvts.getRawParameterValue ("motionSync");
    pMotionRate      = apvts.getRawParameterValue ("motionRate");
    pMotionDepthX    = apvts.getRawParameterValue ("motionDepthX");
    pMotionDepthY    = apvts.getRawParameterValue ("motionDepthY");
    pMotionStart     = apvts.getRawParameterValue ("motionStart");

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

    for (size_t m = 0; m < 3; ++m)
    {
        const juce::String pfx = "eqMic" + juce::String (static_cast<int> (m) + 2);
        pMicEqOn[m]       = apvts.getRawParameterValue (pfx + "On");
        pMicEqType[m]     = apvts.getRawParameterValue (pfx + "Type");
        pMicEqHpf[m]      = apvts.getRawParameterValue (pfx + "Hpf");
        pMicEqLowFreq[m]  = apvts.getRawParameterValue (pfx + "LowFreq");
        pMicEqLow[m]      = apvts.getRawParameterValue (pfx + "Low");
        pMicEqMidFreq[m]  = apvts.getRawParameterValue (pfx + "MidFreq");
        pMicEqMid[m]      = apvts.getRawParameterValue (pfx + "Mid");
        pMicEqHighFreq[m] = apvts.getRawParameterValue (pfx + "HighFreq");
        pMicEqHigh[m]     = apvts.getRawParameterValue (pfx + "High");
    }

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

    // Inicializa curva Custom Draw con una espiral suave por defecto + posiciones iniciales de atriles
    for (int i = 0; i < MotionCurveEval::CustomPoints; ++i)
    {
        const float ph = static_cast<float> (i) / static_cast<float> (MotionCurveEval::CustomPoints);
        float cx = 0.0f, cy = 0.0f;
        evaluateSpatialShape (10, ph, cx, cy);
        customCurveX[static_cast<size_t> (i)].store (cx, std::memory_order_relaxed);
        customCurveY[static_cast<size_t> (i)].store (cy, std::memory_order_relaxed);
    }
    for (size_t i = 0; i < 4; ++i)
    {
        motionEffX[i] = loadParam (pMicX[i]);
        motionEffY[i] = loadParam (pMicY[i]);
        animMicX[i].store (motionEffX[i], std::memory_order_relaxed);
        animMicY[i].store (motionEffY[i], std::memory_order_relaxed);
    }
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
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("roomAttack", "Stage Attack (Mics 2-4)", 0.0f, 1.0f, 0.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("roomAirTail", "Venue Air / Tail", 0.0f, 1.0f, 0.40f));

    // 360° Motion Animator (12 figuras + Custom Draw, 4 mic toggles, Mirror, Rev, Retrig, Sync, Rate, Depth X/Y)
    p.push_back (std::make_unique<juce::AudioParameterBool> ("motionOn", "360 Motion ON", false));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "motionMode", "Motion Space Mode", juce::StringArray { "LOCAL", "STAGE" }, 0));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "motionShape", "Motion Shape", juce::StringArray {
            "F-B Linear", "F-B Smooth", "L-R Pan", "Diagonal", "Swell Ramp",
            "Stage Arch", "Hall Pendulum", "Circle 360", "Square", "V-Bloom",
            "Infinity", "Organic Drift", "Custom Draw"
        }, 5));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("motionMic1", "Motion Mic 1 (Close)", false));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("motionMic2", "Motion Mic 2 (FOH)",   true));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("motionMic3", "Motion Mic 3 (Shot L)", true));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("motionMic4", "Motion Mic 4 (Shot R)", true));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "motionMirror", "Motion Mirror 3+4", juce::StringArray { "MIR:OFF", "MIR: X", "MIR:XY" }, 1));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("motionRev",    "Motion Reverse",    false));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("motionRetrig", "Motion Retrigger",  true));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("motionSync",   "Motion BPM Sync",   true));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "motionRate", "Motion Rate", juce::StringArray {
            "16 Bars", "8 Bars", "4 Bars", "2 Bars", "1 Bar", "1/2", "1/4", "1/8"
        }, 4));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("motionDepthX", "Motion Depth X", 0.0f, 1.0f, 0.65f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("motionDepthY", "Motion Depth Y", 0.0f, 1.0f, 0.55f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("motionStart",  "Motion Start Phase", 0.0f, 360.0f, 0.0f));

    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "source", "Source", juce::StringArray {
            "Vocals", "Drums", "Ensemble", "PA / Monitors",
            "Guitar Cab (Mono)", "Guitar Cab (Stereo)", "Bass Amp (Low End)",
            "Line / Direct", "FRFR Cab", "PA Line Array + Subs"
        }, 0));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "monitorType", "PA / Monitor", juce::StringArray { "Altec Main", "NS-10 Nearfield", "JBL PA Wedge" }, 2));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "room", "Live Venue", juce::StringArray { "Venue (Club)", "Concert Hall", "Stadium" }, 0));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "walls", "Acoustics", juce::StringArray { "Crowd Damped", "Live / Empty" }, 1));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "eqTubeModel", "Console Preamp", juce::StringArray {
            "El British 73 (Class-A)", "El Gringo NY (Tube)", "El Gringo 55 (Punch)", "El Pulcro (Clean)"
        }, 0));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("consoleDrive", "Console Drive", 0.0f, 1.0f, 0.00f));

    // 4 Atriles: Default Blank Canvas (1:STAGE CLOSE 1.00 + 3/4:SHOTGUN sutiles 0.18, 2:FOH en 0.00)
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic1X", "Stage Close X", -1.0f, 1.0f,  0.00f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic1Y", "Stage Close Y",  0.0f, 1.0f,  0.16f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic1Gain", "Stage Close Level", 0.0f, 1.5f, 1.00f));

    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic2X", "FOH Pair X",  -1.0f, 1.0f, -0.28f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic2Y", "FOH Pair Y",   0.0f, 1.0f,  0.52f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic2Gain", "FOH Pair Level", 0.0f, 1.5f, 0.00f));

    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic3X", "Shotgun L X", -1.0f, 1.0f, -0.58f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic3Y", "Shotgun L Y",  0.0f, 1.0f,  0.80f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic3Gain", "Shotgun L Level", 0.0f, 1.5f, 0.18f));

    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic4X", "Shotgun R X", -1.0f, 1.0f,  0.58f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic4Y", "Shotgun R Y",  0.0f, 1.0f,  0.80f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("mic4Gain", "Shotgun R Level", 0.0f, 1.5f, 0.18f));

    // Camaras / IR
    p.push_back (std::make_unique<juce::AudioParameterBool> ("chamberOn", "Chamber Power", false));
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
            "El British 73 (Warm)", "El Gringo NY (Tube)", "El Gringo 55 (Punch)", "El Pulcro (Clean)"
        }, 0));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("eqHpf", "HPF (Hz)", 20.0f, 300.0f, 20.0f));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "eqLowFreq", "Low Freq", juce::StringArray { "Pos 1 (Sub)", "Pos 2 (Low)", "Pos 3 (Warm)", "Pos 4 (Upper)", "Pos 5 (Body)" }, 2));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("eqLow", "Low (dB)", -12.0f, 12.0f, 0.0f));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "eqMidFreq", "Mid Freq", juce::StringArray { "Pos 1 (Low-Mid)", "Pos 2 (Warm-Mid)", "Pos 3 (Core)", "Pos 4 (Presence)", "Pos 5 (Bite)" }, 2));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("eqMid", "Mid (dB)", -12.0f, 12.0f, 0.0f));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "eqHighFreq", "High Freq", juce::StringArray { "Pos 1 (Presence)", "Pos 2 (Sheen)", "Pos 3 (Classic)", "Pos 4 (Air)", "Pos 5 (Ultra)" }, 2));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("eqHigh", "High (dB)", -12.0f, 12.0f, 0.0f));

    // EQ independiente por microfono ambiental (Mic 2: FOH, Mic 3: Shot L, Mic 4: Shot R — OFF = 0.0% CPU!)
    for (int m = 2; m <= 4; ++m)
    {
        const juce::String pfx = "eqMic" + juce::String (m);
        const juce::String lbl = "Mic " + juce::String (m) + " EQ ";
        p.push_back (std::make_unique<juce::AudioParameterBool> (pfx + "On", lbl + "Power", false));
        p.push_back (std::make_unique<juce::AudioParameterChoice> (
            pfx + "Type", lbl + "Model", juce::StringArray {
                "El British 73 (Warm)", "El Gringo NY (Tube)", "El Gringo 55 (Punch)", "El Pulcro (Clean)"
            }, 0));
        p.push_back (std::make_unique<juce::AudioParameterFloat> (pfx + "Hpf", lbl + "HPF (Hz)", 20.0f, 300.0f, 20.0f));
        p.push_back (std::make_unique<juce::AudioParameterChoice> (
            pfx + "LowFreq", lbl + "Low Freq", juce::StringArray { "Pos 1 (Sub)", "Pos 2 (Low)", "Pos 3 (Warm)", "Pos 4 (Upper)", "Pos 5 (Body)" }, 2));
        p.push_back (std::make_unique<juce::AudioParameterFloat> (pfx + "Low", lbl + "Low (dB)", -12.0f, 12.0f, 0.0f));
        p.push_back (std::make_unique<juce::AudioParameterChoice> (
            pfx + "MidFreq", lbl + "Mid Freq", juce::StringArray { "Pos 1 (Low-Mid)", "Pos 2 (Warm-Mid)", "Pos 3 (Core)", "Pos 4 (Presence)", "Pos 5 (Bite)" }, 2));
        p.push_back (std::make_unique<juce::AudioParameterFloat> (pfx + "Mid", lbl + "Mid (dB)", -12.0f, 12.0f, 0.0f));
        p.push_back (std::make_unique<juce::AudioParameterChoice> (
            pfx + "HighFreq", lbl + "High Freq", juce::StringArray { "Pos 1 (Presence)", "Pos 2 (Sheen)", "Pos 3 (Classic)", "Pos 4 (Air)", "Pos 5 (Ultra)" }, 2));
        p.push_back (std::make_unique<juce::AudioParameterFloat> (pfx + "High", lbl + "High (dB)", -12.0f, 12.0f, 0.0f));
    }

    // Compresor Principal + Compresor Paralelo
    p.push_back (std::make_unique<juce::AudioParameterBool> ("compOn", "Compressor Power", true));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "compType", "Comp Model", juce::StringArray {
            "El Rayo 76 (FET)", "Pasadena 2A (Opto)", "Mastering Tube"
        }, 0));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("compThresh", "Threshold (dB)", -40.0f, 0.0f, 0.0f));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("compMix", "Comp Mix", 0.0f, 1.0f, 1.0f));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("compScLink", "SC Stereo Link", true));
    p.push_back (std::make_unique<juce::AudioParameterBool> ("compScFilter", "SC HPF Filter", false));

    p.push_back (std::make_unique<juce::AudioParameterBool> ("parCompOn", "Parallel Comp ON", false));
    p.push_back (std::make_unique<juce::AudioParameterFloat> ("parCompAmt", "Parallel Blend", 0.0f, 1.0f, 0.35f));
    p.push_back (std::make_unique<juce::AudioParameterChoice> (
        "parCompRoute", "Parallel Target", juce::StringArray { "All Bus", "Stage Mics", "Chamber", "Close Mic" }, 1));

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

void ShangriLiveStudioProcessor::setCustomMotionCurve (const std::array<float, MotionCurveEval::CustomPoints>& xs,
                                                       const std::array<float, MotionCurveEval::CustomPoints>& ys)
{
    juce::String encoded;
    encoded.preallocateBytes (MotionCurveEval::CustomPoints * 14);
    for (int i = 0; i < MotionCurveEval::CustomPoints; ++i)
    {
        const float cx = std::clamp (xs[static_cast<size_t> (i)], -1.0f, 1.0f);
        const float cy = std::clamp (ys[static_cast<size_t> (i)], -1.0f, 1.0f);
        customCurveX[static_cast<size_t> (i)].store (cx, std::memory_order_relaxed);
        customCurveY[static_cast<size_t> (i)].store (cy, std::memory_order_relaxed);
        if (i > 0) encoded << ";";
        encoded << juce::String (cx, 3) << "," << juce::String (cy, 3);
    }
    apvts.state.setProperty ("customMotionCurve", encoded, nullptr);
}

void ShangriLiveStudioProcessor::getCustomMotionCurve (std::array<float, MotionCurveEval::CustomPoints>& xs,
                                                       std::array<float, MotionCurveEval::CustomPoints>& ys) const noexcept
{
    for (int i = 0; i < MotionCurveEval::CustomPoints; ++i)
    {
        xs[static_cast<size_t> (i)] = customCurveX[static_cast<size_t> (i)].load (std::memory_order_relaxed);
        ys[static_cast<size_t> (i)] = customCurveY[static_cast<size_t> (i)].load (std::memory_order_relaxed);
    }
}

void ShangriLiveStudioProcessor::evaluateSpatialShape (int shapeIdx, float phase01, float& outX, float& outY) noexcept
{
    constexpr float twoPi = juce::MathConstants<float>::twoPi;
    constexpr float pi    = juce::MathConstants<float>::pi;
    const float ph = phase01 - std::floor (phase01);
    const float a  = ph * twoPi;

    // Helper: segmento poligonal cerrado con micro-redondeo suave en vertices (0 clics en Doppler!)
    auto evalClosedPoly = [] (const std::pair<float, float>* pts, int count, float t01, float& ox, float& oy) noexcept
    {
        const float scaled = t01 * static_cast<float> (count);
        const int seg      = static_cast<int> (scaled) % count;
        const float f      = scaled - std::floor (scaled);
        const int iPrev    = (seg + count - 1) % count;
        const int iCurr    = seg;
        const int iNext    = (seg + 1) % count;
        const int iNext2   = (seg + 2) % count;

        constexpr float r = 0.08f; // 8% corner blend for click-free Doppler turnarounds
        if (f < r)
        {
            const float u = 0.5f + 0.5f * (f / r);
            const float ax = pts[iPrev].first  + (pts[iCurr].first  - pts[iPrev].first)  * (1.0f - r);
            const float ay = pts[iPrev].second + (pts[iCurr].second - pts[iPrev].second) * (1.0f - r);
            const float bx = pts[iCurr].first;
            const float by = pts[iCurr].second;
            const float cx = pts[iCurr].first  + (pts[iNext].first  - pts[iCurr].first)  * r;
            const float cy = pts[iCurr].second + (pts[iNext].second - pts[iCurr].second) * r;
            const float om = 1.0f - u;
            ox = om * om * ax + 2.0f * om * u * bx + u * u * cx;
            oy = om * om * ay + 2.0f * om * u * by + u * u * cy;
        }
        else if (f > 1.0f - r)
        {
            const float u = 0.5f * ((f - (1.0f - r)) / r);
            const float ax = pts[iCurr].first  + (pts[iNext].first  - pts[iCurr].first)  * (1.0f - r);
            const float ay = pts[iCurr].second + (pts[iNext].second - pts[iCurr].second) * (1.0f - r);
            const float bx = pts[iNext].first;
            const float by = pts[iNext].second;
            const float cx = pts[iNext].first  + (pts[iNext2].first  - pts[iNext].first)  * r;
            const float cy = pts[iNext].second + (pts[iNext2].second - pts[iNext].second) * r;
            const float om = 1.0f - u;
            ox = om * om * ax + 2.0f * om * u * bx + u * u * cx;
            oy = om * om * ay + 2.0f * om * u * by + u * u * cy;
        }
        else
        {
            ox = pts[iCurr].first  + (pts[iNext].first  - pts[iCurr].first)  * f;
            oy = pts[iCurr].second + (pts[iNext].second - pts[iCurr].second) * f;
        }
    };

    switch (std::clamp (shapeIdx, 0, 11))
    {
        case 0: // 01 F<->B LINEAR (velocidad constante con puntas redondeadas -> Microshift Doppler estable!)
        {
            outX = 0.0f;
            // Onda triangular suave de -1 (Stage) a +1 (FOH) y vuelta a -1:
            // tanh-rounded / quadratic turnarounds en los extremos para 0 clics de pitch
            const float tri = (ph < 0.5f) ? (-1.0f + 4.0f * ph) : (3.0f - 4.0f * ph);
            // Redondeo fino solo cerca de |tri| > 0.88 para suavizar el cambio de direccion
            const float ab = std::abs (tri);
            if (ab > 0.88f)
            {
                const float e = (ab - 0.88f) / 0.12f; // 0..1
                const float smoothEnd = 0.88f + 0.12f * (e * (2.0f - e));
                outY = (tri >= 0.0f) ? smoothEnd : -smoothEnd;
            }
            else
            {
                outY = tri;
            }
            break;
        }
        case 1: // 02 F<->B SMOOTH (senoidal suave -> Groove Room Breath & Comb Phaser)
            outX = 0.0f;
            outY = -std::cos (a);
            break;

        case 2: // 03 L<->R PAN (paneo fisico puro sin cambiar distancia)
            outX = std::sin (a);
            outY = 0.0f;
            break;

        case 3: // 04 DIAGONAL (Front-Left <-> Back-Right; forma X gigante en MIR:X!)
        {
            const float u = -std::cos (a);
            outX = u;
            outY = u;
            break;
        }
        case 4: // 05 SWELL RAMP (85% avance lento Back->Front / 15% retorno suave)
            outX = 0.0f;
            if (ph < 0.85f)
            {
                const float u = ph / 0.85f;
                // Aceleracion musical sutil del fondo (+1) hacia la cara (-1)
                const float eased = 0.72f * u + 0.28f * (u * u);
                outY = 1.0f - 2.0f * eased;
            }
            else
            {
                const float u = (ph - 0.85f) / 0.15f;
                outY = -std::cos (u * pi); // -1 -> +1 suave sin clics
            }
            break;

        case 5: // 06 STAGE ARCH (Centro seco/cercano arriba, extremos L/R profundos abajo)
        {
            const float x = -std::cos (a);
            outX = x;
            outY = -0.86f + 1.72f * (x * x);
            break;
        }
        case 6: // 07 HALL PENDULUM (Extremos L/R cercanos y reposados, centro hundido en la sala)
        {
            const float x = -std::cos (a);
            outX = x;
            outY = 0.86f - 1.72f * (x * x);
            break;
        }
        case 7: // 08 CIRCLE 360° (Orbita circular constante -> Doppler Fly-By / Leslie)
            outX =  std::sin (a);
            outY = -std::cos (a);
            break;

        case 8: // 09 SQUARE (Perimetro de 4 esquinas del trapezoide -> 4 escenas espaciales)
        {
            static constexpr std::pair<float, float> sq[4] {
                { -0.94f, -0.92f }, {  0.94f, -0.92f },
                {  0.94f,  0.92f }, { -0.94f,  0.92f }
            };
            evalClosedPoly (sq, 4, ph, outX, outY);
            break;
        }
        case 9: // 10 V-BLOOM (Foco mono frontal -> abre a fondo ancho L/R -> vuelve a foco)
        {
            static constexpr std::pair<float, float> tri[3] {
                {  0.00f, -0.92f },
                {  0.94f,  0.88f },
                { -0.94f,  0.88f }
            };
            evalClosedPoly (tri, 3, ph, outX, outY);
            break;
        }
        case 10: // 11 INFINITY (Ocho horizontal: juega con profundidad a cada lado y cruza)
            outX = std::sin (a);
            outY = 0.72f * std::sin (2.0f * a);
            break;

        default: // 12 ORGANIC DRIFT (Lissajous asimetrica fluida -> Haas/Microshift humano sin LFO mecanico!)
            outX = std::clamp (0.72f * std::sin (a) + 0.28f * std::sin (3.0f * a + 0.65f), -1.0f, 1.0f);
            outY = std::clamp (0.68f * std::cos (2.0f * a - 0.45f) + 0.30f * std::sin (a + 1.15f), -1.0f, 1.0f);
            break;
    }
}

void ShangriLiveStudioProcessor::evaluateCurrentMotionShape (int shapeIdx, float phase01, float& outX, float& outY) const noexcept
{
    if (shapeIdx < 12)
    {
        evaluateSpatialShape (shapeIdx, phase01, outX, outY);
        return;
    }

    const float ph = phase01 - std::floor (phase01);
    const float fIdx = ph * static_cast<float> (MotionCurveEval::CustomPoints);
    const int i0 = static_cast<int> (fIdx) % MotionCurveEval::CustomPoints;
    const int i1 = (i0 + 1) % MotionCurveEval::CustomPoints;
    const float frac = fIdx - std::floor (fIdx);

    const float x0 = customCurveX[static_cast<size_t> (i0)].load (std::memory_order_relaxed);
    const float x1 = customCurveX[static_cast<size_t> (i1)].load (std::memory_order_relaxed);
    const float y0 = customCurveY[static_cast<size_t> (i0)].load (std::memory_order_relaxed);
    const float y1 = customCurveY[static_cast<size_t> (i1)].load (std::memory_order_relaxed);
    outX = x0 + (x1 - x0) * frac;
    outY = y0 + (y1 - y0) * frac;
}

void ShangriLiveStudioProcessor::computeMotionTargetForStand (int standIdx, float basePhase01, float& outX, float& outY) const noexcept
{
    const auto idx = static_cast<size_t> (std::clamp (standIdx, 0, 3));
    const float baseX = loadParam (pMicX[idx]);
    const float baseY = loadParam (pMicY[idx]);

    const bool active[4] {
        loadParam (pMotionMic[0]) >= 0.5f,
        loadParam (pMotionMic[1]) >= 0.5f,
        loadParam (pMotionMic[2]) >= 0.5f,
        loadParam (pMotionMic[3]) >= 0.5f
    };

    if (! active[idx])
    {
        outX = baseX;
        outY = baseY;
        return;
    }

    const int   modeIdx    = std::clamp (static_cast<int> (loadParam (pMotionMode)), 0, 1);
    const int   shapeIdx   = std::clamp (static_cast<int> (loadParam (pMotionShape)), 0, 12);
    const int   mirrorMode = std::clamp (static_cast<int> (loadParam (pMotionMirror)), 0, 2); // 0: OFF, 1: X, 2: X+Y
    const float depthX     = std::clamp (loadParam (pMotionDepthX), 0.0f, 1.0f);
    const float depthY     = std::clamp (loadParam (pMotionDepthY), 0.0f, 1.0f);

    // En modo STAGE, reparte automaticamente las fases para que los atriles nunca partan del mismo punto!
    // Si MIRROR (X o X+Y) esta activo con Mic 3 y Mic 4 encendidos, ambos forman pareja espejo sincronizada.
    float phaseOffset = 0.0f;
    if (modeIdx == 1)
    {
        const bool mirrorPair34 = (mirrorMode > 0 && active[2] && active[3]);
        int slotIdx = 0;
        int totalSlots = 0;
        for (int m = 0; m < 4; ++m)
        {
            if (! active[m]) continue;
            if (mirrorPair34 && m == 3) continue; // Mic 4 comparte slot de fase con Mic 3
            if (m == static_cast<int> (idx) || (mirrorPair34 && idx == 3 && m == 2))
                slotIdx = totalSlots;
            ++totalSlots;
        }
        if (totalSlots > 1)
            phaseOffset = static_cast<float> (slotIdx) / static_cast<float> (totalSlots);
    }

    const float startPhase = loadParam (pMotionStart) / 360.0f;
    float ph = basePhase01 + startPhase + phaseOffset;
    ph -= std::floor (ph);

    float rx = 0.0f, ry = 0.0f;
    evaluateCurrentMotionShape (shapeIdx, ph, rx, ry);

    // Espejo sobre Mic 4 (Shotgun R): MIR:X invierte horizontal; MIR:XY (Push-Pull) invierte X e Y para Microshift/Doppler!
    if (idx == 3 && mirrorMode > 0)
    {
        rx = -rx;
        if (mirrorMode == 2)
            ry = -ry;
    }

    const bool depthOnly = isDepthOnlyShape (shapeIdx);
    const bool panOnly   = isPanOnlyShape   (shapeIdx);

    if (modeIdx == 1) // STAGE: recorre el trapezoide completo sin achatar nunca una esquina
    {
        const float spanX = depthX * 0.94f;
        const float spanY = depthY * 0.45f;

        if (depthOnly) // F-B Linear, F-B Smooth, Swell Ramp: conserva el carril L/R propio de cada mic
        {
            outX = baseX;
            outY = 0.50f + ry * spanY;
        }
        else if (panOnly) // L-R Pan: conserva la profundidad propia de cada mic, barre de pared a pared
        {
            outX = rx * spanX;
            outY = baseY;
        }
        else
        {
            outX = rx * spanX;
            outY = 0.50f + ry * spanY;
        }
    }
    else // LOCAL: orbita alrededor de la posicion del atril desplazando el centro si roza un borde (0 achatamiento!)
    {
        const float spanX    = std::min (depthX * 0.85f, 0.94f);
        const float spanY    = std::min (depthY * 0.44f, 0.46f);
        const float effSpanX = depthOnly ? 0.0f : spanX;
        const float effSpanY = panOnly   ? 0.0f : spanY;

        const float cx = std::clamp (baseX, -0.96f + effSpanX, 0.96f - effSpanX);
        const float cy = std::clamp (baseY,  0.04f + effSpanY, 0.96f - effSpanY);
        outX = cx + rx * effSpanX;
        outY = cy + ry * effSpanY;
    }

    outX = std::clamp (outX, -1.0f, 1.0f);
    outY = std::clamp (outY,  0.0f, 1.0f);
}

void ShangriLiveStudioProcessor::updateMotionAnimator (int numSamples, bool signalActive)
{
    const bool mOn = loadParam (pMotionOn) >= 0.5f;
    const float blockSec = static_cast<float> (numSamples) / static_cast<float> (std::max (8000.0, currentSampleRate));
    const float blendAlpha = 1.0f - std::exp (-blockSec / 0.045f);
    motionBlend += blendAlpha * ((mOn ? 1.0f : 0.0f) - motionBlend);

    if (! mOn && motionBlend < 0.001f)
    {
        bool hp = false;
        if (auto* ph = getPlayHead())
            if (const auto pos = ph->getPosition())
                hp = pos->getIsPlaying() || pos->getIsRecording();
        hostPlayingAtomic.store (hp || signalActive, std::memory_order_relaxed);
        wasHostPlaying = hp;
        motionBlend = 0.0f;
        motionVisActive.store (false, std::memory_order_relaxed);
        for (size_t i = 0; i < 4; ++i)
        {
            motionEffX[i] = loadParam (pMicX[i]);
            motionEffY[i] = loadParam (pMicY[i]);
            animMicX[i].store (motionEffX[i], std::memory_order_relaxed);
            animMicY[i].store (motionEffY[i], std::memory_order_relaxed);
        }
        return;
    }

    const int  rateIdx  = std::clamp (static_cast<int> (loadParam (pMotionRate)), 0, 7);
    const bool syncOn   = loadParam (pMotionSync) >= 0.5f;
    const bool revOn    = loadParam (pMotionRev) >= 0.5f;
    const bool retrigOn = loadParam (pMotionRetrig) >= 0.5f;

    static constexpr std::array<double, 8> barsTable   { 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125 };
    static constexpr std::array<double, 8> freeHzTable { 0.06, 0.12, 0.24, 0.45, 0.85, 1.50, 2.60, 4.20 };

    double bpm = 120.0;
    bool hasHostPos = false;
    bool hostTransport = false;
    bool hasPpq = false;
    double ppqPos = 0.0;

    if (auto* ph = getPlayHead())
    {
        if (const auto pos = ph->getPosition())
        {
            hasHostPos = true;
            if (const auto b = pos->getBpm())
                if (*b > 20.0 && *b < 400.0) bpm = *b;
            hostTransport = pos->getIsPlaying() || pos->getIsRecording();
            if (const auto ppq = pos->getPpqPosition())
            {
                ppqPos = *ppq;
                hasPpq = true;
            }
        }
    }

    // Play/Record sigue el transporte (y al arrancar ignora el avance libre de monitoreo!).
    // En Stop: corre libre SOLO mientras entra senal (Input Monitoring / teclado MIDI / Command+K);
    // cuando la pista entra en silencio (Auto-Sleep), se congela y queda en 0% GPU.
    const bool transportRunning = hasHostPos ? hostTransport : true;
    const bool shouldAnimate    = transportRunning || signalActive;
    hostPlayingAtomic.store (shouldAnimate, std::memory_order_relaxed);

    const double cycleQuarterNotes = barsTable[static_cast<size_t> (rateIdx)] * 4.0;
    const double freeHz            = syncOn ? ((bpm / 60.0) / cycleQuarterNotes) : freeHzTable[static_cast<size_t> (rateIdx)];

    double phase01 = monitorFreePhase;
    if (transportRunning)
    {
        if (retrigOn && (! wasHostPlaying || (hasPpq && ppqPos + 0.05 < lastHostPpq)))
            motionFreePhase = 0.0;

        if (syncOn && hasPpq)
        {
            const double p = std::fmod (std::max (0.0, ppqPos) / cycleQuarterNotes, 1.0);
            phase01 = (p < 0.0) ? (p + 1.0) : p;
            motionFreePhase = phase01;
        }
        else
        {
            motionFreePhase = std::fmod (motionFreePhase + static_cast<double> (blockSec) * freeHz, 1.0);
            phase01 = motionFreePhase;
        }

        // Deja sincronizada la fase de monitoreo para una transicion suave si luego se detiene
        monitorFreePhase = phase01;
    }
    else if (signalActive)
    {
        // Input Monitoring / MIDI sin Play: avanza monitorFreePhase sin tocar motionFreePhase!
        monitorFreePhase = std::fmod (monitorFreePhase + static_cast<double> (blockSec) * freeHz, 1.0);
        phase01 = monitorFreePhase;
    }

    wasHostPlaying = transportRunning;
    if (hasPpq) lastHostPpq = ppqPos;

    if (revOn)
        phase01 = 1.0 - phase01;

    const float phF = static_cast<float> (phase01);
    motionPhaseAtomic.store (phF, std::memory_order_relaxed);
    motionVisActive.store (true, std::memory_order_relaxed);

    for (size_t i = 0; i < 4; ++i)
    {
        const float baseX = loadParam (pMicX[i]);
        const float baseY = loadParam (pMicY[i]);
        float tgtX = baseX, tgtY = baseY;
        computeMotionTargetForStand (static_cast<int> (i), phF, tgtX, tgtY);

        motionEffX[i] = std::clamp (baseX + motionBlend * (tgtX - baseX), -1.0f, 1.0f);
        motionEffY[i] = std::clamp (baseY + motionBlend * (tgtY - baseY),  0.0f, 1.0f);
        animMicX[i].store (motionEffX[i], std::memory_order_relaxed);
        animMicY[i].store (motionEffY[i], std::memory_order_relaxed);
    }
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

    silentSamplesCount = 0;
    isSleeping = false;

    updateFiltersAndChain (true);
}

void ShangriLiveStudioProcessor::releaseResources()
{
    acousticEngine.reset();
    consoleChain.reset();
    liveConcertFX.prepare (currentSampleRate);
    monitorVoicing.reset();
    cabVoicing.reset();
    silentSamplesCount = 0;
    isSleeping = false;
}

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
    const bool mainSt  = loadParam (pMainStereo) >= 0.5f;

    const float mic1X = motionEffX[0];
    const float mic1Y = motionEffY[0];
    const float offAxisAngle = std::atan2 (std::abs (mic1X), 0.25f + mic1Y);
    const float offAxisNorm  = std::clamp (offAxisAngle / (juce::MathConstants<float>::pi * 0.42f), 0.0f, 1.0f);

    const bool fullVoicingChanged = force || srcIdx != lastSrcIdx || monIdx != lastMonIdx
                                 || mainSt != lastMainStereo || std::abs (drvAmt - lastDrvAmt) > 0.002f;
    if (fullVoicingChanged)
    {
        monitorVoicing.configure (srcIdx == 3, monIdx, drvAmt, offAxisNorm);
        cabVoicing.configure (srcIdx, monIdx, drvAmt, offAxisNorm, mainSt);
        lastSrcIdx     = srcIdx;
        lastMonIdx     = monIdx;
        lastDrvAmt     = drvAmt;
        lastOffAxis    = offAxisNorm;
        lastMainStereo = mainSt;
    }
    else if (std::abs (offAxisNorm - lastOffAxis) > 0.015f)
    {
        // Solo recalcula los 2-3 filtros dependientes del angulo off-axis (clave cuando 360 Motion anima Mic 1!)
        monitorVoicing.updateOffAxisOnly (offAxisNorm);
        cabVoicing.updateOffAxisOnly (offAxisNorm);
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

    for (size_t m = 0; m < 3; ++m)
    {
        const bool  mOn    = loadParam (pMicEqOn[m]) >= 0.5f;
        const int   mType  = static_cast<int> (loadParam (pMicEqType[m]));
        const float mHpf   = loadParam (pMicEqHpf[m]);
        const int   mLowF  = static_cast<int> (loadParam (pMicEqLowFreq[m]));
        const float mLow   = loadParam (pMicEqLow[m]);
        const int   mMidF  = static_cast<int> (loadParam (pMicEqMidFreq[m]));
        const float mMid   = loadParam (pMicEqMid[m]);
        const int   mHighF = static_cast<int> (loadParam (pMicEqHighFreq[m]));
        const float mHigh  = loadParam (pMicEqHigh[m]);
        auto& c = lastMicEq[m];

        if (force || mOn != c.on
            || (mOn && (mType != c.type || mLowF != c.lowF || mMidF != c.midF || mHighF != c.highF
                     || std::abs (mHpf - c.hpf) > 0.05f || std::abs (mLow - c.low) > 0.01f
                     || std::abs (mMid - c.mid) > 0.01f || std::abs (mHigh - c.high) > 0.01f)))
        {
            acousticEngine.updateMicEq (static_cast<int> (m) + 2, mOn, mType, mHpf, mLowF, mLow, mMidF, mMid, mHighF, mHigh);
            c.on = mOn; c.type = mType; c.lowF = mLowF; c.midF = mMidF; c.highF = mHighF;
            c.hpf = mHpf; c.low = mLow; c.mid = mMid; c.high = mHigh;
        }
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
    cfg.roomAttack        = loadParam (pRoomAttack);
    cfg.roomAirTail       = loadParam (pRoomAirTail);
    cfg.roomParallelCrush = parOn && (parRoute == 1);
    cfg.mainParallelCrush = parOn && (parRoute == 3);
    cfg.roomParallelAmt   = loadParam (pParCompAmt);

    for (size_t i = 0; i < 4; ++i)
    {
        cfg.micX[i]    = motionEffX[i];
        cfg.micY[i]    = motionEffY[i];
        cfg.micGain[i] = loadParam (pMicGain[i]);
    }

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

    const bool hqMode = loadParam (pHqMode) >= 0.5f;
    if (hqMode != lastHqMode)
    {
        lastHqMode = hqMode;
        setLatencySamples (hqMode ? consoleChain.getOversampledLatencySamples() : 0);
        isSleeping = false;
        silentSamplesCount = 0;
    }

    // Detector liviano de entrada para Smart Auto-Sleep + Input Monitoring / MIDI sin Play (-100 dBFS = 1e-5)
    float maxInAbs = 0.0f;
    const int scanCh = std::min (2, buffer.getNumChannels());
    for (int ch = 0; ch < scanCh; ++ch)
    {
        const auto* rPtr = buffer.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
        {
            const float a = std::abs (rPtr[i]);
            if (a > maxInAbs) maxInAbs = a;
        }
    }

    if (maxInAbs > 1.0e-5f)
    {
        isSleeping = false;
        silentSamplesCount = 0;
    }

    // Actualiza 360 Motion con deteccion de senal real (Input Monitoring / Command+K / teclado MIDI)
    updateMotionAnimator (numSamples, ! isSleeping);

    if (needsFilterRefresh.load (std::memory_order_acquire))
    {
        isSleeping = false;
        silentSamplesCount = 0;
    }

    if (maxInAbs <= 1.0e-5f && isSleeping)
    {
        buffer.clear();
        outputVuDb.store (-60.0f, std::memory_order_relaxed);
        consoleChain.clearGr();
        return;
    }

    if (getTotalNumInputChannels() == 1 && buffer.getNumChannels() >= 2)
        buffer.copyFrom (1, 0, buffer, 0, 0, numSamples);

    const float targetInGain = AnalogDspFast::fastDbToGain (loadParam (pInputGain));
    smoothedInGain.setTargetValue (targetInGain);
    if (smoothedInGain.isSmoothing() || std::abs (targetInGain - 1.0f) > 1.0e-5f)
        smoothedInGain.applyGain (buffer, numSamples);
    const bool forceRefresh = needsFilterRefresh.exchange (false, std::memory_order_acq_rel);
    updateFiltersAndChain (forceRefresh);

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
    float maxOutAbs = 0.0f;

    const bool doMonoCheck = monoCheckAtomic.load (std::memory_order_relaxed);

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
            }

            float xR = dataR[i];
            const float axR = std::abs (xR);
            if (axR > softThresh)
            {
                const float sh = softThresh + softHead * AnalogDspFast::fastTanh ((axR - softThresh) * invSoftHead);
                xR = (xR >= 0.0f) ? sh : -sh;
            }

            if (doMonoCheck)
            {
                const float mono = 0.5f * (xL + xR);
                xL = mono;
                xR = mono;
            }

            dataL[i] = xL;
            dataR[i] = xR;

            const float oL = std::abs (xL);
            const float oR = std::abs (xR);
            if (oL > maxOutAbs) maxOutAbs = oL;
            if (oR > maxOutAbs) maxOutAbs = oR;
            sumSqL += xL * xL;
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
            if (axL > maxOutAbs) maxOutAbs = axL;
            sumSqL += xL * xL;
        }
    }

    const float invN = 1.0f / static_cast<float> (numSamples);
    const float rms = 0.5f * (std::sqrt (sumSqL * invN) + std::sqrt (sumSqR * invN));
    outputVuDb.store (AnalogDspFast::fastGainToDb (rms + 1e-6f), std::memory_order_relaxed);

    // Entra a reposo (0.0% CPU) solo cuando ENTRADA y SALIDA llevan 1.2s bajo -96.5 dBFS (0 colas cortadas!)
    if (maxInAbs <= 1.0e-5f && maxOutAbs <= 1.5e-5f)
    {
        silentSamplesCount += numSamples;
        if (silentSamplesCount >= static_cast<int> (currentSampleRate * 1.2))
            isSleeping = true;
    }
    else
    {
        silentSamplesCount = 0;
    }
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

        restoreCustomCurveFromState();
        monoCheckAtomic.store (static_cast<bool> (apvts.state.getProperty ("monoCheck", false)), std::memory_order_relaxed);
        abInitialized = false;
        undoManager.clearUndoHistory();

        silentSamplesCount = 0;
        isSleeping = false;
        stateRevision.fetch_add (1, std::memory_order_relaxed);
        needsFilterRefresh.store (true, std::memory_order_release);
    }
}


void ShangriLiveStudioProcessor::restoreCustomCurveFromState()
{
    const juce::String curveStr = apvts.state.getProperty ("customMotionCurve").toString();
    if (curveStr.isEmpty())
        return;

    juce::StringArray tokens;
    tokens.addTokens (curveStr, ";", "");
    if (tokens.size() != MotionCurveEval::CustomPoints)
        return;

    for (int i = 0; i < MotionCurveEval::CustomPoints; ++i)
    {
        const auto& pair = tokens[i];
        const int comma = pair.indexOfChar (',');
        if (comma > 0)
        {
            const float cx = std::clamp (pair.substring (0, comma).getFloatValue(), -1.0f, 1.0f);
            const float cy = std::clamp (pair.substring (comma + 1).getFloatValue(), -1.0f, 1.0f);
            customCurveX[static_cast<size_t> (i)].store (cx, std::memory_order_relaxed);
            customCurveY[static_cast<size_t> (i)].store (cy, std::memory_order_relaxed);
        }
    }
}

void ShangriLiveStudioProcessor::performUndo()
{
    if (undoManager.undo())
    {
        restoreCustomCurveFromState();
        silentSamplesCount = 0;
        isSleeping = false;
        stateRevision.fetch_add (1, std::memory_order_relaxed);
        needsFilterRefresh.store (true, std::memory_order_release);
    }
}

void ShangriLiveStudioProcessor::performRedo()
{
    if (undoManager.redo())
    {
        restoreCustomCurveFromState();
        silentSamplesCount = 0;
        isSleeping = false;
        stateRevision.fetch_add (1, std::memory_order_relaxed);
        needsFilterRefresh.store (true, std::memory_order_release);
    }
}

void ShangriLiveStudioProcessor::selectAbSlot (int slotIdx)
{
    const int target = (slotIdx == 1) ? 1 : 0;
    if (! abInitialized)
    {
        abSlots[0] = apvts.copyState();
        abSlots[1] = apvts.copyState();
        abInitialized = true;
    }

    if (target == activeAbSlot)
        return;

    const auto curScale = apvts.state.getProperty ("uiScale", 1.0);
    const auto curMono  = apvts.state.getProperty ("monoCheck", false);
    const auto curLock  = apvts.state.getProperty ("ioLock", false);

    abSlots[static_cast<size_t> (activeAbSlot)] = apvts.copyState();
    activeAbSlot = target;

    auto nextState = abSlots[static_cast<size_t> (activeAbSlot)].createCopy();
    if (nextState.isValid())
    {
        nextState.setProperty ("uiScale",   curScale, nullptr);
        nextState.setProperty ("monoCheck", curMono,  nullptr);
        nextState.setProperty ("ioLock",    curLock,  nullptr);
        apvts.replaceState (nextState);
        restoreCustomCurveFromState();
        silentSamplesCount = 0;
        isSleeping = false;
        stateRevision.fetch_add (1, std::memory_order_relaxed);
        needsFilterRefresh.store (true, std::memory_order_release);
    }
}

void ShangriLiveStudioProcessor::copyActiveAbToOther()
{
    if (! abInitialized)
    {
        abSlots[0] = apvts.copyState();
        abSlots[1] = apvts.copyState();
        abInitialized = true;
    }
    const int other = 1 - activeAbSlot;
    abSlots[static_cast<size_t> (other)] = apvts.copyState();
}

juce::File ShangriLiveStudioProcessor::getPresetsRootFolder()
{
#if JUCE_MAC
    auto root = juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                    .getChildFile ("Library/Audio/Presets/Ben Bocaz Audio/Shangri-Live Studio");
#else
    auto root = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                    .getChildFile ("Ben Bocaz Audio/Shangri-Live Studio/Presets");
#endif
    return root;
}

bool ShangriLiveStudioProcessor::savePresetToFile (const juce::File& file)
{
    auto state = apvts.copyState();
    state.removeProperty ("uiScale", nullptr);
    state.removeProperty ("monoCheck", nullptr);
    state.removeProperty ("ioLock", nullptr);
    state.removeProperty ("currentPreset", nullptr);
    state.removeProperty ("currentPresetPath", nullptr);
    state.setProperty ("pluginName", "Shangri-Live Studio", nullptr);
    state.setProperty ("presetFormatVersion", 1, nullptr);

    if (auto xml = state.createXml())
    {
        file.getParentDirectory().createDirectory();
        return xml->writeTo (file);
    }
    return false;
}

bool ShangriLiveStudioProcessor::loadPresetFromFile (const juce::File& file, bool keepIoGains)
{
    if (! file.existsAsFile()) return false;
    auto xml = juce::XmlDocument::parse (file);
    if (! xml || ! xml->hasTagName (apvts.state.getType()))
        return false;

    const float savedIn  = loadParam (pInputGain);
    const float savedOut = loadParam (pOutputGain);
    const auto  curScale = apvts.state.getProperty ("uiScale", 1.0);
    const auto  curMono  = apvts.state.getProperty ("monoCheck", false);
    const auto  curLock  = apvts.state.getProperty ("ioLock", false);
    const auto  curSnap  = apvts.state.getProperty ("snapCenter", true);

    auto nextState = juce::ValueTree::fromXml (*xml);
    nextState.setProperty ("uiScale",   curScale, nullptr);
    nextState.setProperty ("monoCheck", curMono,  nullptr);
    nextState.setProperty ("ioLock",    curLock,  nullptr);
    if (! nextState.hasProperty ("snapCenter"))
        nextState.setProperty ("snapCenter", curSnap, nullptr);
    nextState.setProperty ("currentPresetPath", file.getFullPathName(), nullptr);

    undoManager.beginNewTransaction ("Load Preset");
    apvts.replaceState (nextState);

    if (keepIoGains)
    {
        if (auto* pIn = apvts.getParameter ("inputGain"))
            pIn->setValueNotifyingHost (pIn->convertTo0to1 (savedIn));
        if (auto* pOut = apvts.getParameter ("outputGain"))
            pOut->setValueNotifyingHost (pOut->convertTo0to1 (savedOut));
    }

    const juce::String irPath = apvts.state.getProperty ("customIRPath").toString();
    if (irPath.isNotEmpty())
    {
        const juce::File irFile (irPath);
        if (irFile.existsAsFile())
            acousticEngine.loadCustomImpulseResponse (irFile);
    }

    restoreCustomCurveFromState();
    silentSamplesCount = 0;
    isSleeping = false;
    stateRevision.fetch_add (1, std::memory_order_relaxed);
    needsFilterRefresh.store (true, std::memory_order_release);
    return true;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ShangriLiveStudioProcessor();
}
