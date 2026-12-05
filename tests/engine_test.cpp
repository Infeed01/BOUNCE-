// Test offline del motore BOUNCE: genera kick di prova, li passa nel motore, salva WAV e dati per l'analisi.
#include "../Source/BounceEngine.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>

static const double SR = 48000.0;

static void writeWav (const std::string& path, const std::vector<float>& L, const std::vector<float>& R)
{
    FILE* f = std::fopen (path.c_str(), "wb");
    const uint32_t n = (uint32_t) L.size(), data = n * 2 * 4;
    auto u32 = [&] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto u16 = [&] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); u32 (36 + data); std::fwrite ("WAVEfmt ", 1, 8, f);
    u32 (16); u16 (3); u16 (2); u32 ((uint32_t) SR); u32 ((uint32_t) SR * 8); u16 (8); u16 (32);
    std::fwrite ("data", 1, 4, f); u32 (data);
    for (uint32_t i = 0; i < n; ++i) { std::fwrite (&L[i], 4, 1, f); std::fwrite (&R[i], 4, 1, f); }
    std::fclose (f);
}

struct Signal { std::vector<float> x; std::vector<int64_t> onsets; };

// kick hardtechno sintetico: sweep di pitch + click; dist = saturazione; tailS = durata del corpo
static void addKick (std::vector<float>& x, int64_t at, double gain, double tailS, double dist, double body = 48.0)
{
    double ph = 0;
    const int len = (int) (SR * (tailS * 1.6 + 0.05));
    for (int i = 0; i < len && at + i < (int64_t) x.size(); ++i)
    {
        const double t = i / SR;
        const double f = body + 260.0 * std::exp (-t * 45.0) + 900.0 * std::exp (-t * 400.0);
        ph += 2 * bounce::kPi * f / SR;
        double env = std::exp (-t / (tailS * 0.45));
        if (t < 0.0004) env *= t / 0.0004;
        double y = std::sin (ph) * env;
        if (dist > 0) y = std::tanh (y * dist) / std::tanh (dist);
        x[(size_t) (at + i)] += (float) (y * gain);
    }
}

static Signal makeSignal (int type)
{
    Signal s;
    std::mt19937 rng (1234 + type);
    std::normal_distribution<double> nd (0, 1);
    if (type == 0 || type == 1)   // 0: kick pulito 140 BPM; 1: kick distorto + rumble continuo
    {
        const double bpm = 140; const int beats = 16; const int step = (int) (SR * 60 / bpm);
        s.x.assign ((size_t) (step * beats + SR), 0.0f);
        for (int b = 0; b < beats; ++b) { const int64_t at = (int64_t) (SR * 0.1) + (int64_t) b * step; s.onsets.push_back (at); addKick (s.x, at, 0.8, 0.28, type == 1 ? 6.0 : 0.0); }
        if (type == 1)
        {
            // rumble: rumore filtrato 60-120 Hz, che non scende mai a zero (worst case per il rilevatore)
            bounce::Biquad lp1, lp2, hp1; double lpz = 0;
            hp1.setHP (SR, 50, 0.7);
            for (size_t i = 0; i < s.x.size(); ++i)
            {
                lpz += 0.012 * (nd (rng) - lpz);
                const double r = hp1.run (lpz) * 2.2;
                const double posInBeat = std::fmod ((double) i - SR * 0.1, (double) step) / step;
                const double duck = i < (size_t) (SR * 0.1) ? 0.0 : 0.35 + 0.65 * std::min (1.0, std::max (0.0, posInBeat * 2.0));
                s.x[i] += (float) (r * duck);
            }
        }
    }
    else if (type == 2)           // kick a sedicesimi 155 BPM, corti, con accenti diversi (anche -12 dB)
    {
        const double bpm = 155; const int n = 32; const int step = (int) (SR * 60 / bpm / 4);
        s.x.assign ((size_t) (step * n + SR), 0.0f);
        for (int b = 0; b < n; ++b)
        {
            const int64_t at = (int64_t) (SR * 0.1) + (int64_t) b * step;
            const double g = (b % 4 == 0) ? 0.85 : (b % 2 ? 0.25 : 0.5);
            s.onsets.push_back (at); addKick (s.x, at, g, 0.07, 3.0);
        }
    }
    else                          // 3: niente kick: basso sostenuto + rumore (non deve scattare)
    {
        s.x.assign ((size_t) (SR * 6), 0.0f);
        double ph = 0;
        for (size_t i = 0; i < s.x.size(); ++i) { ph += 2 * bounce::kPi * 55 / SR; s.x[i] = (float) (0.5 * std::sin (ph) + 0.02 * nd (rng)); }
    }
    // ingresso morbido (300 ms): un suono che parte di colpo dal silenzio digitale è un attacco vero
    for (size_t i = 0; i < (size_t) (SR * 0.3) && i < s.x.size(); ++i) s.x[i] *= (float) (type == 3 ? i / (SR * 0.3) : 1.0);
    return s;
}

