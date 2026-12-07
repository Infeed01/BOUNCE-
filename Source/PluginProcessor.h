#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "BounceEngine.h"
#include <cstring>
#include <string>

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
    double getTailLengthSeconds() const override { return 8.0; }   // palleggio (3.1 s) + code di Echo e Space

    struct Preset { juce::String name; std::vector<std::pair<juce::String, float>> values; };
    static const std::vector<Preset>& factoryPresets();
    // i preset stanno nell'interfaccia (applyPreset), non nei "programmi" dell'host: così l'host non crea
    // un parametro Program automatizzabile che sovrascrive 21 parametri
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "BOUNCE"; }
    // banca dei preset: fabbrica (Kick, Creative), fabbrica modificati da Matteo, preset dell'utente (file)
    enum PresetKind { factory = 0, factoryEdited = 1, user = 2 };
    struct PresetEntry { juce::String name, category; int kind = factory; juce::File file; std::vector<std::pair<juce::String, float>> values; bool full = false; };
    static juce::String factoryCategory (const juce::String& name);
    static juce::File defaultPresetFolder();
    void setPresetFolder (const juce::File& f) { presetFolder = f; refreshPresets(); }   // i test usano una cartella temporanea
    juce::File getPresetFolder() const { return presetFolder; }
    void refreshPresets();
    void applyPreset (int index);                      // dall'interfaccia, con gesture per l'automazione
    bool savePreset (const juce::String& name, const juce::String& category);   // stesso nome di un preset di fabbrica = lo sostituisce
    bool deletePreset (int index);                     // preset dell'utente: cancellato; di fabbrica modificato: torna all'originale
    int getPresetIndex() const { return presetIndex.load(); }
    int numPresets() const { const juce::ScopedLock sl (bankLock); return (int) bank.size(); }
    PresetEntry presetAt (int i) const { const juce::ScopedLock sl (bankLock); return juce::isPositiveAndBelow (i, (int) bank.size()) ? bank[(size_t) i] : PresetEntry(); }
    juce::String presetName (int i) const { return presetAt (i).name; }
    int presetsVersion() const { return bankVersion.load(); }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static const juce::StringArray& syncNames();
    static const juce::StringArray& stepTypeNames();
    static const juce::StringArray& echoNames();
    static double echoBeats (int i);
    static double syncBeats (int index);   // durata della divisione in quarti

    // per i test: delay effettivo in ms con un certo BPM
    double delayMsFor (double bpm) const;

    // display: ultimo kick catturato e tempo del progetto
    bool getSnapshot (bounce::Snapshot& dst, uint32_t lastSeq) const { return engine.copySnapshot (dst, lastSeq); }
    double getBpm() const { return bpmForUi.load(); }
    int getCurrentStep() const { return engine.lastStep.load(); }
    int64_t getHitCount() const { return hitCountUi.load(); }

    juce::AudioProcessorValueTreeState apvts;

private:
    // puntatori ai parametri trovati una volta sola nel costruttore (niente ricerche per nome nel blocco audio)
    float param (const char* id) const
    {
        for (const auto& [name, ptr] : cache) if (std::strcmp (name, id) == 0) return ptr->load();
        return apvts.getRawParameterValue (id)->load();
    }
    std::vector<std::pair<const char*, std::atomic<float>*>> cache;
    std::vector<std::string> cacheNames;
    bounce::Engine engine;
    double lastBpm = 140.0;
    std::atomic<int> presetIndex { 0 };
    std::vector<PresetEntry> bank;
    juce::CriticalSection bankLock;
    std::atomic<int> bankVersion { 0 };
    juce::File presetFolder;
    juce::String currentPresetName { "INFEED Classic" };
    int findPreset (const juce::String& name) const;
    std::atomic<double> bpmForUi { 140.0 };
    std::atomic<int64_t> hitCountUi { 0 };
    std::array<std::atomic<float>*, 16> stepParams {};
    std::array<std::atomic<float>*, 16> typeParams {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BounceProcessor)
};
