// parametri casuali, sample rate diversi, blocchi di lunghezza variabile: niente NaN, niente esplosioni
#include "../Source/BounceEngine.h"
#include <cstdio>
#include <random>
#include <limits>
int main()
{
    std::mt19937 rng (7);
    std::uniform_real_distribution<float> u (0, 1);
    double worst = 0; int bad = 0;
    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        for (int run = 0; run < 40; ++run)
        {
            bounce::Engine e; bounce::Params p; e.prepare (sr, 2);
            int injected = 0;
            std::vector<float> L ((size_t) (sr * 2)), R;
            double ph = 0;
            for (size_t i = 0; i < L.size(); ++i)
            {
                const double t = std::fmod (i / sr, 0.25);
                ph += 2 * 3.14159265 * (45 + 300 * std::exp (-t * 40)) / sr;
                L[i] = (float) (std::sin (ph) * std::exp (-t * 8) * (run % 5 == 0 ? 4.0 : 1.0));   // anche segnali a +12 dB
            }
            R = L;
            size_t s0 = 0;
            while (s0 < L.size())
            {
                p.delayMs = u (rng) * 700; p.lengthMs = u (rng) * 300; p.lowCutHz = u (rng) * 600;
                p.cutoffHz = 20 + u (rng) * 20000; p.envAmount = u (rng); p.envTimeMs = u (rng) * 300;
                p.resonance = u (rng); p.driven = u (rng) > 0.5f; p.driveDb = u (rng) * 40; p.levelDb = -60 + u (rng) * 72;
                p.sensitivity = u (rng); p.solo = u (rng) > 0.8f;
                p.driveType = (int) (u (rng) * 12); p.character = u (rng); p.slope24 = u (rng) > 0.5f; p.envFollow = u (rng) > 0.5f; p.variation = u (rng); p.filterType = (int) (u (rng) * 4); p.keyHz = 100 + u (rng) * 200;
                p.bounces = 1 + (int) (u (rng) * 4); p.ball = u (rng); p.decayDb = -24 * u (rng); p.pitchSt = -12 + 24 * u (rng); p.pitchStepSt = -12 + 24 * u (rng);
                p.swing = u (rng); p.humanizeMs = 10 * u (rng); p.macro = u (rng); p.ppqValid = u (rng) > 0.5f; p.ppqAtBlock = u (rng) * 64; p.bpm = 60 + u (rng) * 140;
                for (auto& t : p.types) t = (int) (u (rng) * 6); p.fillEvery = (int) (u (rng) * 3) * 2; p.fillType = 2 + (int) (u (rng) * 4);
                p.ppqBarStart = std::floor (p.ppqAtBlock / 4) * 4; p.barLenQ = u (rng) > 0.8f ? 3.0 : 4.0;
                p.fx = { u (rng), u (rng), u (rng), 0.25f + u (rng) * 1.25f, u (rng) * 0.9f, 300 + u (rng) * 17000, -12 + 24 * u (rng), u (rng), u (rng), u (rng), u (rng), 36 * u (rng), 10 + 900 * u (rng) };
                for (auto& st : p.steps) st = u (rng);
                e.setParams (p);
                const int n = std::min<int> ((int) (L.size() - s0), (int) (u (rng) * 2048));   // anche blocchi da 0 campioni
                if (u (rng) < 0.01f && n > 0) { L[s0] = std::numeric_limits<float>::quiet_NaN(); ++injected; }   // ingresso NaN ogni tanto
                float* ch[2] = { L.data() + s0, R.data() + s0 };
                e.process (ch, 2, n);
                s0 += (size_t) n;
            }
            // un NaN in ingresso esce NaN solo in quel campione (il dry passa intatto): non deve contagiare il palleggio
            int nanOut = 0; for (float x : L) nanOut += std::isnan (x) ? 1 : 0;
            if (nanOut > injected) bad += nanOut - injected;
            injected = 0;
            for (float x : R) { if (! std::isfinite (x)) ++bad; worst = std::max (worst, (double) std::abs (x)); }
        }
    std::printf ("fuzz: NaN/Inf %d, picco massimo %.2f\n", bad, worst);
    return bad ? 1 : 0;
}
