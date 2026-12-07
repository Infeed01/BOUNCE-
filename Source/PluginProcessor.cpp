#include "PluginProcessor.h"
#include "PluginEditor.h"
#if ! BOUNCE_NO_WEBVIEW
 #include "WebEditor.h"
#endif

using namespace juce;

const StringArray& BounceProcessor::echoNames()
{
    static const StringArray n { "1/16", "1/8T", "1/8", "1/8D", "1/4", "1/4D" };
    return n;
}

double BounceProcessor::echoBeats (int i)
{
    static const double b[] = { 0.25, 1.0 / 3, 0.5, 0.75, 1.0, 1.5 };
    return b[jlimit (0, 5, i)];
}

const StringArray& BounceProcessor::stepTypeNames()
{
    static const StringArray n { "Off", "Bounce", "Double", "Octave", "Ghost", "Roll" };
    return n;
}

const StringArray& BounceProcessor::syncNames()
{
    static const StringArray n { "1/64", "1/32T", "1/32", "1/16T", "1/32D", "1/16", "1/8T", "1/16D", "1/8" };
    return n;
}

double BounceProcessor::syncBeats (int i)
{
    static const double b[] = { 1.0 / 16, 1.0 / 12, 1.0 / 8, 1.0 / 6, 3.0 / 16, 1.0 / 4, 1.0 / 3, 3.0 / 8, 1.0 / 2 };
    return b[jlimit (0, 8, i)];
}

