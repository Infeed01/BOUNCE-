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
    const double rr = 1.0 - 0.6 * paramValue ("ball") * 0.01;
    const int nb = jlimit (1, 4, (int) paramValue ("bounces") + (int) std::lround ((paramValue ("macro") * 0.01 - 0.5) * 4.0));
    double span = 0, sp = target;
    for (int j = 0; j < nb; ++j) { span += sp; sp *= rr; }
    return jlimit (120.0, 700.0, span + (double) paramValue ("length") + 70.0);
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

    // dove cadranno i prossimi rimbalzi (senza humanize/swing): il primo si trascina, gli altri seguono Ball
    const double target = proc.delayMsFor (bpm);
    {
        const double rr = 1.0 - 0.6 * paramValue ("ball") * 0.01;
        const int nb = jlimit (1, 4, (int) paramValue ("bounces") + (int) std::lround ((paramValue ("macro") * 0.01 - 0.5) * 4.0));
        double t = target, sp = target * rr;
        for (int j = 1; j < nb; ++j)
        {
            t += sp; sp *= rr;
            const float bx = msToX (t);
            g.setColour (kBounce.withAlpha (0.55f));
            g.drawLine (bx, r.getY() + 12, bx, r.getBottom(), 1.2f);
            g.setFont (FontOptions (10.0f));
            g.drawText (String (j + 1), Rectangle<float> (bx - 8, r.getY(), 16, 12), Justification::centred);
        }
    }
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

// ============================================================== sequencer
StepSequencer::StepSequencer (BounceProcessor& p) : proc (p) { startTimerHz (30); }

juce::RangedAudioParameter* StepSequencer::stepParam (int i) const { return proc.apvts.getParameter ("step" + String (i + 1)); }

void StepSequencer::timerCallback()
{
    const int st = proc.getCurrentStep();
    if (st != shownStep) { shownStep = st; repaint(); }
}

Rectangle<float> StepSequencer::cell (int i) const
{
    auto r = getLocalBounds().toFloat().reduced (10.0f, 6.0f);
    r.removeFromLeft (90.0f);
    const float gap = 10.0f, w = (r.getWidth() - 3 * gap) / 16.0f;   // spazio tra i gruppi da 4 (i quarti)
    return { r.getX() + i * w + (float) (i / 4) * gap + 2.0f, r.getY(), w - 4.0f, r.getHeight() };
}

int StepSequencer::cellAt (Point<float> pt) const
{
    for (int i = 0; i < 16; ++i) if (cell (i).expanded (2.0f, 0.0f).contains (pt)) return i;
    return -1;
}

void StepSequencer::paint (Graphics& g)
{
    g.fillAll (kBg);
    g.setColour (kText);
    g.setFont (FontOptions (12.0f, Font::bold));
    g.drawText ("STEPS", Rectangle<float> (10, 0, 86, (float) getHeight() / 2), Justification::centredLeft);
    g.setFont (FontOptions (10.0f));
    g.setColour (kText.withAlpha (0.5f));
    g.drawText ("clic / trascina", Rectangle<float> (10, (float) getHeight() / 2, 86, (float) getHeight() / 2 - 4), Justification::topLeft);
    for (int i = 0; i < 16; ++i)
    {
        const auto c = cell (i);
        const float v = proc.apvts.getRawParameterValue ("step" + String (i + 1))->load() * 0.01f;
        g.setColour (i % 4 == 0 ? Colour (0xff26262c) : kPlot);
        g.fillRoundedRectangle (c, 3.0f);
        if (v > 0.0f)
        {
            g.setColour (kBounce.withAlpha (0.35f + 0.65f * v));
            g.fillRoundedRectangle (c.withTrimmedTop (c.getHeight() * (1.0f - v)), 3.0f);
        }
        if (i == shownStep) { g.setColour (Colours::white.withAlpha (0.85f)); g.drawRoundedRectangle (c, 3.0f, 1.5f); }
        if (v > 0.0f && v < 1.0f)
        {
            g.setColour (kText);
            g.drawText (String ((int) std::round (v * 100)) + "%", c, Justification::centred);
        }
    }
}

void StepSequencer::mouseDown (const MouseEvent& e)
{
    dragCell = cellAt (e.position);
    if (dragCell < 0) return;
    dragStart = e.position; moved = false;
    auto* par = stepParam (dragCell);
    dragStartValue = par->convertFrom0to1 (par->getValue());
    par->beginChangeGesture();
}

