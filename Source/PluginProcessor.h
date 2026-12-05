#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "BounceEngine.h"

class BounceProcessor : public juce::AudioProcessor
{
public:
    BounceProcessor();
    ~BounceProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.9; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static const juce::StringArray& syncNames();
    static double syncBeats (int index);   // durata della divisione in quarti

    // per i test: delay effettivo in ms con un certo BPM
    double delayMsFor (double bpm) const;

    juce::AudioProcessorValueTreeState apvts;

private:
    float param (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    bounce::Engine engine;
    double lastBpm = 140.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BounceProcessor)
};
