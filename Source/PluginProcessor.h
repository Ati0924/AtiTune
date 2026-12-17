#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PitchCore.h"

class AtiTuneProcessor : public juce::AudioProcessor
{
public:
    AtiTuneProcessor();
    ~AtiTuneProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { core.reset(); }
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    // bypass keeps the plugin latency, so tracks stay in time when the host bypasses it
    void processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { processBlock (b, m); }
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "AtiTune"; }
    bool acceptsMidi() const override { return true; } // optional "MIDI Target" mode
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    // factory presets (correction character only; key / scale / notes are left alone)
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentPreset; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- key detection helpers used by the editor
    void startKeyLearning();
    struct KeyResult { bool ok = false; int root = 0; bool minor = false; float confidence = 0.f; float seconds = 0.f; };
    KeyResult finishKeyLearning(); // stops learning and (if enough material) writes Key + Scale parameters

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static float rangeToMinHz (int choice);
    std::array<bool, 12> currentAllowedNotes() const; // scale AND note buttons (ignores MIDI)

    juce::AudioProcessorValueTreeState apvts;
    atitune::PitchCorrector core;

private:
    void setParamPlain (const juce::String& id, float plainValue);

    std::atomic<float>* pRetune;
    std::atomic<float>* pHumanize;
    std::atomic<float>* pFlex;
    std::atomic<float>* pVibrato;
    std::atomic<float>* pTranspose;
    std::atomic<float>* pRefA;
    std::atomic<float>* pMix;
    std::atomic<float>* pGate;
    std::atomic<float>* pMidi;
    std::atomic<float>* pKey;
    std::atomic<float>* pScale;
    std::atomic<float>* pRange;
    std::atomic<float>* pBypass;
    std::atomic<float>* pNote[12];
    juce::AudioParameterBool* bypassParam = nullptr;
    int numCh = 2;
    int currentPreset = 0;
    std::array<int, 128> heldCount {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AtiTuneProcessor)
};