void StepSequencer::mouseDrag (const MouseEvent& e)
{
    if (dragCell < 0) return;
    const float dy = dragStart.y - e.position.y;
    if (std::abs (dy) > 3.0f) moved = true;
    if (! moved) return;
    auto* par = stepParam (dragCell);
    const float v = jlimit (0.0f, 100.0f, dragStartValue + dy * 1.5f);
    par->setValueNotifyingHost (par->convertTo0to1 (v));
    repaint();
}

void StepSequencer::mouseUp (const MouseEvent&)
{
    if (dragCell < 0) return;
    auto* par = stepParam (dragCell);
    if (! moved) par->setValueNotifyingHost (par->convertTo0to1 (dragStartValue > 0.0f ? 0.0f : 100.0f));   // clic: acceso/spento
    par->endChangeGesture();
    dragCell = -1;
    repaint();
}

// ============================================================== spiegazioni
String BounceEditor::helpFor (const String& id)
{
    static const std::map<String, String> h {
        { "sync",        "On: the bounce follows the project tempo (Delay (Sync)). Off: you set the distance in milliseconds (Delay (ms))." },
        { "delaySync",   "Where the first bounce lands after the start of the kick, as a note value of the project tempo. 1/32 = one 32nd note later. T = triplet, D = dotted." },
        { "delayMs",     "Distance of the first bounce from the start of the kick, in milliseconds (used when Sync is off)." },
        { "offset",      "Fine shift of the bounce by ear, -20 to +20 ms, on top of the Delay. Works with Sync on too." },
        { "length",      "How long the copy of the punch is. Short = a tight knock, long = more of the kick's body." },
        { "source",      "Clean: the copy of the punch as it is. Driven: the copy goes through the distortion (Drive Type, Drive)." },
        { "driveType",   "Distortion model of the bounce: the same models as FORGE KICK, 4x oversampled. Metal (Key) and Metal Lock ring on the Key note, so they stay in tune." },
        { "character",   "Colour of the chosen distortion model (fold depth, edge, grit...), like Character in FORGE KICK." },
        { "slope",       "Steepness of the filter. 24 dB = rounder and more analog, 12 dB = more open and natural." },
        { "envMode",     "Follow: the filter opens on the hit and closes as the bounce fades, like Ableton's Auto Filter envelope. Open: the filter only opens, slowly, over Env Time." },
        { "tail",        "Shape of the bounce's volume. 0% = flat, cut like an audio clip. Higher = it fades out earlier and more naturally." },
        { "preset",      "Presets in three groups. KICK: INFEED Classic, Classic Up, Double Tap, Rubber Ball, Metal Heart, Formant Ghost, Triplet Drop, Gallop Drive, Ghost Train, Brake Room, Tunnel Rush. CREATIVE: Reverse Rush, Dub Drop, Gated Room, Vinyl Brake, Hat Ghost, Hat Roll, Hat Shuffle, Hat Rise, Hat Laser, Hat Room, Perc Reverse, GROOVENESS (put the HAT and PERC ones on that track). USER: yours, saved with SAVE." },
        { "variation",   "Tiny random changes on every hit (pitch, level, tone), so the bounce never sounds copy-pasted. 0% = every bounce identical." },
        { "key",         "The note Metal (Key) and Metal Lock ring on. Set it to the key of your track so the bounce stays in tune." },
        { "drive",       "How hard the bounce is distorted (only with Source = Driven). With Metal it also makes the ring longer." },
        { "lowCut",      "Removes everything below this frequency from the bounce, so it never touches your sub and the low end stays in phase." },
        { "filterType",  "Filter shape of the bounce. Low Pass = dark knock that opens up, Band Pass = nasal, High Pass = thin and sharp, Formant = a vowel going from 'O' to 'A'." },
        { "cutoff",      "Where the filter starts (closed). Lower = darker, more muffled bounce." },
        { "envAmount",   "How far the filter opens on the hit. 0% = stays closed. 15-20% = the classic INFEED bounce (about 3 octaves)." },
        { "envTime",     "Follow: how fast the filter closes again after the hit. Open: how long it takes to open." },
        { "resonance",   "Peak at the filter frequency. More = more whistle and character." },
        { "level",       "Volume of the bounce. The kick itself is never changed." },
        { "sensitivity", "How easily a kick is detected. Raise it for quiet ghost kicks, lower it if rumble or other sounds trigger bounces." },
        { "solo",        "Listen to the bounce only, to tune it. Turn it off when you mix!" },
        { "bounces",     "How many bounces each kick gets (1-4). The 1st lands on the Delay, the others after it, each one quieter, shorter and darker." },
        { "decay",       "How much quieter each bounce is than the one before (with 2 or more Bounces)." },
        { "ball",        "Spacing of the bounces (with 2 or more Bounces). 0% = evenly spaced, on the grid. Higher = they get closer and closer, like a ball bouncing to a stop." },
        { "pitch",       "Tunes the whole bounce up or down, in semitones." },
        { "pitchStep",   "Semitones added to each following bounce (with 2 or more Bounces): +7 = every bounce a fifth above the one before." },
        { "swing",       "Delays the bounces that land on off-beat 16ths, for a swung groove (100% = triplet feel). Works while the transport is playing." },
        { "humanize",    "Random timing shift of a few ms on every bounce, so the loop never sounds exactly the same." },
        { "macro",       "One knob for the whole bounce. 50% = your settings as they are. Up = more bounces, louder, brighter. Down = fewer, quieter, darker. Good for live." },
        { "steps",       "The 16 steps are the 16th notes of the bar; each one decides what a kick landing there does. Click a step to change its type: OFF (no bounce), B = Bounce, 2X = Double (an extra hit halfway), 8VB = Octave down, G = Ghost (quiet, short, dark), R = Roll (4 fast hits). Right-click goes back. Drag up/down to set its Chance (how often it plays). White frame = step playing now. With the transport stopped every kick gets a normal bounce." },
        { "revMix", "Reverse Swell amount. A reverb of the bounce played backwards, timed to end exactly on a kick: it swells into the hit. 0 = off." },
        { "revSize", "How long and dense the reverse swell is. Low = a short suck-in right before the kick; high = a longer, washier rise." },
        { "echoMix", "Echo amount. A tempo-synced ping-pong delay on the bounce only (the kick stays clean). 0 = off." },
        { "echoTime", "Echo time, locked to the project BPM." },
        { "echoFeedback", "How many repeats. Every repeat goes through the Tone filter and the Pitch shift again." },
        { "echoTone", "Low-pass on the repeats: lower = each repeat gets darker. Below 150 Hz is always cut, so the sub stays clean." },
        { "echoPitch", "Pitch shift per repeat, in semitones. -12 = every repeat drops an octave." },
        { "spaceMix", "Gated Space amount. A reverb that opens with the bounce and slams shut before the next kick. 0 = off." },
        { "spaceSize", "Room size of the Gated Space reverb." },
        { "spaceGate", "How long the space stays open, as a share of the gap between the bounce and the next kick. 100% = it closes right before the kick." },
        { "diveMix", "Pitch Dive amount. Every bounce slows down like a vinyl brake / tape stop, starting in tune. 100% = fully dived; 0 = off." },
        { "diveDepth", "How far the bounce falls, in semitones. 12 = one octave down." },
        { "diveTime", "How long the brake takes to reach the full depth. Short = a quick drop, long = a slow wind-down." },
        { "revOn", "Turns the Reverse Swell on or off without losing its settings." },
        { "echoOn", "Turns the Echo on or off without losing its settings." },
        { "spaceOn", "Turns the Gated Space on or off without losing its settings." },
        { "diveOn", "Turns the Pitch Dive on or off without losing its settings." },
        { "fill",        "Fill: every 2, 4 or 8 bars, the last beat of the bar plays the Fill Type on every step, ignoring the pattern and the chances. A built-in variation so the loop breathes." },
        { "fillType",    "What the fill plays: Double, Octave down, Ghost or Roll." },
        { "display",     "Last kick (grey) with its bounce (orange) on the project grid. Drag the orange line to move the bounce: it snaps to the grid. Cmd = free, double-click = Offset 0. Numbered lines = the other bounces." } };
    const auto it = h.find (id);
    return it != h.end() ? it->second : String();
}

