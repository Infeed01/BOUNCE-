#include "PluginEditor.h"

using namespace juce;

namespace
{
const Colour kBg (0xff121214), kPlot (0xff0b0b0d), kKick (0xff9a9aa2), kBounce (0xffff7a1a),
             kGridMain (0xff5a5a66), kGridSub (0xff2c2c34), kTriplet (0xff3d5c7a), kText (0xffd8d8de);

String fractionLabel (int k64)   // k64/64 di nota intera (k pari) -> "1/32", "3/32", "1/16", "1/8"...
{
    int num = k64, den = 64;
    while (num % 2 == 0 && den > 1) { num /= 2; den /= 2; }
    return String (num) + "/" + String (den);
}
}

// ============================================================== display
BounceDisplay::BounceDisplay (BounceProcessor& p) : proc (p)
{
    setMouseCursor (MouseCursor::LeftRightResizeCursor);
    proc.getSnapshot (snap, 0);   // se un kick è già passato, si vede subito
    startTimerHz (30);
}

void BounceDisplay::timerCallback()
{
    if (proc.getSnapshot (snap, snap.seq)) repaint();
    else if (dragging) repaint();
}

Rectangle<float> BounceDisplay::plotArea() const { return getLocalBounds().toFloat().reduced (10.0f, 8.0f).withTrimmedTop (22.0f).withTrimmedBottom (18.0f); }

double BounceDisplay::viewMs() const
{
    const double target = proc.delayMsFor (proc.getBpm());
    return jlimit (120.0, 700.0, target + (double) paramValue ("length") + 70.0);
}

float BounceDisplay::msToX (double ms) const
{
    const auto r = plotArea();
    const double pre = 5.0;
    return r.getX() + (float) ((ms + pre) / (viewMs() + pre)) * r.getWidth();
}

double BounceDisplay::xToMs (float x) const
{
    const auto r = plotArea();
    const double pre = 5.0;
    return (double) ((x - r.getX()) / r.getWidth()) * (viewMs() + pre) - pre;
}