AudioProcessorValueTreeState::ParameterLayout BounceProcessor::createLayout()
{
    using F = AudioParameterFloat;
    using A = AudioParameterFloatAttributes;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    auto ms = A().withLabel ("ms").withStringFromValueFunction ([] (float v, int) { return String (v, v < 10 ? 1 : 0) + " ms"; });
    auto hz = A().withLabel ("Hz").withStringFromValueFunction ([] (float v, int) { return v >= 1000 ? String (v / 1000.0f, 2) + " kHz" : String ((int) std::round (v)) + " Hz"; })
                 .withValueFromStringFunction ([] (const String& t)   // capisce "1.2k", "1.2 kHz", "800 Hz", "800"
                 {
                     const float v = t.retainCharacters ("0123456789.,-").replaceCharacter (',', '.').getFloatValue();
                     return t.containsIgnoreCase ("k") ? v * 1000.0f : v;
                 });
    auto pct = A().withLabel ("%").withStringFromValueFunction ([] (float v, int) { return String ((int) std::round (v)) + " %"; });
    auto db = A().withLabel ("dB").withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; });

    auto skewed = [] (float lo, float hi, float centre) { NormalisableRange<float> r (lo, hi); r.setSkewForCentre (centre); return r; };

    // Timing
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "sync", 1 }, "Sync", true));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "delaySync", 1 }, "Delay (Sync)", syncNames(), 8));   // 1/8: il palleggio classico di INFEED
    p.push_back (std::make_unique<F> (ParameterID { "delayMs", 1 }, "Delay (ms)", skewed (8.0f, 600.0f, 60.0f), 45.0f, ms));
    p.push_back (std::make_unique<F> (ParameterID { "offset", 1 }, "Offset", NormalisableRange<float> (-20.0f, 20.0f, 0.1f), 0.0f,
                                      A().withLabel ("ms").withStringFromValueFunction ([] (float v, int) { return (v > 0 ? "+" : "") + String (v, 1) + " ms"; })));
    p.push_back (std::make_unique<F> (ParameterID { "length", 1 }, "Length", skewed (5.0f, 250.0f, 40.0f), 60.0f, ms));
    // Sorgente
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "source", 1 }, "Source", StringArray { "Clean", "Driven" }, 0));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "driveType", 1 }, "Drive Type", StringArray { "Soft", "Hard", "Fold", "Metal (Key)", "Tri Fold", "Laser", "Diode", "Rectify", "Fuzz", "Crush", "Ring Metal", "Metal Lock" }, 0));
    p.push_back (std::make_unique<F> (ParameterID { "character", 1 }, "Character", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 30.0f, pct));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Key", StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 5));
    p.push_back (std::make_unique<F> (ParameterID { "drive", 1 }, "Drive", NormalisableRange<float> (0.0f, 36.0f, 0.1f), 12.0f, db));
    // Filtri
    p.push_back (std::make_unique<F> (ParameterID { "tail", 1 }, "Tail Shape", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 25.0f, pct));
    p.push_back (std::make_unique<F> (ParameterID { "lowCut", 1 }, "Low Cut", skewed (120.0f, 500.0f, 200.0f), 120.0f, hz));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "filterType", 1 }, "Filter Type", StringArray { "Low Pass", "Band Pass", "High Pass", "Formant" }, 0));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "slope", 1 }, "Slope", StringArray { "12 dB", "24 dB" }, 1));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "envMode", 1 }, "Env Mode", StringArray { "Follow", "Open" }, 1));
    p.push_back (std::make_unique<F> (ParameterID { "cutoff", 1 }, "Cutoff", skewed (40.0f, 18000.0f, 800.0f), 70.0f, hz));
    p.push_back (std::make_unique<F> (ParameterID { "envAmount", 1 }, "Env Amount", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 14.0f, pct));
    p.push_back (std::make_unique<F> (ParameterID { "envTime", 1 }, "Env Time", skewed (1.0f, 300.0f, 40.0f), 25.0f, ms));
    p.push_back (std::make_unique<F> (ParameterID { "resonance", 1 }, "Resonance", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 20.0f, pct));
    // Uscita e rilevamento
    p.push_back (std::make_unique<F> (ParameterID { "level", 1 }, "Bounce Level", NormalisableRange<float> (-48.0f, 12.0f, 0.1f), 8.0f, db));
    p.push_back (std::make_unique<F> (ParameterID { "sensitivity", 1 }, "Sensitivity", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f, pct));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "solo", 1 }, "Bounce Solo", false));

    // Fase 2: multi-bounce, pitch, groove, macro
    auto st = A().withLabel ("st").withStringFromValueFunction ([] (float v, int) { const int n = (int) std::round (v); return (n > 0 ? "+" : "") + String (n) + " st"; });
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "bounces", 1 }, "Bounces", 1, 4, 1));
    p.push_back (std::make_unique<F> (ParameterID { "decay", 1 }, "Decay", NormalisableRange<float> (-24.0f, 0.0f, 0.1f), -6.0f, db));
    p.push_back (std::make_unique<F> (ParameterID { "ball", 1 }, "Ball Curve", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, pct));
    p.push_back (std::make_unique<F> (ParameterID { "pitch", 1 }, "Pitch", NormalisableRange<float> (-12.0f, 12.0f, 1.0f), 0.0f, st));
    p.push_back (std::make_unique<F> (ParameterID { "pitchStep", 1 }, "Pitch Step", NormalisableRange<float> (-12.0f, 12.0f, 1.0f), 0.0f, st));
    p.push_back (std::make_unique<F> (ParameterID { "swing", 1 }, "Swing", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, pct));
    p.push_back (std::make_unique<F> (ParameterID { "humanize", 1 }, "Humanize", NormalisableRange<float> (0.0f, 10.0f, 0.1f), 0.0f, ms));
    p.push_back (std::make_unique<F> (ParameterID { "variation", 1 }, "Variation", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 30.0f, pct));
    p.push_back (std::make_unique<F> (ParameterID { "macro", 1 }, "BOUNCE Macro", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f, pct));
    // pagina FX: effetti sul solo palleggio (Mix 0 = spento)
    p.push_back (std::make_unique<F> (ParameterID { "revMix", 1 }, "Reverse Mix", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, pct));
    p.push_back (std::make_unique<F> (ParameterID { "revSize", 1 }, "Reverse Size", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f, pct));
    p.push_back (std::make_unique<F> (ParameterID { "echoMix", 1 }, "Echo Mix", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, pct));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "echoTime", 1 }, "Echo Time", echoNames(), 2));
    p.push_back (std::make_unique<F> (ParameterID { "echoFeedback", 1 }, "Echo Feedback", NormalisableRange<float> (0.0f, 90.0f, 0.1f), 45.0f, pct));
    p.push_back (std::make_unique<F> (ParameterID { "echoTone", 1 }, "Echo Tone", skewed (300.0f, 18000.0f, 2500.0f), 4000.0f, hz));
    p.push_back (std::make_unique<F> (ParameterID { "echoPitch", 1 }, "Echo Pitch", NormalisableRange<float> (-12.0f, 12.0f, 1.0f), 0.0f, st));
    p.push_back (std::make_unique<F> (ParameterID { "spaceMix", 1 }, "Space Mix", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, pct));
    p.push_back (std::make_unique<F> (ParameterID { "spaceSize", 1 }, "Space Size", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 40.0f, pct));
    p.push_back (std::make_unique<F> (ParameterID { "spaceGate", 1 }, "Space Gate", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 70.0f, pct));
    for (int i = 1; i <= 16; ++i)
        p.push_back (std::make_unique<F> (ParameterID { "step" + String (i), 1 }, "Chance " + String (i), NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f, pct));
    for (int i = 1; i <= 16; ++i)
        p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "type" + String (i), 1 }, "Type " + String (i), stepTypeNames(), 1));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "fill", 1 }, "Fill", StringArray { "Off", "2 Bars", "4 Bars", "8 Bars" }, 0));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "fillType", 1 }, "Fill Type", StringArray { "Double", "Octave", "Ghost", "Roll" }, 3));

    return { p.begin(), p.end() };
}