void HelpBar::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (10.0f, 4.0f);
    g.setColour (Colour (0xff1d1d22));
    g.fillRoundedRectangle (r, 4.0f);
    r.reduce (10.0f, 2.0f);
    g.setColour (kBounce);
    g.setFont (FontOptions (12.0f, Font::bold));
    const float tw = title.isEmpty() ? 0.0f : (float) GlyphArrangement::getStringWidthInt (g.getCurrentFont(), title) + 12.0f;
    g.drawText (title, r.removeFromLeft (tw), Justification::centredLeft);
    g.setColour (kText);
    g.setFont (FontOptions (12.0f));
    g.drawFittedText (body, r.toNearestInt(), Justification::centredLeft, 2, 1.0f);
}

void BounceEditor::showDefaultHelp() { help.show ("", "Move the mouse over a control to see what it does."); }

void BounceEditor::mouseEnter (const MouseEvent& e)
{
    for (auto* c = e.eventComponent; c != nullptr && c != this; c = c->getParentComponent())
        if (auto it = helpOf.find (c); it != helpOf.end()) { help.show (it->second.first, helpFor (it->second.second)); return; }
}

void BounceEditor::mouseExit (const MouseEvent& e)
{
    // si lascia il testo finché si trascina, poi torna il suggerimento generale
    if (! e.mods.isAnyMouseButtonDown()) showDefaultHelp();
}