int main (int argc, char** argv)
{
    const std::string outDir = argc > 1 ? argv[1] : "/tmp/bounce";
    const char* names[] = { "clean140", "dist_rumble", "rolling16", "nokick" };
    FILE* log = std::fopen ((outDir + "/onsets.txt").c_str(), "w");

    for (int type = 0; type < 4; ++type)
    {
        Signal s = makeSignal (type);
        const size_t N = s.x.size();
        for (int variant = 0; variant < 12; ++variant)
        {
            bounce::Params p;               // default del brief
            if (variant == 1) { p.driven = true; p.driveDb = 18; p.envAmount = 0.4f; p.resonance = 0.6f; }
            if (variant == 2) { p.delayMs = 30; p.lengthMs = 120; p.lowCutHz = 100; p.levelDb = 0; }
            if (variant >= 3 && variant <= 5) { p.driven = true; p.driveType = variant - 2; p.driveDb = 24; }   // Hard, Fold, Metal
            if (variant == 9) { p.bounces = 4; p.ball = 0.5f; p.pitchSt = -12; p.pitchStepSt = -5; p.levelDb = 0; }   // Fase 2, pitch giù
            if (variant == 11) { p.delayMs = 30; p.lengthMs = 60; p.lowCutHz = 120; p.envFollow = false; p.cutoffHz = 70; p.envAmount = 0.14f;   // INFEED Classic
                                 p.envTimeMs = 25; p.resonance = 0.2f; p.levelDb = 8; p.ampDecay = 1; p.pitchSt = -12; }
            if (variant == 10) { p.bounces = 4; p.ball = 0.3f; p.pitchStepSt = 7; p.driven = true; p.driveType = 3; p.humanizeMs = 4; p.macro = 1; }
            if (variant >= 6 && variant <= 8) { p.filterType = variant - 5; p.resonance = 0.5f; p.envAmount = 0.35f; }       // Band Pass, High Pass, Formant

            // A) campione per campione (per registrare gli inizi trovati)
            bounce::Engine e; e.setParams (p); e.prepare (SR, 2);
            std::vector<float> L = s.x, R = s.x;
            std::fprintf (log, "%s v%d truth", names[type], variant);
            for (auto o : s.onsets) std::fprintf (log, " %lld", (long long) o);
            std::fprintf (log, "\n%s v%d found", names[type], variant);
            for (size_t i = 0; i < N; ++i)
            {
                float* ch[2] = { &L[i], &R[i] };
                if (e.process (ch, 2, 1)) std::fprintf (log, " %lld", (long long) e.lastOnset);
            }
            std::fprintf (log, "\n");

            // B) a blocchi di 512 (come in Ableton): deve dare lo stesso identico risultato
            bounce::Engine e2; e2.setParams (p); e2.prepare (SR, 2);
            std::vector<float> L2 = s.x, R2 = s.x;
            for (size_t s0 = 0; s0 < N; s0 += 512)
            {
                const int n = (int) std::min<size_t> (512, N - s0);
                float* ch[2] = { L2.data() + s0, R2.data() + s0 };
                e2.process (ch, 2, n);
            }
            double maxd = 0; for (size_t i = 0; i < N; ++i) maxd = std::max (maxd, (double) std::abs (L[i] - L2[i]));
            std::fprintf (log, "%s v%d blockdiff %.3g\n", names[type], variant, maxd);

            // C) solo palleggio
            bounce::Params ps = p; ps.solo = true;
            bounce::Engine e3; e3.setParams (ps); e3.prepare (SR, 2);
            std::vector<float> L3 = s.x, R3 = s.x;
            for (size_t s0 = 0; s0 < N; s0 += 512)
            {
                const int n = (int) std::min<size_t> (512, N - s0);
                float* ch[2] = { L3.data() + s0, R3.data() + s0 };
                e3.process (ch, 2, n);
            }

            const std::string base = outDir + "/" + names[type] + "_v" + std::to_string (variant);
            if (variant == 0) writeWav (outDir + "/" + names[type] + "_input.wav", s.x, s.x);
            writeWav (base + "_out.wav", L2, R2);
            writeWav (base + "_solo.wav", L3, R3);
        }
    }
    std::fclose (log);

    // CPU: 60 s stereo a 48 kHz, kick a sedicesimi (caso peggiore: molte voci)
    Signal s = makeSignal (2);
    std::vector<float> L ((size_t) (SR * 60)), R;
    for (size_t i = 0; i < L.size(); ++i) L[i] = s.x[i % s.x.size()];
    R = L;
    bounce::Params p; p.driven = true; p.lengthMs = 200; p.delayMs = 300;
    bounce::Engine e; e.setParams (p); e.prepare (SR, 2);
    auto t0 = std::chrono::steady_clock::now();
    for (size_t s0 = 0; s0 < L.size(); s0 += 512)
    {
        const int n = (int) std::min<size_t> (512, L.size() - s0);
        float* ch[2] = { L.data() + s0, R.data() + s0 };
        e.process (ch, 2, n);
    }
    const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    std::printf ("CPU: 60 s stereo in %.3f s -> %.2f%% di un core (voci al massimo)\n", secs, secs / 60.0 * 100.0);
    return 0;
}
