#pragma once
#include "PluginProcessor.h"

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

class BounceEditor : public juce::AudioProcessorEditor
{
public:
    explicit BounceEditor (BounceProcessor&);
    ~BounceEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    BounceDisplay& getDisplay() { return display; }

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
    std::vector<Row> rows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BounceEditor)
};
