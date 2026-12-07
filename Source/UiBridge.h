#pragma once
#include "PluginProcessor.h"

// Ponte tra il processore e l'interfaccia web (come in FORGE KICK): messaggi "init" e "tick" verso la pagina,
// messaggi "ui" dalla pagina. Non dipende dal WebView, quindi si prova anche nei test da console.
class UiBridge
{
public:
    explicit UiBridge (BounceProcessor& p) : proc (p)
    {
        for (auto* prm : proc.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm)) params.push_back (r);
        lastSent.assign (params.size(), -1.0f);
    }
    ~UiBridge()
    {
        for (auto& id : open) if (auto* r = proc.apvts.getParameter (id)) r->endChangeGesture();
    }

    juce::var makeInit()
    {
        auto* o = new juce::DynamicObject();
        juce::Array<juce::var> list;
        for (size_t i = 0; i < params.size(); ++i)
        {
            auto& r = *params[i];
            auto* p = new juce::DynamicObject();
            const auto& rg = r.getNormalisableRange();
            p->setProperty ("id", r.getParameterID());
            p->setProperty ("name", r.getName (64));
            p->setProperty ("min", rg.start);
            p->setProperty ("max", rg.end);
            p->setProperty ("def", r.getDefaultValue());
            p->setProperty ("n", r.getValue());
            p->setProperty ("v", r.convertFrom0to1 (r.getValue()));
            p->setProperty ("text", r.getCurrentValueAsText());
            if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (&r))
            {
                p->setProperty ("type", "choice");
                juce::Array<juce::var> ch;
                for (auto& s : c->choices) ch.add (s);
                p->setProperty ("choices", ch);
            }
            else if (dynamic_cast<juce::AudioParameterBool*> (&r) != nullptr) p->setProperty ("type", "bool");
            else if (auto* pi = dynamic_cast<juce::AudioParameterInt*> (&r))
            {
                p->setProperty ("type", "int");
                p->setProperty ("min", pi->getRange().getStart());
                p->setProperty ("max", pi->getRange().getEnd());
            }
            else p->setProperty ("type", "float");
            list.add (juce::var (p));
            lastSent[i] = r.getValue();
        }
        o->setProperty ("params", list);
        o->setProperty ("presets", presetList());
        sentBank = proc.presetsVersion();
        o->setProperty ("program", proc.getPresetIndex());
        o->setProperty ("version", JucePlugin_VersionString);
        juce::Array<juce::var> sync;
        for (int i = 0; i < BounceProcessor::syncNames().size(); ++i) sync.add (BounceProcessor::syncBeats (i));
        o->setProperty ("syncBeats", sync);
        snapSeq = 0;
        return juce::var (o);
    }

    juce::var makeTick()
    {
        auto* o = new juce::DynamicObject();
        auto* changed = new juce::DynamicObject();
        bool any = false;
        for (size_t i = 0; i < params.size(); ++i)
        {
            auto& r = *params[i];
            const float n = r.getValue();
            if (std::abs (n - lastSent[i]) > 1.0e-6f)
            {
                lastSent[i] = n;
                changed->setProperty (r.getParameterID(), juce::Array<juce::var> { n, r.convertFrom0to1 (n), r.getCurrentValueAsText() });
                any = true;
            }
        }
        if (any) o->setProperty ("p", juce::var (changed)); else delete changed;
        o->setProperty ("bpm", std::round (proc.getBpm() * 100.0) / 100.0);
        o->setProperty ("step", proc.getCurrentStep());
        o->setProperty ("hits", (int) proc.getHitCount());
        o->setProperty ("program", proc.getPresetIndex());
        if (proc.presetsVersion() != sentBank) { sentBank = proc.presetsVersion(); o->setProperty ("bank", presetList()); }
        if (proc.getSnapshot (snap, snapSeq))
        {
            snapSeq = snap.seq;
            o->setProperty ("snap", snapshotVar());
        }
        return juce::var (o);
    }

    // l'ultimo kick e il palleggio, ridotti a min/max ogni 0.5 ms (bastano per lo schermo, pochi dati)
    juce::var snapshotVar() const
    {
        auto* s = new juce::DynamicObject();
        const double binMs = 0.5;
        const int per = juce::jmax (1, (int) std::round (snap.sr * binMs * 0.001));
        juce::Array<juce::var> in, wet;
        for (int i = 0; i < snap.n; i += per)
        {
            float a = 0, b = 0, c = 0, d = 0;
            for (int j = i; j < juce::jmin (snap.n, i + per); ++j)
            {
                a = juce::jmin (a, snap.in[(size_t) j]);  b = juce::jmax (b, snap.in[(size_t) j]);
                c = juce::jmin (c, snap.wet[(size_t) j]); d = juce::jmax (d, snap.wet[(size_t) j]);
            }
            in.add (r3 (a)); in.add (r3 (b)); wet.add (r3 (c)); wet.add (r3 (d));
        }
        s->setProperty ("binMs", binMs);
        s->setProperty ("preMs", snap.preMs);
        s->setProperty ("delayMs", snap.delayMs);
        s->setProperty ("in", in);
        s->setProperty ("wet", wet);
        return juce::var (s);
    }

    // lista dei preset per la pagina: nome, categoria, tipo (0 fabbrica, 1 fabbrica modificato, 2 utente)
    juce::var presetList() const
    {
        juce::Array<juce::var> pre;
        for (int i = 0; i < proc.numPresets(); ++i)
        {
            const auto e = proc.presetAt (i);
            auto* p = new juce::DynamicObject();
            p->setProperty ("n", e.name); p->setProperty ("c", e.category); p->setProperty ("k", e.kind);
            pre.add (juce::var (p));
        }
        return pre;
    }

    void handle (const juce::var& msg)
    {
        const auto t = msg.getProperty ("t", "").toString();
        const auto id = msg.getProperty ("id", "").toString();
        auto* r = id.isNotEmpty() ? proc.apvts.getParameter (id) : nullptr;
        if (t == "begin" && r != nullptr) { if (! open.contains (id)) { open.add (id); r->beginChangeGesture(); } }
        else if (t == "end" && r != nullptr) { if (open.contains (id)) { open.removeString (id); r->endChangeGesture(); } }
        else if (t == "set" && r != nullptr)
        {
            const auto nv = msg.getProperty ("n", juce::var());
            if (! (nv.isDouble() || nv.isInt() || nv.isInt64()) || ! std::isfinite ((double) nv)) return;   // messaggio malformato: ignorato
            const float n = juce::jlimit (0.0f, 1.0f, (float) (double) nv);
            if (! open.contains (id)) { r->beginChangeGesture(); r->setValueNotifyingHost (n); r->endChangeGesture(); }
            else r->setValueNotifyingHost (n);
        }
        else if (t == "setText" && r != nullptr)
        {
            const float n = r->getValueForText (msg.getProperty ("text", "").toString().retainCharacters ("0123456789.,-+kK"));
            r->beginChangeGesture(); r->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, n)); r->endChangeGesture();
        }
        else if (t == "preset")
        {
            const int i = (int) msg.getProperty ("i", 0);
            if (juce::isPositiveAndBelow (i, proc.numPresets())) proc.applyPreset (i);
        }
        else if (t == "savePreset")
        {
            const auto name = msg.getProperty ("name", "").toString();
            if (name.trim().isNotEmpty()) lastSaveOk = proc.savePreset (name, msg.getProperty ("cat", "Kick").toString());
        }
        else if (t == "deletePreset")
        {
            const int i = (int) msg.getProperty ("i", -1);
            if (juce::isPositiveAndBelow (i, proc.numPresets())) proc.deletePreset (i);
        }
        else if (t == "refreshPresets") proc.refreshPresets();
    }

private:
    static double r3 (float v) { return std::round ((double) v * 1000.0) / 1000.0; }

    BounceProcessor& proc;
    std::vector<juce::RangedAudioParameter*> params;
    std::vector<float> lastSent;
    juce::StringArray open;
    bounce::Snapshot snap;
    uint32_t snapSeq = 0;
    int sentBank = -1;
public:
    bool lastSaveOk = true;
private:
};
