#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "DSP/AnalogModules.h"
#include "DSP/LiveConcertFX.h"
#include "DSP/AcousticEngine.h"

class ShangriLiveStudioProcessor : public juce::AudioProcessor
{
public:
    ShangriLiveStudioProcessor();
    ~ShangriLiveStudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 7.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    void loadCustomIR (const juce::File& file);
    juce::String getLoadedIRName() const { return acousticEngine.getLoadedIRName(); }

    float getOutputVuDb() const { return outputVuDb.load(); }
    float getCompGrDb() const { return consoleChain.getMainCompGrDb(); }

    void setSoloStand (int idx) { soloStandIndex.store (idx); }
    int getSoloStand() const { return soloStandIndex.load(); }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    void updateFiltersAndChain (bool force = false);
    void processSourceVoicingStage (juce::AudioBuffer<float>& buffer, bool roomOn);
    void processRoomStage (juce::AudioBuffer<float>& buffer, int modeIdx, bool roomOn);
    void processConsoleStage (juce::AudioBuffer<float>& buffer, bool speakerBreakup, bool hqMode);
    void processLiveFxStage (const juce::AudioBuffer<float>& feedBuffer,
                             juce::AudioBuffer<float>& outputBuffer,
                             float extraPreDelayMs);
    void processChamberStage (const juce::AudioBuffer<float>& feedBuffer,
                              juce::AudioBuffer<float>& outputBuffer,
                              float extraPreDelayMs);

    double currentSampleRate = 44100.0;

    MonitorVoicingStage monitorVoicing;
    CabinetVoicingStage cabVoicing;

    LiveConcertFX liveConcertFX;
    OversampledConsoleChain consoleChain;
    AcousticEngine acousticEngine;

    juce::AudioBuffer<float> chamberScratch;
    juce::AudioBuffer<float> dryTapBuffer;
    juce::SmoothedValue<float> smoothedOutGain { 1.0f };

    std::atomic<float> outputVuDb { -60.0f };
    std::atomic<int> soloStandIndex { -1 };

    int lastSrcIdx = -1, lastMonIdx = -1;
    float lastDrvAmt = -1.0f;
    float lastOffAxis = -1.0f;
    int lastEqType = -1, lastTubeModel = -1, lastLowF = -1, lastMidF = -1, lastHighF = -1;
    float lastHpf = -1.0f, lastLow = -99.0f, lastMid = -99.0f, lastHigh = -99.0f;
    int lastCompType = -1;
    float lastThresh = -99.0f;
    bool lastScLink = false, lastScFilter = false;
    bool lastHqMode = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShangriLiveStudioProcessor)
};