// ============================================================== editor
BounceEditor::BounceEditor (BounceProcessor& p) : AudioProcessorEditor (p), proc (p), display (p), sequencer (p)
{
    addAndMakeVisible (display);
    addAndMakeVisible (sequencer);
    addAndMakeVisible (help);
    showDefaultHelp();
    helpOf[&display] = { "DISPLAY", "display" };
    helpOf[&sequencer] = { "STEPS", "steps" };
    presetLabel.setText ("PRESET", dontSendNotification);
    presetLabel.setColour (Label::textColourId, kBounce);
    presetLabel.setFont (FontOptions (12.0f, Font::bold));
    addAndMakeVisible (presetLabel);
    for (int i = 0; i < proc.numPresets(); ++i) presetBox.addItem (proc.presetName (i), i + 1);
    presetBox.setTextWhenNothingSelected ("Choose a preset");
    presetBox.onChange = [this] { const int i = presetBox.getSelectedItemIndex(); if (i >= 0) proc.applyPreset (i); };
    addAndMakeVisible (presetBox);
    helpOf[&presetBox] = { "PRESET", "preset" };
    helpOf[&presetLabel] = { "PRESET", "preset" };
    presetBox.addMouseListener (this, true);
    display.addMouseListener (this, false);
    sequencer.addMouseListener (this, false);

    for (auto* par : proc.getParameters())
    {
        auto* rp = dynamic_cast<RangedAudioParameter*> (par);
        if (rp == nullptr || rp->paramID.startsWith ("step")) continue;   // gli step sono nel sequencer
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
        const std::pair<String, String> info { rp->getName (40).toUpperCase(), rp->paramID };
        helpOf[row.control.get()] = info;
        helpOf[row.label.get()] = info;
        row.control->addMouseListener (this, true);
        row.label->addMouseListener (this, false);
        rows.push_back (std::move (row));
    }

    const int perCol = ((int) rows.size() + 2) / 3;
    setSize (1080, 34 + 300 + 64 + 46 + perCol * 30 + 16);
}

BounceEditor::~BounceEditor() = default;

void BounceEditor::paint (Graphics& g) { g.fillAll (Colour (0xff18181b)); }

void BounceEditor::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop (34).reduced (12, 5);
    presetLabel.setBounds (top.removeFromLeft (64));
    presetBox.setBounds (top.removeFromLeft (260));
    display.setBounds (area.removeFromTop (300));
    sequencer.setBounds (area.removeFromTop (64));
    help.setBounds (area.removeFromTop (46));
    area.reduce (12, 8);
    const int perCol = ((int) rows.size() + 2) / 3, colW = area.getWidth() / 3;
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        const int col = i / perCol, row = i % perCol;
        Rectangle<int> cell (area.getX() + col * colW, area.getY() + row * 30, colW - 8, 26);
        rows[(size_t) i].label->setBounds (cell.removeFromLeft (105));
        cell.removeFromLeft (8);
        rows[(size_t) i].control->setBounds (cell);
    }
}
