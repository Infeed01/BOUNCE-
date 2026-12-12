// Test del plugin completo senza DAW: parametri, delay a tempo, salvataggio/ricarica, mono e stereo.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/UiBridge.h"
#include <cstdio>

static void setP (BounceProcessor& p, const char* id, float v)
{
    auto* par = p.apvts.getParameter (id);
    par->setValueNotifyingHost (par->convertTo0to1 (v));
}

static int fails = 0;
// cartella dei file di controllo: /tmp/bounce su Mac e Linux, la cartella temporanea su Windows
static juce::File outFile (const char* name)
{
   #if JUCE_WINDOWS
    auto d = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bounce");
   #else
    juce::File d ("/tmp/bounce");
   #endif
    d.createDirectory();
    return d.getChildFile (name);
}
static void check (bool ok, const char* what) { std::printf ("%s %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; }

// render di 2 s di kick a 140 BPM; ritorna il primo campione del palleggio (solo) dopo il secondo kick
static int firstBounceSample (BounceProcessor& p, int channels)
{
    const double sr = 48000; const int B = 512, N = B * 188, step = (int) (sr * 60 / 140);
    p.setPlayConfigDetails (channels, channels, sr, B);
    p.prepareToPlay (sr, B);
    juce::AudioBuffer<float> buf (channels, B); juce::MidiBuffer m;
    std::vector<float> out ((size_t) N);
    double ph = 0;
    for (int s = 0; s < N; s += B)
    {
        for (int i = 0; i < B; ++i)
        {
            const int k = (s + i) % step; const double t = k / sr;
            ph += 2 * juce::MathConstants<double>::pi * (48 + 260 * std::exp (-t * 45)) / sr;
            const float x = (float) (0.8 * std::sin (ph) * std::exp (-t * 8));
            for (int c = 0; c < channels; ++c) buf.setSample (c, i, k == 0 ? 0.0f : x);
        }
        p.processBlock (buf, m);
        for (int i = 0; i < B; ++i) out[(size_t) (s + i)] = buf.getSample (0, i);
    }
    for (int i = step; i < N; ++i) if (std::abs (out[(size_t) i]) > 1e-4f) return i - step;
    return -1;
}


// render di un preset in solo su kick (4/4) o hi-hat (sedicesimi) a 140 BPM: conta i colpi d'ingresso e le raffiche del palleggio
struct PresetRender { int inHits = 0, bursts = 0; float peak = 0; bool finite = true; };
static PresetRender renderPreset (int index, bool hats, const char* offId = nullptr)
{
    BounceProcessor p; p.applyPreset (index); setP (p, "solo", 1);
    if (offId != nullptr) setP (p, offId, 0);
    const double sr = 48000; const int B = 480, N = B * 400, step = (int) (sr * 60 / 140 / (hats ? 4 : 1));
    p.setPlayConfigDetails (2, 2, sr, B); p.prepareToPlay (sr, B);
    juce::AudioBuffer<float> buf (2, B); juce::MidiBuffer m; juce::Random rnd (7);
    PresetRender r; double ph = 0, lp = 0; int hold = 0;
    for (int s = 0; s < N; s += B)
    {
        for (int i = 0; i < B; ++i)
        {
            const int n = s + i, k = n % step; const double t = k / sr; float x;
            if (k == 0) ++r.inHits;
            if (hats)
            {   // rumore passa-alto con accenti: forte sui quarti, piano sugli altri
                const double w = rnd.nextFloat() * 2 - 1, hp = w - lp; lp = w;
                x = (float) (hp * ((n / step) % 4 == 0 ? 0.35 : 0.18) * std::exp (-t * 90));
            }
            else
            {
                ph += 2 * juce::MathConstants<double>::pi * (48 + 260 * std::exp (-t * 45)) / sr;
                x = (float) (0.8 * std::sin (ph) * std::exp (-t * 8));
            }
            buf.setSample (0, i, x); buf.setSample (1, i, x);
        }
        p.processBlock (buf, m);
        for (int i = 0; i < B; ++i)
        {
            const float y = buf.getSample (0, i);
            if (! std::isfinite (y)) r.finite = false;
            r.peak = std::max (r.peak, std::abs (y));
            if (std::abs (y) > 0.01f) { if (hold == 0) ++r.bursts; hold = (int) (sr * 0.006); }
            else if (hold > 0) --hold;
        }
    }
    return r;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    {
        BounceProcessor p; setP (p, "solo", 1);
        const int first = firstBounceSample (p, 2);
        const double ms = first / 48.0;
        std::printf ("     palleggio a %.1f ms (atteso a 140 BPM = %.1f ms)\n", ms, p.delayMsFor (140));
        check (std::abs (ms - p.delayMsFor (140)) < 2.0, "delay a tempo (default 1/8)");
    }
    {
        BounceProcessor p; setP (p, "solo", 1); setP (p, "sync", 0); setP (p, "delayMs", 70);
        const int first = firstBounceSample (p, 2);
        check (std::abs (first / 48.0 - 70.0) < 2.0, "delay libero 70 ms");
    }
    {
        BounceProcessor p; setP (p, "solo", 1); setP (p, "delaySync", 2); setP (p, "offset", 10);
        const double ms = firstBounceSample (p, 2) / 48.0;
        std::printf ("     con Offset +10: palleggio a %.1f ms (atteso %.1f)\n", ms, 60000.0 / 140 / 8 + 10);
        check (std::abs (ms - (60000.0 / 140 / 8 + 10)) < 2.0, "Offset +10 ms sul delay a tempo");
    }
    {
        BounceProcessor p; setP (p, "solo", 1); setP (p, "sync", 0); setP (p, "delayMs", 40); setP (p, "offset", -15);
        check (std::abs (firstBounceSample (p, 2) / 48.0 - 25.0) < 2.0, "Offset -15 ms sul delay in ms");
    }
    {
        BounceProcessor p; setP (p, "solo", 1);
        check (firstBounceSample (p, 1) > 0, "funziona in mono");
    }
    {
        BounceProcessor a; setP (a, "length", 88); setP (a, "source", 1); setP (a, "lowCut", 250); setP (a, "delaySync", 5);
        juce::MemoryBlock mb; a.getStateInformation (mb);
        BounceProcessor b; b.setStateInformation (mb.getData(), (int) mb.getSize());
        auto v = [] (BounceProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load(); };
        check (std::abs (v (b, "length") - 88) < 0.01f && v (b, "source") == 1 && std::abs (v (b, "lowCut") - 250) < 0.5f && v (b, "delaySync") == 5,
               "salvataggio e ricarica del progetto");
    }
    {
        BounceProcessor p;
        check (p.getLatencySamples() == 0, "latenza zero");
        check (p.apvts.getParameter ("level")->getCurrentValueAsText() == "8.0 dB" && (int) p.apvts.getRawParameterValue ("pitch")->load() == 0
               && BounceProcessor::syncNames()[(int) p.apvts.getRawParameterValue ("delaySync")->load()] == "1/8", "default = INFEED Classic (+8 dB, nota originale, 1/8)");
        p.applyPreset (1);
        check (p.presetName (1) == "INFEED Classic Up" && (int) p.apvts.getRawParameterValue ("pitch")->load() == 0
               && BounceProcessor::syncNames()[(int) p.apvts.getRawParameterValue ("delaySync")->load()] == "1/8", "preset INFEED Classic Up (1/8)");
        p.applyPreset (0);
        check ((int) p.apvts.getRawParameterValue ("pitch")->load() == 0 && std::abs (p.apvts.getRawParameterValue ("cutoff")->load() - 70.0f) < 0.5f, "preset INFEED Classic");
    }
    {
        // display: dopo qualche kick c'è un'istantanea con kick e palleggio
        BounceProcessor p;
        firstBounceSample (p, 2);
        bounce::Snapshot sn;
        const bool got = p.getSnapshot (sn, 0);
        float wetPeak = 0; for (int i = 0; i < sn.n; ++i) wetPeak = std::max (wetPeak, std::abs (sn.wet[(size_t) i]));
        check (got && sn.n > 0 && wetPeak > 0.01f && std::abs (sn.delayMs - p.delayMsFor (140)) < 0.01, "display: istantanea del colpo con il palleggio");

        // trascinamento: a tempo si aggancia alla divisione più vicina
        BounceEditor ed (p);
        auto v = [&] (const char* id) { return p.apvts.getRawParameterValue (id)->load(); };
        ed.getDisplay().applyDragTo (60000.0 / 140 / 4 + 3.0, false);      // vicino a 1/16
        check (BounceProcessor::syncNames()[(int) v ("delaySync")] == "1/16" && std::abs (v ("offset")) < 0.05f, "trascina a tempo: aggancio a 1/16");   // con passo 0.1 lo zero può uscire come 3e-7
        ed.getDisplay().applyDragTo (60000.0 / 140 / 8 + 4.0, true);       // 1/32 + 4 ms libero
        check (BounceProcessor::syncNames()[(int) v ("delaySync")] == "1/32" && std::abs (v ("offset") - 4.0f) < 0.2f, "trascina con Cmd: 1/32 + 4 ms");
        setP (p, "sync", 0);
        ed.getDisplay().applyDragTo (37.0, false);                         // griglia in ms: 1/64 = 26.8, 1/32T = 35.7
        check (std::abs (v ("delayMs") - 60000.0f / 140 / 12) < 0.3f, "trascina in ms: aggancio alla terzina 1/32T");
        setP (p, "sync", 1); setP (p, "delaySync", 2); setP (p, "offset", 0);

        setP (p, "bounces", 3); setP (p, "ball", 40); setP (p, "step2", 0); setP (p, "step7", 60);
        firstBounceSample (p, 2);
        int missing = 0;
        for (auto* par : p.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (par))
                if (! rp->paramID.startsWith ("step") && ! rp->paramID.startsWith ("type") && BounceEditor::helpFor (rp->paramID).isEmpty()) { ++missing; std::printf ("     manca la spiegazione: %s\n", rp->paramID.toRawUTF8()); }
        check (missing == 0 && BounceEditor::helpFor ("steps").isNotEmpty() && BounceEditor::helpFor ("display").isNotEmpty(), "spiegazione per ogni controllo");
        // immagine dell'editor per controllo visivo
        ed.setBounds (0, 0, ed.getWidth(), ed.getHeight());
        auto img = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f);
        juce::File f (outFile ("editor.png")); f.deleteFile();
        juce::FileOutputStream os (f); juce::PNGImageFormat().writeImageToStream (img, os);
        check (img.isValid(), "editor disegnato");
    }
    {
        // ponte dell'interfaccia web: init, tick con l'istantanea, messaggi dalla pagina
        BounceProcessor p;
        UiBridge br (p);
        const auto init = br.makeInit();
        firstBounceSample (p, 2);
        const auto tick = br.makeTick();
        outFile ("init.json").replaceWithText (juce::JSON::toString (init, true));
        outFile ("tick.json").replaceWithText (juce::JSON::toString (tick, true));
        check (init["params"].size() > 40 && init["presets"].size() == p.numPresets() && tick.hasProperty ("snap") && tick["snap"]["in"].size() > 100, "ponte web: init e istantanea");
        juce::DynamicObject::Ptr m = new juce::DynamicObject(); m->setProperty ("t", "set"); m->setProperty ("id", "length"); m->setProperty ("n", 0.0);
        br.handle (juce::var (m.get()));
        juce::DynamicObject::Ptr pr = new juce::DynamicObject(); pr->setProperty ("t", "preset"); pr->setProperty ("i", 1);
        br.handle (juce::var (pr.get()));
        check ((int) p.apvts.getRawParameterValue ("pitch")->load() == 0, "ponte web: set e preset dalla pagina");
    }
    {
        // revisione Fable: stato, preset, testo dei valori, messaggi malformati
        BounceProcessor a; a.applyPreset (1); setP (a, "length", 77);
        juce::MemoryBlock mb; a.getStateInformation (mb);
        BounceProcessor b; setP (b, "tail", 90);   // valore "sporco" nell'istanza
        auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        xml->deleteAllChildElementsWithTagName ("PARAM");   // progetto vecchio: nessun parametro tranne...
        auto* pe = xml->createNewChildElement ("PARAM"); pe->setAttribute ("id", "length"); pe->setAttribute ("value", 77.0);
        juce::MemoryBlock mb2; juce::AudioProcessor::copyXmlToBinary (*xml, mb2);
        b.setStateInformation (mb2.getData(), (int) mb2.getSize());
        auto v = [] (BounceProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load(); };
        check (std::abs (v (b, "length") - 77) < 0.01f && std::abs (v (b, "tail") - 25) < 0.01f && b.getPresetIndex() == 1,
               "progetto vecchio: parametri mancanti tornano al default, preset ricordato");
        check (b.getNumPrograms() == 1, "nessun parametro Program per l'host");
        auto* cut = b.apvts.getParameter ("cutoff");
        check (std::abs (cut->convertFrom0to1 (cut->getValueForText ("1.20 kHz")) - 1200.0f) < 5.0f
               && std::abs (cut->convertFrom0to1 (cut->getValueForText ("800 Hz")) - 800.0f) < 2.0f, "Cutoff: testo in kHz e Hz");
        UiBridge br (b);
        const float before = v (b, "length");
        juce::DynamicObject::Ptr m = new juce::DynamicObject(); m->setProperty ("t", "set"); m->setProperty ("id", "length"); m->setProperty ("n", "abc");
        br.handle (juce::var (m.get()));
        check (std::abs (v (b, "length") - before) < 0.01f, "messaggio malformato ignorato");
        check (std::abs (b.getTailLengthSeconds() - 8.0) < 0.01, "coda dichiarata 8 s (con gli FX)");
    }
    {
        // tutti i preset: suonano, niente NaN, niente picchi assurdi; quelli HAT rispondono a ogni hi-hat
        BounceProcessor pp;
        for (int i = 0; i < pp.numPresets(); ++i)
        {
            const auto name = pp.presetName (i);
            const bool hats = name.startsWith ("Hat") || name.startsWith ("Perc");
            const auto r = renderPreset (i, hats);
            const int minBursts = (int) (r.inHits * (hats ? 0.85 : 0.9));
            std::printf ("     %-18s %s: %3d colpi -> %3d raffiche, picco %.2f\n", name.toRawUTF8(), hats ? "hat " : "kick", r.inHits, r.bursts, r.peak);
            check (r.finite && r.peak > 0.02f && r.peak < 4.0f && r.bursts >= minBursts, ("preset " + name).toRawUTF8());
        }
        {   // tasto On degli effetti: Dub Drop con l'Echo spento suona come senza eco
            BounceProcessor pp2; int dub = -1; for (int i = 0; i < pp2.numPresets(); ++i) if (pp2.presetName (i) == "Dub Drop") dub = i;
            const auto on = renderPreset (dub, false), off = renderPreset (dub, false, "echoOn");
            std::printf ("     Dub Drop: raffiche con Echo acceso %d, spento %d\n", on.bursts, off.bursts);
            check (dub >= 0 && on.bursts > off.bursts && off.bursts == off.inHits, "FX: il tasto On spegne l'effetto");
        }
        // un preset dopo l'altro: i parametri non toccati dal preset tornano al default
        BounceProcessor q; q.applyPreset (q.numPresets() - 1); q.applyPreset (0);
        check (q.apvts.getRawParameterValue ("swing")->load() == 0.0f && q.apvts.getRawParameterValue ("lowCut")->load() == 120.0f
               && q.apvts.getRawParameterValue ("sensitivity")->load() == 50.0f, "preset: reset ai default prima di applicare");
    }
    {
        // banca preset: salva, sovrascrivi un preset di fabbrica, ripristina, cancella (cartella temporanea)
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bounce-preset-test");
        dir.deleteRecursively();
        BounceProcessor p; p.setPresetFolder (dir);
        const int nFactory = p.numPresets();
        int kick = 0; for (int i = 0; i < nFactory; ++i) kick += p.presetAt (i).category == "Kick";
        check (p.presetAt (0).name == "INFEED Classic" && p.presetAt (0).category == "Kick" && p.presetAt (nFactory - 1).category == "Creative" && kick >= 7,
               "preset: prima i Kick, poi i Creative");
        setP (p, "length", 123); setP (p, "echoMix", 33);
        check (p.savePreset ("My Bounce", "Creative") && p.numPresets() == nFactory + 1, "salva un preset dell'utente");
        const int mine = p.getPresetIndex();
        check (p.presetAt (mine).name == "My Bounce" && p.presetAt (mine).kind == BounceProcessor::user && p.presetAt (mine).category == "Creative",
               "il preset salvato è quello attivo, nella categoria scelta");
        p.applyPreset (0);
        check (std::abs (p.apvts.getRawParameterValue ("length")->load() - 60) < 0.5f, "si torna a un altro preset");
        p.applyPreset (mine);
        check (std::abs (p.apvts.getRawParameterValue ("length")->load() - 123) < 0.5f && std::abs (p.apvts.getRawParameterValue ("echoMix")->load() - 33) < 0.5f,
               "il preset salvato si ricarica uguale");
        BounceProcessor p2; p2.setPresetFolder (dir);
        check (p2.numPresets() == nFactory + 1, "il preset salvato c'è anche in un'altra istanza");
        // sovrascrivere un preset di fabbrica (Matteo lo ritocca)
        p.applyPreset (0); setP (p, "cutoff", 222);
        check (p.savePreset ("infeed classic", "Creative") && p.numPresets() == nFactory + 1, "sovrascrive INFEED Classic senza aggiungerne uno");
        check (p.presetAt (0).name == "INFEED Classic" && p.presetAt (0).kind == BounceProcessor::factoryEdited && p.presetAt (0).category == "Kick",
               "INFEED Classic modificato: stesso posto, stessa categoria");
        p.applyPreset (1); p.applyPreset (0);
        check (std::abs (p.apvts.getRawParameterValue ("cutoff")->load() - 222) < 2.0f, "la versione modificata si carica");
        check (p.deletePreset (0) && p.presetAt (0).kind == BounceProcessor::factory
               && std::abs (p.apvts.getRawParameterValue ("cutoff")->load() - 70) < 0.5f, "Reset: torna l'originale di fabbrica");
        check (! p.deletePreset (1), "un preset di fabbrica non si cancella");
        const int u = p.numPresets() - 1;
        check (p.deletePreset (u) && p.numPresets() == nFactory, "cancella il preset dell'utente");
        // il progetto ricorda il preset per nome
        p.savePreset ("Zed", "Kick");
        juce::MemoryBlock mb; p.getStateInformation (mb);
        BounceProcessor p3; p3.setPresetFolder (dir); p3.setStateInformation (mb.getData(), (int) mb.getSize());
        check (p3.presetName (p3.getPresetIndex()) == "Zed", "il progetto ricorda il preset per nome");
        // ponte web
        UiBridge br (p3);
        juce::DynamicObject::Ptr sm = new juce::DynamicObject(); sm->setProperty ("t", "savePreset"); sm->setProperty ("name", "From Page"); sm->setProperty ("cat", "Kick");
        br.handle (juce::var (sm.get()));
        const auto tk = br.makeTick();
        check (tk.hasProperty ("bank") && tk["bank"].size() == nFactory + 2, "ponte web: salvataggio dalla pagina e lista aggiornata");
        dir.deleteRecursively();
    }
    std::printf (fails ? "\nPROBLEMI: %d\n" : "\nTUTTO OK\n", fails);
    return fails ? 1 : 0;
}
