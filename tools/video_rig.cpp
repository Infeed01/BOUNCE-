// BOUNCE video rig: plays a scripted session through the real plugin (processor + web bridge) offline.
// Writes the audio (WAV) and, for every video frame, the JSON tick the web interface would receive.
// Usage: BounceVideoRig <punch.wav> <outdir> [fps]
#include "../Source/PluginProcessor.h"
#include "../Source/UiBridge.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>

struct Head : juce::AudioPlayHead
{
    double bpm = 140, ppq = 0; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setIsPlaying (playing);
        p.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
        p.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        return p;
    }
};

static void setP (BounceProcessor& p, const juce::String& id, float v)
{
    if (auto* par = p.apvts.getParameter (id)) { par->beginChangeGesture(); par->setValueNotifyingHost (par->convertTo0to1 (v)); par->endChangeGesture(); }
}
static int presetByName (BounceProcessor& p, const juce::String& n)
{
    for (int i = 0; i < p.numPresets(); ++i) if (p.presetName (i) == n) return i;
    return 0;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 3) { std::printf ("usage: BounceVideoRig punch.wav outdir [fps]\n"); return 1; }
    const juce::File outDir (argv[2]); outDir.createDirectory();
    const double fps = argc > 3 ? std::atof (argv[3]) : 30.0, sr = 44100;
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File (argv[1])));
    juce::AudioBuffer<float> punch (1, (int) rd->lengthInSamples); rd->read (&punch, 0, (int) rd->lengthInSamples, 0, true, false);
    const int punchLen = std::min (punch.getNumSamples(), (int) (0.42 * sr));

    // scaletta: (inizio in secondi, azione)
    struct Ev { double t; std::function<void (BounceProcessor&)> f; };
    std::vector<Ev> evs;
    auto at = [&] (double t, std::function<void (BounceProcessor&)> f) { evs.push_back ({ t, std::move (f) }); };
    auto preset = [&] (double t, const char* n) { at (t, [n] (BounceProcessor& p) { p.applyPreset (presetByName (p, n)); }); };
    auto types = [&] (double t, std::vector<int> ty) { at (t, [ty] (BounceProcessor& p) { for (int i = 0; i < 16; ++i) setP (p, "type" + juce::String (i + 1), (float) ty[(size_t) i]); }); };
    // 0: kick pulito (passi spenti)
    preset (0.0, "INFEED Classic"); types (0.0, std::vector<int> (16, 0));
    // 1: il palleggio
    preset (3.5, "INFEED Classic");
    // 2: sulla griglia (delay a tempo)
    at (8.0, [] (BounceProcessor& p) { setP (p, "delaySync", 8); });
    at (9.0, [] (BounceProcessor& p) { setP (p, "delaySync", 6); });
    at (10.0, [] (BounceProcessor& p) { setP (p, "delaySync", 5); });
    at (11.0, [] (BounceProcessor& p) { setP (p, "delaySync", 8); });
    // 3: groove
    preset (12.0, "Gallop Drive"); at (12.0, [] (BounceProcessor& p) { setP (p, "fill", 1); });
    // 4: metal drive
    preset (16.5, "Metal Heart");   // passa-banda del preset, ma drive più gentile: Diode a 9 dB
    at (16.5, [] (BounceProcessor& p) { setP (p, "driveType", 6); setP (p, "drive", 9); setP (p, "character", 30); setP (p, "resonance", 25); });
    // 5: pagina FX
    preset (20.5, "Dub Drop"); preset (22.8, "Vinyl Brake");
    // 6: preset
    preset (25.0, "Rubber Ball"); preset (25.9, "Tunnel Rush"); preset (26.8, "Brake Room"); preset (27.7, "INFEED Classic");
    // outro stile FORGE: il loop continua sotto il cartellone, poi sull'ultimo colpo l'eco del plugin fa sfumare il palleggio
    at (30.6, [] (BounceProcessor& p) { setP (p, "echoOn", 1); setP (p, "echoMix", 70); setP (p, "echoTime", 3); setP (p, "echoFeedback", 72); setP (p, "echoTone", 2500); });
    const double total = 33.4, lastBeat = 72;   // battito 72 = 30.86 s, primo tempo della battuta

    BounceProcessor p; Head head; p.setPlayHead (&head);
    const int B = 441; p.setPlayConfigDetails (1, 2, sr, B); p.prepareToPlay (sr, B);
    UiBridge br (p);
    juce::File (outDir.getChildFile ("init.json")).replaceWithText (juce::JSON::toString (br.makeInit(), true));
    juce::FileOutputStream ticks (outDir.getChildFile ("ticks.jsonl")); ticks.setPosition (0); ticks.truncate();

    const int N = (int) (total * sr);
    juce::AudioBuffer<float> out (2, N); out.clear();
    juce::AudioBuffer<float> buf (2, B); juce::MidiBuffer midi;
    const double spb = sr * 60.0 / head.bpm;
    size_t ev = 0; int frame = 0;
    for (int s0 = 0; s0 < N; s0 += B)
    {
        const double t = s0 / sr;
        while (ev < evs.size() && evs[ev].t <= t) { evs[ev].f (p); ++ev; }
        head.ppq = s0 / spb;
        buf.clear();
        for (int i = 0; i < B; ++i)
        {
            const int n = s0 + i; const double beatPos = std::fmod ((double) n, spb);
            const int k = (int) beatPos;
            float x = k < punchLen ? punch.getSample (0, k) : 0.0f;
            if ((double) n / spb > lastBeat + 0.5) x = 0;                 // dopo l'ultimo colpo resta solo la coda
            buf.setSample (0, i, x); buf.setSample (1, i, x);
        }
        p.processBlock (buf, midi);
        for (int c = 0; c < 2; ++c) out.copyFrom (c, s0, buf, c, 0, std::min (B, N - s0));
        while (frame / fps <= (s0 + B) / sr && frame < (int) (total * fps))
        {
            ticks << juce::JSON::toString (br.makeTick(), true) << "\n";
            ++frame;
        }
    }
    ticks.flush();
    juce::WavAudioFormat wav;
    juce::File wf = outDir.getChildFile ("audio.wav"); wf.deleteFile();
    std::unique_ptr<juce::AudioFormatWriter> wr (wav.createWriterFor (new juce::FileOutputStream (wf), sr, 2, 24, {}, 0));
    out.applyGain (0.5f);   // margine: palleggio +8 dB e FX sopra il kick
    wr->writeFromAudioSampleBuffer (out, 0, N);
    std::printf ("frames %d, audio %.1f s\n", frame, total);
    return 0;
}