void BounceDisplay::paint (Graphics& g)
{
    g.fillAll (kBg);
    const auto r = plotArea();
    g.setColour (kPlot);
    g.fillRoundedRectangle (r, 4.0f);

    const double bpm = proc.getBpm(), beatMs = 60000.0 / jlimit (30.0, 400.0, bpm), vMs = viewMs();

    // griglia del progetto: 1/64 (fine), 1/32, 1/16, 1/8 (sempre più marcate) + terzine (blu, tratteggiate)
    g.setFont (FontOptions (11.0f));
    for (int k = 1; k * beatMs / 16.0 <= vMs; ++k)
    {
        const float x = msToX (k * beatMs / 16.0);
        const bool l8 = k % 8 == 0, l16 = k % 4 == 0, l32 = k % 2 == 0;
        g.setColour (l8 ? kGridMain.brighter (0.3f) : l16 ? kGridMain : l32 ? kGridMain.darker (0.35f) : kGridSub);
        g.drawLine (x, r.getY(), x, r.getBottom(), l16 ? 1.5f : 1.0f);
        if (l32)
        {
            g.setColour (kText.withAlpha (l16 ? 0.9f : 0.55f));
            g.drawText (fractionLabel (k), Rectangle<float> (x - 22, r.getBottom() + 2, 44, 14), Justification::centred);
        }
    }
    for (int k = 1; k * beatMs / 12.0 <= vMs; ++k)   // terzine di 1/32 (1/32T) e 1/16T
    {
        if (k % 3 == 0) continue;                     // coincide con una linea dritta
        const float x = msToX (k * beatMs / 12.0);
        g.setColour (kTriplet.withAlpha (k % 2 == 0 ? 0.9f : 0.55f));
        const float dash[] = { 3.0f, 3.0f };
        g.drawDashedLine (Line<float> (x, r.getY(), x, r.getBottom()), dash, 2, 1.0f);
    }

    // inizio del kick
    g.setColour (kText.withAlpha (0.8f));
    g.drawLine (msToX (0.0), r.getY(), msToX (0.0), r.getBottom(), 1.5f);

    // forme d'onda: kick (grigio) e palleggio (arancio) con la stessa scala, così si vede il livello vero
    if (snap.n > 0)
    {
        float peak = 1e-6f;
        for (int i = 0; i < snap.n; ++i) peak = jmax (peak, std::abs (snap.in[(size_t) i]));
        const float mid = r.getCentreY(), half = r.getHeight() * 0.45f / peak;
        auto drawWave = [&] (const std::vector<float>& data, Colour c, float alpha)
        {
            Path path;
            const int x0 = (int) r.getX(), x1 = (int) r.getRight();
            for (int x = x0; x < x1; ++x)
            {
                const double ms0 = xToMs ((float) x), ms1 = xToMs ((float) x + 1);
                const int i0 = (int) ((ms0 + snap.preMs) * snap.sr * 0.001), i1 = (int) ((ms1 + snap.preMs) * snap.sr * 0.001);
                if (i1 <= 0 || i0 >= snap.n) continue;
                float lo = 0, hi = 0;
                for (int i = jmax (0, i0); i <= jmin (snap.n - 1, i1); ++i) { lo = jmin (lo, data[(size_t) i]); hi = jmax (hi, data[(size_t) i]); }
                if ((hi - lo) * half < 0.5f) continue;   // silenzio: niente riga piatta
                path.addRectangle ((float) x, mid - hi * half, 1.0f, (hi - lo) * half);
            }
            g.setColour (c.withAlpha (alpha));
            g.fillPath (path);
        };
        drawWave (snap.in, kKick, 0.75f);
        drawWave (snap.wet, kBounce, 0.95f);
    }
    else
    {
        g.setColour (kText.withAlpha (0.6f));
        g.drawText ("Fai suonare il kick: qui compare l'ultimo colpo con il suo palleggio", r, Justification::centred);
    }

    // dove cadrà il prossimo palleggio (impostazioni attuali)
    const double target = proc.delayMsFor (bpm);
    const float tx = msToX (target);
    g.setColour (kBounce);
    g.drawLine (tx, r.getY(), tx, r.getBottom(), 2.0f);
    Path handle;
    handle.addTriangle (tx - 7, r.getY(), tx + 7, r.getY(), tx, r.getY() + 10);
    g.fillPath (handle);

    const bool sync = paramValue ("sync") > 0.5f;
    const float off = paramValue ("offset");
    String where = sync ? BounceProcessor::syncNames()[(int) paramValue ("delaySync")] : String ("libero");
    if (std::abs (off) >= 0.05f) where += (off > 0 ? " +" : " ") + String (off, 1) + " ms";
    String head = "BOUNCE a " + String (target, 1) + " ms  (" + where + ")    BPM " + String (bpm, 1);
    if (snap.n > 0 && std::abs (snap.delayMs - target) > 0.5) head += "    ultimo colpo: " + String (snap.delayMs, 1) + " ms";
    g.setColour (kText);
    g.setFont (FontOptions (13.0f, Font::bold));
    g.drawText (head, Rectangle<float> (r.getX(), 4, r.getWidth(), 18), Justification::centredLeft);
    g.setFont (FontOptions (11.0f));
    g.setColour (kText.withAlpha (0.55f));
    g.drawText ("Trascina: si aggancia alla griglia  |  Cmd = libero  |  doppio clic = Offset 0",
                Rectangle<float> (r.getX(), 4, r.getWidth(), 18), Justification::centredRight);
}

void BounceDisplay::setParam (const char* id, float value)
{
    if (auto* par = proc.apvts.getParameter (id))
        par->setValueNotifyingHost (par->convertTo0to1 (value));
}

