// Test del plugin completo senza DAW: parametri, delay a tempo, salvataggio/ricarica, mono e stereo.
#include "../Source/PluginProcessor.h"
#include <cstdio>

static void setP (BounceProcessor& p, const char* id, float v)
{
    auto* par = p.apvts.getParameter (id);
    par->setValueNotifyingHost (par->convertTo0to1 (v));
}

static int fails = 0;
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

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    {
        BounceProcessor p; setP (p, "solo", 1);
        const int first = firstBounceSample (p, 2);
        const double ms = first / 48.0;
        std::printf ("     palleggio a %.1f ms (atteso 1/32 a 140 BPM = %.1f ms)\n", ms, p.delayMsFor (140));
        check (std::abs (ms - p.delayMsFor (140)) < 2.0, "delay a tempo 1/32");
    }
    {
        BounceProcessor p; setP (p, "solo", 1); setP (p, "sync", 0); setP (p, "delayMs", 70);
        const int first = firstBounceSample (p, 2);
        check (std::abs (first / 48.0 - 70.0) < 2.0, "delay libero 70 ms");
    }
    {
        BounceProcessor p; setP (p, "solo", 1); setP (p, "offset", 10);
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
        check (p.apvts.getParameter ("level")->getCurrentValueAsText() == "-6.0 dB", "default Bounce Level -6 dB");
    }
    std::printf (fails ? "\nPROBLEMI: %d\n" : "\nTUTTO OK\n", fails);
    return fails ? 1 : 0;
}