BounceProcessor::BounceProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "BOUNCE", createLayout())
{
    for (int i = 0; i < 16; ++i) stepParams[(size_t) i] = apvts.getRawParameterValue ("step" + String (i + 1));
    for (int i = 0; i < 16; ++i) typeParams[(size_t) i] = apvts.getRawParameterValue ("type" + String (i + 1));
    for (auto* prm : getParameters())
        if (auto* r = dynamic_cast<RangedAudioParameter*> (prm)) cacheNames.push_back (r->paramID.toStdString());
    for (auto& n : cacheNames) cache.emplace_back (n.c_str(), apvts.getRawParameterValue (n));
}

bool BounceProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    if (out != AudioChannelSet::mono() && out != AudioChannelSet::stereo()) return false;
    return l.getMainInputChannelSet() == out;
}

void BounceProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate, jmax (1, getTotalNumOutputChannels()));
    setLatencySamples (0);   // il dry passa intatto: nessuna latenza
}

double BounceProcessor::delayMsFor (double bpm) const
{
    // Offset: spostamento fine a orecchio (+-20 ms), vale sia a tempo sia in ms
    const double base = param ("sync") < 0.5f ? (double) param ("delayMs")
                                              : syncBeats ((int) param ("delaySync")) * 60000.0 / jlimit (30.0, 400.0, bpm);
    return jmax ((double) bounce::Engine::kMinDelayMs, base + param ("offset"));
}

void BounceProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c) buffer.clear (c, 0, buffer.getNumSamples());

    bool ppqValid = false;
    double ppqNow = 0.0, ppqBar = 0.0, barLenQ = 4.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm()) lastBpm = *bpm;
            if (auto ppq = pos->getPpqPosition(); ppq && pos->getIsPlaying()) { ppqValid = true; ppqNow = *ppq; }
            if (auto bar = pos->getPpqPositionOfLastBarStart()) ppqBar = *bar;
            if (auto ts = pos->getTimeSignature(); ts && ts->numerator > 0 && ts->denominator > 0) barLenQ = ts->numerator * 4.0 / ts->denominator;
        }
    bpmForUi.store (lastBpm);

    bounce::Params p;
    p.delayMs     = (float) delayMsFor (lastBpm);
    p.lengthMs    = param ("length");
    p.lowCutHz    = param ("lowCut");
    p.cutoffHz    = param ("cutoff");
    p.envAmount   = param ("envAmount") * 0.01f;
    p.envTimeMs   = param ("envTime");
    p.resonance   = param ("resonance") * 0.01f;
    p.driven      = param ("source") > 0.5f;
    p.driveDb     = param ("drive");
    p.driveType   = (int) param ("driveType");
    p.keyHz       = (float) (130.8128 * std::pow (2.0, (int) param ("key") / 12.0));   // nota nell'ottava 3 (F = 174.6 Hz)
    p.filterType  = (int) param ("filterType");
    p.character   = param ("character") * 0.01f;
    p.slope24     = param ("slope") > 0.5f;
    p.envFollow   = param ("envMode") < 0.5f;
    p.variation   = param ("variation") * 0.01f;
    p.ampDecay    = param ("tail") * 0.04f;   // 0% = piatto, 25% = 1 (INFEED Classic), 100% = 4
    p.levelDb     = param ("level");
    p.sensitivity = param ("sensitivity") * 0.01f;
    p.solo        = param ("solo") > 0.5f;
    p.bpm         = (float) lastBpm;
    p.bounces     = (int) param ("bounces");
    p.decayDb     = param ("decay");
    p.ball        = param ("ball") * 0.01f;
    p.pitchSt     = param ("pitch");
    p.pitchStepSt = param ("pitchStep");
    p.swing       = param ("swing") * 0.01f;
    p.humanizeMs  = param ("humanize");
    p.macro       = param ("macro") * 0.01f;
    p.fx.revMix       = param ("revMix") * 0.01f;
    p.fx.revSize      = param ("revSize") * 0.01f;
    p.fx.echoMix      = param ("echoMix") * 0.01f;
    p.fx.echoBeats    = (float) echoBeats ((int) param ("echoTime"));
    p.fx.echoFeedback = param ("echoFeedback") * 0.01f;
    p.fx.echoToneHz   = param ("echoTone");
    p.fx.echoPitchSt  = param ("echoPitch");
    p.fx.spaceMix     = param ("spaceMix") * 0.01f;
    p.fx.spaceSize    = param ("spaceSize") * 0.01f;
    p.fx.spaceGate    = param ("spaceGate") * 0.01f;
    for (int i = 0; i < 16; ++i) p.steps[(size_t) i] = stepParams[(size_t) i]->load() * 0.01f;
    for (int i = 0; i < 16; ++i) p.types[(size_t) i] = (int) typeParams[(size_t) i]->load();
    { static const int every[] = { 0, 2, 4, 8 }; p.fillEvery = every[juce::jlimit (0, 3, (int) param ("fill"))]; }
    p.fillType    = (int) param ("fillType") + 2;   // Double, Octave, Ghost, Roll = StepType 2..5
    p.barLenQ     = barLenQ;
    p.ppqValid    = ppqValid;
    p.ppqAtBlock  = ppqNow;
    p.ppqBarStart = ppqBar;
    engine.setParams (p);

    engine.process (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), buffer.getNumSamples());
    hitCountUi.store (engine.totalHits());
}

// versione dello stato: 2 = v0.8 (preset nell'interfaccia). I parametri che un progetto vecchio non ha
// tornano al loro default (non restano al valore dell'istanza), così ogni progetto si riapre uguale.
static constexpr int kStateVersion = 2;

void BounceProcessor::getStateInformation (MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("stateVersion", kStateVersion, nullptr);
    state.setProperty ("preset", presetIndex.load(), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}

void BounceProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    auto tree = ValueTree::fromXml (*xml);
    // ogni parametro assente nel progetto salvato -> default
    for (auto* prm : getParameters())
        if (auto* r = dynamic_cast<RangedAudioParameter*> (prm))
        {
            bool found = false;
            for (const auto& child : tree)
                if (child.hasType ("PARAM") && child.getProperty ("id").toString() == r->paramID) { found = true; break; }
            if (! found)
            {
                ValueTree pv ("PARAM");
                pv.setProperty ("id", r->paramID, nullptr);
                pv.setProperty ("value", r->convertFrom0to1 (r->getDefaultValue()), nullptr);
                tree.appendChild (pv, nullptr);
            }
        }
    presetIndex.store (jlimit (0, numPresets() - 1, (int) tree.getProperty ("preset", 0)));
    apvts.replaceState (tree);
}