void BounceDisplay::applyDragTo (double ms, bool free)
{
    const double beatMs = 60000.0 / jlimit (30.0, 400.0, proc.getBpm());
    if (paramValue ("sync") > 0.5f)
    {
        // a tempo: la divisione più vicina; libero = divisione più vicina + Offset fine
        int best = 0;
        for (int i = 1; i < BounceProcessor::syncNames().size(); ++i)
            if (std::abs (BounceProcessor::syncBeats (i) * beatMs - ms) < std::abs (BounceProcessor::syncBeats (best) * beatMs - ms)) best = i;
        setParam ("delaySync", (float) best);
        setParam ("offset", free ? (float) jlimit (-20.0, 20.0, ms - BounceProcessor::syncBeats (best) * beatMs) : 0.0f);
    }
    else
    {
        // in ms: aggancio alle linee della griglia (1/64 e terzine); libero = il punto esatto
        double target = ms;
        if (! free)
        {
            double bestMs = beatMs / 16.0;
            for (double step : { beatMs / 16.0, beatMs / 12.0 })
                for (int k = 1; k * step <= 650.0; ++k)
                    if (std::abs (k * step - ms) < std::abs (bestMs - ms)) bestMs = k * step;
            target = bestMs;
            setParam ("offset", 0.0f);
        }
        else target = ms - paramValue ("offset");
        setParam ("delayMs", (float) jlimit (8.0, 600.0, target));
    }
}

void BounceDisplay::mouseDown (const MouseEvent& e)
{
    dragging = true;
    gestures = { "delaySync", "offset", "delayMs" };
    for (auto& id : gestures) if (auto* par = proc.apvts.getParameter (id)) par->beginChangeGesture();
    applyDragTo (xToMs ((float) e.x), e.mods.isCommandDown());
    repaint();
}

void BounceDisplay::mouseDrag (const MouseEvent& e)
{
    applyDragTo (xToMs ((float) e.x), e.mods.isCommandDown());
    repaint();
}

void BounceDisplay::mouseUp (const MouseEvent&)
{
    for (auto& id : gestures) if (auto* par = proc.apvts.getParameter (id)) par->endChangeGesture();
    gestures.clear();
    dragging = false;
}

void BounceDisplay::mouseDoubleClick (const MouseEvent&)
{
    setParam ("offset", 0.0f);
    repaint();
}

// ============================================================== editor
BounceEditor::BounceEditor (BounceProcessor& p) : AudioProcessorEditor (p), proc (p), display (p)
{
    addAndMakeVisible (display);

    for (auto* par : proc.getParameters())
    {
        auto* rp = dynamic_cast<RangedAudioParameter*> (par);
        if (rp == nullptr) continue;
        Row row;
        row.label = std::make_unique<Label> (String(), rp->getName (40));
        row.label->setColour (Label::textColourId, Colour (0xffd8d8de));
        row.label->setJustificationType (Justification::centredRight);
        addAndMakeVisible (*row.label);

        if (auto* choice = dynamic_cast<AudioParameterChoice*> (rp))
        {
            auto box = std::make_unique<ComboBox>();
            box->addItemList (choice->choices, 1);
            row.comboAtt = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, rp->paramID, *box);
            row.control = std::move (box);
        }
        else if (dynamic_cast<AudioParameterBool*> (rp) != nullptr)
        {
            auto b = std::make_unique<ToggleButton> ("On");
            row.buttonAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, rp->paramID, *b);
            row.control = std::move (b);
        }
        else
        {
            auto s = std::make_unique<Slider> (Slider::LinearHorizontal, Slider::TextBoxRight);
            s->setTextBoxStyle (Slider::TextBoxRight, false, 80, 20);
            s->setColour (Slider::thumbColourId, Colour (0xffff7a1a));
            s->setColour (Slider::trackColourId, Colour (0xff7a3a10));
            row.sliderAtt = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, rp->paramID, *s);
            row.control = std::move (s);
        }
        addAndMakeVisible (*row.control);
        rows.push_back (std::move (row));
    }

    const int perCol = ((int) rows.size() + 1) / 2;
    setSize (900, 300 + perCol * 30 + 16);
}

BounceEditor::~BounceEditor() = default;

void BounceEditor::paint (Graphics& g) { g.fillAll (Colour (0xff18181b)); }

void BounceEditor::resized()
{
    auto area = getLocalBounds();
    display.setBounds (area.removeFromTop (300));
    area.reduce (12, 8);
    const int perCol = ((int) rows.size() + 1) / 2, colW = area.getWidth() / 2;
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        const int col = i / perCol, row = i % perCol;
        Rectangle<int> cell (area.getX() + col * colW, area.getY() + row * 30, colW - 8, 26);
        rows[(size_t) i].label->setBounds (cell.removeFromLeft (120));
        cell.removeFromLeft (8);
        rows[(size_t) i].control->setBounds (cell);
    }
}
