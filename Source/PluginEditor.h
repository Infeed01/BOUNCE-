#pragma once
#include "PluginProcessor.h"
#include <map>

// Display del palleggio: l'ultimo kick (grigio) con il suo bounce (arancio) sulla griglia del progetto.
// Trascinando si sposta il bounce: si aggancia alle divisioni (Cmd = libero, doppio clic = Offset a 0).
class BounceDisplay : public juce::Component, private juce::Timer
{
public:
    explicit BounceDisplay (BounceProcessor&);
    ~BounceDisplay() override { stopTimer(); }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    // usato anche dai test: dove andrebbe il bounce trascinandolo a "ms" (aggancio o libero)
    void applyDragTo (double ms, bool free);

private:
    void timerCallback() override;
    juce::Rectangle<float> plotArea() const;
    double viewMs() const;
    float msToX (double ms) const;
    double xToMs (float x) const;
    float paramValue (const char* id) const { return proc.apvts.getRawParameterValue (id)->load(); }
    void setParam (const char* id, float value);

    BounceProcessor& proc;
    bounce::Snapshot snap;
    bool dragging = false;
    juce::StringArray gestures;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BounceDisplay)
};

// Sequencer a 16 step (sedicesimi della battuta): clic = acceso/spento, trascina su/giù = probabilità.
class StepSequencer : public juce::Component, private juce::Timer
{
public:
    explicit StepSequencer (BounceProcessor&);
    ~StepSequencer() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    juce::Rectangle<float> cell (int i) const;
    int cellAt (juce::Point<float>) const;
    juce::RangedAudioParameter* stepParam (int i) const;

    BounceProcessor& proc;
    int dragCell = -1, shownStep = -2;
    float dragStartValue = 0;
    juce::Point<float> dragStart;
    bool moved = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StepSequencer)
};

// Riga di spiegazione: nome del controllo + cosa fa (come in FORGE KICK), mentre lo tocchi.
class HelpBar : public juce::Component
{
public:
    void show (const juce::String& name, const juce::String& text) { title = name; body = text; repaint(); }
    void paint (juce::Graphics&) override;
private:
    juce::String title, body;
};

class BounceEditor : public juce::AudioProcessorEditor
{
public:
    explicit BounceEditor (BounceProcessor&);
    ~BounceEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    BounceDisplay& getDisplay() { return display; }
    static juce::String helpFor (const juce::String& id);   // testo di aiuto (anche per i test)

private:
    struct Row
    {
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<juce::Component> control;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> buttonAtt;
    };

    BounceProcessor& proc;
    BounceDisplay display;
    StepSequencer sequencer;
    HelpBar help;
    juce::ComboBox presetBox;
    juce::Label presetLabel;
    std::vector<Row> rows;
    std::map<juce::Component*, std::pair<juce::String, juce::String>> helpOf;   // componente -> (nome, id)
    void showDefaultHelp();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BounceEditor)
};