AudioProcessorEditor* BounceProcessor::createEditor()
{
   #if BOUNCE_NO_WEBVIEW
    return new BounceEditor (*this);   // editor nativo (test e piattaforme senza WebView)
   #else
    return new WebEditor (*this);      // interfaccia INFEED (Fase 3)
   #endif
}

// ---------------------------------------------------------------- preset di fabbrica
// Ogni preset parte dai default (applyPreset rimette tutto a posto) e scrive solo quello che lo distingue.
// I due INFEED Classic sono tarati sul palleggio a mano di Matteo (analisi del 5/12), sulla nota del punch (6/12), Delay 1/8.
// Indici di delaySync: 0 1/64, 1 1/32T, 2 1/32, 3 1/16T, 4 1/32D, 5 1/16, 6 1/8T, 7 1/16D, 8 1/8.
const std::vector<BounceProcessor::Preset>& BounceProcessor::factoryPresets()
{
    static const std::vector<Preset> presets {
        // --- kick
        { "INFEED Classic",     { { "delaySync", 8 }, { "length", 60 }, { "cutoff", 70 }, { "envAmount", 14 }, { "envTime", 25 },
                                  { "resonance", 20 }, { "level", 8 }, { "tail", 25 }, { "pitch", 0 } } },
        { "INFEED Classic Up",  { { "delaySync", 8 }, { "length", 80 }, { "cutoff", 100 }, { "envAmount", 18 }, { "envTime", 15 },
                                  { "resonance", 20 }, { "level", 6 }, { "tail", 0 }, { "pitch", 0 } } },
        // due palleggi stretti a 1/16, il secondo più piano: il "ta-ta" dopo il kick
        { "Double Tap",         { { "delaySync", 5 }, { "bounces", 2 }, { "decay", -7 }, { "length", 45 }, { "cutoff", 110 },
                                  { "envAmount", 20 }, { "envTime", 18 }, { "level", 6 }, { "tail", 35 } } },
        // pallina vera: 4 rimbalzi che accelerano, ognuno un po' più acuto e più piano
        { "Rubber Ball",        { { "delaySync", 5 }, { "bounces", 4 }, { "ball", 65 }, { "decay", -5 }, { "pitchStep", 2 },
                                  { "length", 40 }, { "cutoff", 140 }, { "envAmount", 24 }, { "envTime", 14 }, { "resonance", 30 },
                                  { "level", 4 }, { "tail", 45 }, { "variation", 40 } } },
        // palleggio sporco e metallico ma intonato (Metal Lock sulla tonalità), passa-banda risonante
        { "Metal Heart",        { { "source", 1 }, { "driveType", 11 }, { "key", 5 }, { "character", 45 }, { "drive", 18 },
                                  { "lowCut", 150 }, { "filterType", 1 }, { "slope", 0 }, { "cutoff", 380 }, { "envAmount", 26 },
                                  { "envTime", 30 }, { "resonance", 38 }, { "length", 70 }, { "level", -3 }, { "tail", 30 } } },
        // il filtro "parla": formante che segue il colpo, una vocale fantasma dopo il kick
        { "Formant Ghost",      { { "filterType", 3 }, { "envMode", 0 }, { "cutoff", 650 }, { "envAmount", 30 }, { "envTime", 40 },
                                  { "resonance", 45 }, { "length", 75 }, { "level", 2 }, { "tail", 20 } } },
        // un'ottava sotto, in terzina: rotola contro la cassa dritta (il sub resta pulito grazie al Low Cut)
        { "Triplet Drop",       { { "delaySync", 6 }, { "pitch", -12 }, { "length", 70 }, { "cutoff", 90 }, { "envAmount", 16 },
                                  { "envTime", 30 }, { "level", 8 }, { "tail", 20 }, { "variation", 35 } } },
        // --- con la pagina FX
        // il Classic con un riverbero al contrario che risucchia verso il kick dopo
        { "Reverse Rush",       { { "delaySync", 8 }, { "length", 60 }, { "cutoff", 80 }, { "envAmount", 16 }, { "envTime", 25 },
                                  { "level", 6 }, { "tail", 25 }, { "revMix", 55 }, { "revSize", 45 } } },
        // eco dub a 1/8 puntato: ogni ripetizione più scura e un'ottava sotto
        { "Dub Drop",           { { "delaySync", 8 }, { "length", 55 }, { "cutoff", 120 }, { "envAmount", 20 }, { "envTime", 20 },
                                  { "level", 5 }, { "tail", 30 }, { "echoMix", 45 }, { "echoTime", 3 }, { "echoFeedback", 50 },
                                  { "echoTone", 2200 }, { "echoPitch", -12 } } },
        // stanza che si apre col palleggio e si chiude secca prima del kick, filtro passa-banda
        { "Gated Room",         { { "delaySync", 8 }, { "length", 50 }, { "filterType", 1 }, { "slope", 0 }, { "cutoff", 300 },
                                  { "envAmount", 22 }, { "envTime", 30 }, { "resonance", 30 }, { "level", 4 }, { "tail", 30 },
                                  { "spaceMix", 60 }, { "spaceSize", 55 }, { "spaceGate", 85 } } },
        // --- hi-hat: Low Cut alto, sensibilità più alta (gli hat sono deboli), code corte, filtri in alto
        // la nota fantasma a 1/32 dietro ogni hat, ariosa
        { "Hat Ghost",          { { "delaySync", 2 }, { "length", 18 }, { "lowCut", 500 }, { "filterType", 2 }, { "slope", 0 },
                                  { "cutoff", 6500 }, { "envAmount", 10 }, { "envTime", 8 }, { "resonance", 15 }, { "level", -6 },
                                  { "tail", 55 }, { "sensitivity", 70 }, { "variation", 45 } } },
        // rullata trap: 4 rimbalzi a 1/32 che accelerano e salgono di un semitono
        { "Hat Roll",           { { "delaySync", 2 }, { "bounces", 4 }, { "ball", 55 }, { "decay", -4 }, { "pitchStep", 1 },
                                  { "length", 14 }, { "lowCut", 500 }, { "filterType", 2 }, { "slope", 0 }, { "cutoff", 5000 },
                                  { "envAmount", 8 }, { "envTime", 6 }, { "resonance", 20 }, { "level", -4 }, { "tail", 60 },
                                  { "sensitivity", 70 }, { "variation", 50 } } },
        // shuffle: sedicesimo in swing, passa-banda metallico, un po' umano
        { "Hat Shuffle",        { { "delaySync", 5 }, { "swing", 55 }, { "humanize", 2 }, { "length", 22 }, { "lowCut", 500 },
                                  { "filterType", 1 }, { "slope", 0 }, { "cutoff", 8000 }, { "envAmount", 6 }, { "envTime", 10 },
                                  { "resonance", 45 }, { "level", -7 }, { "tail", 50 }, { "sensitivity", 70 }, { "variation", 55 } } } };
    return presets;
}

void BounceProcessor::applyPreset (int index)
{
    const auto& all = factoryPresets();
    if (index < 0 || index >= (int) all.size()) return;
    presetIndex.store (index);
    const auto& values = all[(size_t) index].values;
    for (auto* base : getParameters())
    {
        auto* par = dynamic_cast<RangedAudioParameter*> (base);
        if (par == nullptr) continue;
        float target = par->getDefaultValue();                       // tutto torna al default...
        for (const auto& [id, value] : values)                       // ...tranne quello che il preset cambia
            if (id == par->getParameterID()) target = par->convertTo0to1 (value);
        par->beginChangeGesture();
        par->setValueNotifyingHost (target);
        par->endChangeGesture();
    }
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BounceProcessor(); }
