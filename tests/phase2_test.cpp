// Test Fase 2: multi-bounce con curva pallina, decay, pitch, sequencer a 16 step, swing, humanize, macro.
#include <string>
#include "../Source/BounceEngine.h"
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <vector>

static const double SR = 48000, BPM = 140;
static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("%s %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; }

static std::vector<float> kicks (int beats, int64_t& first, int& step)
{
    step = (int) (SR * 60 / BPM); first = (int64_t) (SR * 0.1);
    std::vector<float> x ((size_t) (first + step * beats + SR), 0.0f);
    for (int b = 0; b < beats; ++b)
    {
        double ph = 0;
        for (int i = 0; i < (int) (SR * 0.3); ++i)
        {
            const double t = i / SR;
            ph += 2 * bounce::kPi * (48 + 260 * std::exp (-t * 45) + 900 * std::exp (-t * 400)) / SR;
            x[(size_t) (first + (int64_t) b * step + i)] += (float) (0.8 * std::sin (ph) * std::exp (-t / 0.126) * std::min (1.0, t / 0.0004));
        }
    }
    return x;
}

// solo palleggio, a blocchi da 256 con posizione del trasporto (ppq 0 sul primo kick)
static std::vector<float> run (bounce::Params p, const std::vector<float>& in, int64_t first, bool transport, int* hitsOut = nullptr)
{
    bounce::Engine e; p.solo = true; p.bpm = (float) BPM; e.prepare (SR, 1);
    std::vector<float> y = in;
    const double spb = SR * 60 / BPM;
    for (size_t s0 = 0; s0 < y.size(); s0 += 256)
    {
        p.ppqValid = transport; p.ppqAtBlock = ((double) s0 - (double) first) / spb;
        p.ppqBarStart = std::floor (p.ppqAtBlock / 4.0) * 4.0;
        e.setParams (p);
        float* ch[1] = { y.data() + s0 };
        e.process (ch, 1, (int) std::min<size_t> (256, y.size() - s0));
    }
    if (hitsOut) *hitsOut = (int) e.totalHits();
    return y;
}

// inizi dei rimbalzi dopo un kick: dove il palleggio riparte dopo almeno 3 ms di quasi silenzio
static std::vector<double> bounceStarts (const std::vector<float>& w, int64_t from, int64_t to)
{
    std::vector<double> st; int quiet = 1000;
    float pk = 0; for (int64_t i = from; i < to; ++i) pk = std::max (pk, std::abs (w[(size_t) i]));
    for (int64_t i = from; i < to; ++i)
    {
        const bool on = std::abs (w[(size_t) i]) > pk * 0.02f;
        if (on && quiet > (int) (0.003 * SR)) st.push_back ((i - from) / SR * 1000.0);
        quiet = on ? 0 : quiet + 1;
    }
    return st;
}

static float peakIn (const std::vector<float>& w, int64_t a, int64_t b) { float m = 0; for (int64_t i = a; i < b; ++i) m = std::max (m, std::abs (w[(size_t) i])); return m; }

int main()
{
    int64_t first; int step;
    auto in = kicks (16, first, step);
    const int64_t k2 = first + 2 * step;   // terzo kick

    {   // 3 rimbalzi equidistanti, Delay 45 ms, Length 20 ms
        bounce::Params p; p.delayMs = 45; p.lengthMs = 20; p.bounces = 3; p.ball = 0; p.decayDb = -6;
        auto w = run (p, in, first, false);
        auto st = bounceStarts (w, k2, k2 + (int64_t) (0.25 * SR));
        std::printf ("     3 rimbalzi, Ball 0: inizi a"); for (double t : st) std::printf (" %.1f", t); std::printf (" ms (attesi 45, 90, 135)\n");
        check (st.size() == 3 && std::abs (st[0] - 45) < 1.5 && std::abs (st[1] - 90) < 1.5 && std::abs (st[2] - 135) < 1.5, "multi-bounce equidistante");
        const float a = peakIn (w, k2 + (int64_t) (0.044 * SR), k2 + (int64_t) (0.088 * SR));
        const float b = peakIn (w, k2 + (int64_t) (0.089 * SR), k2 + (int64_t) (0.133 * SR));
        std::printf ("     livello 2° rimbalzo rispetto al 1°: %.1f dB (Decay -6, più filtro più chiuso)\n", 20 * std::log10 (b / a));
        check (b < a * 0.6f, "ogni rimbalzo più basso (Decay)");
    }
    {   // curva pallina: distanze 45, 31.5, 22 -> inizi 45, 76.5, 98.6
        bounce::Params p; p.delayMs = 45; p.lengthMs = 15; p.bounces = 3; p.ball = 0.5f; p.solo = true; p.bpm = (float) BPM;
        bounce::Engine e; e.prepare (SR, 1); e.setParams (p);
        std::vector<float> y = in; float* ch[1] = { y.data() }; e.process (ch, 1, (int) (first + step / 2));
        std::printf ("     3 rimbalzi, Ball 50%%: a %.1f %.1f %.1f ms (attesi 45, 76.5, 98.6)\n", e.lastBounceMs[0], e.lastBounceMs[1], e.lastBounceMs[2]);
        check (e.lastBounceCount == 3 && std::abs (e.lastBounceMs[1] - 76.5) < 0.1 && std::abs (e.lastBounceMs[2] - 98.55) < 0.1, "curva pallina: i rimbalzi si avvicinano");
        auto w = run (p, in, first, false);
        auto st = bounceStarts (w, k2, k2 + (int64_t) (0.25 * SR));
        check (! st.empty() && std::abs (st[0] - 45) < 1.5, "curva pallina: il primo resta sul Delay");
    }
    {   // pitch: su un punch a 300 Hz fisso, +12 semitoni -> 600 Hz (zero crossing doppi)
        std::vector<float> tone = in; std::fill (tone.begin(), tone.end(), 0.0f);
        for (int b = 0; b < 16; ++b)
            for (int i = 0; i < (int) (SR * 0.2); ++i)
            {
                const double t = i / SR;
                tone[(size_t) (first + (int64_t) b * step + i)] = (float) (0.8 * std::sin (2 * bounce::kPi * 300 * t) * std::exp (-t * 10) * std::min (1.0, t / 0.0004));
            }
        auto zc = [&] (const std::vector<float>& w) { int n = 0; for (int64_t i = k2 + (int64_t) (0.05 * SR); i < k2 + (int64_t) (0.075 * SR); ++i) n += (w[(size_t) i] < 0) != (w[(size_t) i - 1] < 0); return n; };
        bounce::Params p; p.delayMs = 45; p.lengthMs = 40; p.cutoffHz = 5000; p.envAmount = 0; p.lowCutHz = 100;
        auto w0 = run (p, tone, first, false);
        p.pitchSt = 12; auto w12 = run (p, tone, first, false);
        const double ratio = (double) zc (w12) / std::max (1, zc (w0));
        std::printf ("     pitch +12: zero crossing x%.2f (atteso ~x2)\n", ratio);
        check (ratio > 1.85 && ratio < 2.15, "Pitch +12 = un'ottava sopra");
        p.pitchSt = 0; p.pitchStepSt = 7; p.bounces = 3; p.lengthMs = 20;
        auto ws = run (p, in, first, false);
        bool finite = true; for (float x : ws) finite &= std::isfinite (x);
        check (finite && peakIn (ws, 0, (int64_t) ws.size()) < 4.0f, "Pitch Step +7 su 3 rimbalzi: stabile");
    }
    {   // sequencer: kick sui quarti (step 1, 5, 9, 13); palleggio solo su step 1 e 9
        bounce::Params p; p.delayMs = 45; p.lengthMs = 30;
        for (auto& s : p.steps) s = 0;
        p.steps[0] = 1; p.steps[8] = 1;
        int hits = 0;
        auto w = run (p, in, first, true, &hits);
        int withBounce = 0;
        for (int b = 0; b < 16; ++b) if (peakIn (w, first + (int64_t) b * step + (int64_t) (0.04 * SR), first + (int64_t) b * step + (int64_t) (0.1 * SR)) > 0.01f) ++withBounce;
        std::printf ("     sequencer: kick %d, con palleggio %d (attesi 8 su 16)\n", hits, withBounce);
        check (hits == 16 && withBounce == 8, "sequencer: palleggio solo sugli step accesi");
        for (auto& s : p.steps) s = 0.5f;
        auto w2 = run (p, in, first, true);
        int half = 0;
        for (int b = 0; b < 16; ++b) if (peakIn (w2, first + (int64_t) b * step + (int64_t) (0.04 * SR), first + (int64_t) b * step + (int64_t) (0.1 * SR)) > 0.01f) ++half;
        std::printf ("     probabilità 50%%: %d kick su 16 con palleggio\n", half);
        check (half > 2 && half < 14, "probabilità 50%: varia da battuta a battuta");
        for (auto& s : p.steps) s = 1;
        auto w3 = run (p, in, first, false);   // trasporto fermo: sequencer ignorato
        int all = 0;
        for (int b = 0; b < 16; ++b) if (peakIn (w3, first + (int64_t) b * step + (int64_t) (0.04 * SR), first + (int64_t) b * step + (int64_t) (0.1 * SR)) > 0.01f) ++all;
        check (all == 16, "trasporto fermo: palleggio su tutti i kick");
    }
    {   // tipi di passo (kick sui quarti = step 1, 5, 9, 13)
        auto at = [&] (const std::vector<float>& w, int b, double ms0, double ms1)
        { return peakIn (w, first + (int64_t) b * step + (int64_t) (ms0 * 0.001 * SR), first + (int64_t) b * step + (int64_t) (ms1 * 0.001 * SR)); };
        auto zc = [&] (const std::vector<float>& w, int b)   // passaggi per lo zero nel palleggio: misura del pitch
        { int n = 0; const int64_t a = first + (int64_t) b * step + (int64_t) (0.047 * SR); for (int64_t i = a; i < a + (int64_t) (0.02 * SR); ++i) if ((w[(size_t) i] > 0) != (w[(size_t) i + 1] > 0)) ++n; return n; };
        bounce::Params p; p.delayMs = 45; p.lengthMs = 40; p.variation = 0; p.envAmount = 0.5f; p.cutoffHz = 2000;
        p.types = { 1, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0, 1, 0, 0, 0 };   // Bounce, Octave, Ghost, Bounce
        auto w = run (p, in, first, true);
        const float pb = at (w, 0, 40, 100), pg = at (w, 2, 40, 100);
        // pitch su un punch a 600 Hz fisso: Octave -> 300 Hz (metà dei passaggi per lo zero)
        std::vector<float> tone = in; std::fill (tone.begin(), tone.end(), 0.0f);
        for (int b = 0; b < 16; ++b)
            for (int i = 0; i < (int) (SR * 0.2); ++i)
            { const double t = i / SR; tone[(size_t) (first + (int64_t) b * step + i)] = (float) (0.8 * std::sin (2 * bounce::kPi * 600 * t) * std::exp (-t * 10) * std::min (1.0, t / 0.0004)); }
        bounce::Params pt = p; pt.cutoffHz = 5000; pt.envAmount = 0;
        auto wt = run (pt, tone, first, true);
        const int zb = zc (wt, 0), zo = zc (wt, 1);
        std::printf ("     tipi: Bounce picco %.2f, Ghost %.2f; passaggi per lo zero Bounce %d, Octave %d\n", pb, pg, zb, zo);
        check (pb > 0.05f && pg < pb * 0.45f && pg > pb * 0.05f, "passo Ghost: palleggio piano");
        check (zo > 0 && std::abs ((double) zo / zb - 0.5) < 0.12, "passo Octave: un'ottava sotto");
        p.types = { 2, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };   // Double, Roll
        p.lengthMs = 15;
        auto w2 = run (p, in, first, true);
        const auto sd = bounceStarts (w2, first + (int64_t) (0.012 * SR), first + (int64_t) (0.2 * SR));
        const auto sr = bounceStarts (w2, first + step + (int64_t) (0.012 * SR), first + step + (int64_t) (0.2 * SR));
        std::printf ("     Double: %zu colpi (%.1f ms ...), Roll: %zu colpi\n", sd.size(), sd.empty() ? 0.0 : sd[0] + 12, sr.size());
        check (sd.size() == 2 && std::abs (sd[0] + 12 - 22.5) < 2.0, "passo Double: un colpo in più a metà");
        check (sr.size() == 4, "passo Roll: 4 colpi");
        // fill ogni 2 battute, tutto il resto spento: palleggio solo sull'ultimo quarto delle battute 2 e 4
        p.types.fill (0); p.fillEvery = 2; p.fillType = 1; p.lengthMs = 30;
        auto w3 = run (p, in, first, true);
        std::string got;
        for (int b = 0; b < 16; ++b) if (at (w3, b, 40, 100) > 0.01f) got += std::to_string (b) + " ";
        std::printf ("     fill ogni 2 battute: palleggio sui quarti %s(attesi 7 15)\n", got.c_str());
        check (got == "7 15 ", "fill: solo l'ultimo quarto ogni 2 battute");
    }
    {   // pagina FX: ogni effetto si sente dove deve, il kick resta pulito, tutto stabile
        auto rms = [&] (const std::vector<float>& w, int b, double ms0, double ms1)
        { double e = 0; int64_t a = first + (int64_t) b * step + (int64_t) (ms0 * 0.001 * SR), z = first + (int64_t) b * step + (int64_t) (ms1 * 0.001 * SR);
          for (int64_t i = a; i < z; ++i) e += (double) w[(size_t) i] * w[(size_t) i]; return std::sqrt (e / std::max<int64_t> (1, z - a)); };
        bounce::Params p; p.delayMs = 45; p.lengthMs = 40;
        auto w0 = run (p, in, first, true);
        // Reverse Swell: cresce nell'ultimo tratto prima del kick dopo
        bounce::Params pr = p; pr.fx.revMix = 1; pr.fx.revSize = 0.6f;
        auto wr = run (pr, in, first, true);
        const double early = rms (wr, 4, 250, 320), late = rms (wr, 4, 340, 420), off = rms (w0, 4, 340, 420);
        std::printf ("     Reverse Swell: prima del kick %.4f -> %.4f (senza: %.4f)\n", early, late, off);
        check (late > early * 1.3 && late > off * 5 && late > 0.002, "Reverse Swell: cresce verso il kick");
        // Echo a 1/8: la ripetizione del palleggio arriva 1/8 dopo
        bounce::Params pe = p; pe.fx.echoMix = 1; pe.fx.echoBeats = 0.5f; pe.fx.echoFeedback = 0.3f;
        auto we = run (pe, in, first, true);
        const double e1 = rms (we, 4, 250, 300), e0 = rms (w0, 4, 250, 300);
        std::printf ("     Echo 1/8: dopo 214 ms %.4f (senza: %.4f)\n", e1, e0);
        check (e1 > e0 * 5 && e1 > 0.003, "Echo: ripetizione a tempo");
        // Gated Space: chiuso tra kick e palleggio, aperto dopo il palleggio
        bounce::Params ps = p; ps.fx.spaceMix = 1; ps.fx.spaceSize = 0.6f; ps.fx.spaceGate = 0.7f; ps.lengthMs = 20;
        auto wsp = run (ps, in, first, true), wsp0 = run ([&] { auto q = ps; q.fx.spaceMix = 0; return q; } (), in, first, true);
        const double opened = rms (wsp, 4, 120, 200) - rms (wsp0, 4, 120, 200), closed = rms (wsp, 4, 395, 425) - rms (wsp0, 4, 395, 425);
        std::printf ("     Gated Space: aperto %.4f, sul finale %.4f\n", opened, closed);
        check (opened > 0.003 && closed < opened * 0.2, "Gated Space: si apre col palleggio, si chiude prima del kick");
        {   // Pitch Dive: su un punch a 600 Hz il palleggio scende di un'ottava in 50 ms
            std::vector<float> tone = in; std::fill (tone.begin(), tone.end(), 0.0f);
            for (int b = 0; b < 16; ++b)
                for (int i = 0; i < (int) (SR * 0.2); ++i)
                { const double t = i / SR; tone[(size_t) (first + (int64_t) b * step + i)] = (float) (0.8 * std::sin (2 * bounce::kPi * 600 * t) * std::min (1.0, t / 0.0004)); }
            auto zcw = [&] (const std::vector<float>& w, int b, double ms0, double ms1) { int z = 0; const int64_t a = first + (int64_t) b * step + (int64_t) (ms0 * 0.001 * SR), e = first + (int64_t) b * step + (int64_t) (ms1 * 0.001 * SR);
                for (int64_t i = a; i < e; ++i) z += (w[(size_t) i] < 0) != (w[(size_t) i + 1] < 0); return z; };
            bounce::Params pd = p; pd.lengthMs = 150; pd.cutoffHz = 5000; pd.envAmount = 0;
            auto wn = run (pd, tone, first, true);
            pd.fx.diveMix = 1; pd.fx.diveDepthSt = 12; pd.fx.diveTimeMs = 50;
            auto wd = run (pd, tone, first, true);
            const int z0 = zcw (wn, 4, 120, 160), z1 = zcw (wd, 4, 120, 160), zs0 = zcw (wn, 4, 47, 52), zs1 = zcw (wd, 4, 47, 52);
            std::printf ("     Pitch Dive: dopo la frenata %d passaggi per lo zero (senza: %d); all'inizio %d (senza: %d)\n", z1, z0, zs1, zs0);
            check (z0 > 0 && std::abs ((double) z1 / z0 - 0.5) < 0.12 && std::abs (zs1 - zs0) <= 2, "Pitch Dive: parte intonato e scende di un'ottava");
        }
        // tutto al massimo: stabile, niente NaN, niente esplosioni
        bounce::Params px = p; px.fx = { 1, 1, 1, 0.5f, 0.9f, 18000, -12, 1, 1, 1, 1, 36, 20 };
        auto wx = run (px, in, first, true);
        bool fin = true; for (float v : wx) fin = fin && std::isfinite (v);
        const float pkx = peakIn (wx, 0, (int64_t) wx.size());
        std::printf ("     tutti gli effetti al massimo: picco %.2f\n", pkx);
        check (fin && pkx < 4.0f, "FX al massimo: stabile");
    }
    {   // swing: Delay 1/16 -> il palleggio cade su un sedicesimo in levare -> arriva dopo di 1/3 di sedicesimo * swing
        bounce::Params p; p.delayMs = (float) (60000 / BPM / 4); p.lengthMs = 20; p.swing = 1.0f;
        auto w = run (p, in, first, true);
        auto st = bounceStarts (w, k2, k2 + (int64_t) (0.25 * SR));
        const double expect = 60000 / BPM / 4 * (1 + 1.0 / 3);
        std::printf ("     swing 100%% su 1/16: palleggio a %.1f ms (atteso %.1f)\n", st.empty() ? -1 : st[0], expect);
        check (! st.empty() && std::abs (st[0] - expect) < 1.5, "swing sui sedicesimi in levare");
    }
    {   // humanize: inizi diversi da kick a kick, entro +-5 ms
        bounce::Params p; p.delayMs = 45; p.lengthMs = 20; p.humanizeMs = 5;
        auto w = run (p, in, first, false);
        double mn = 1e9, mx = -1e9;
        for (int b = 2; b < 15; ++b) { auto st = bounceStarts (w, first + (int64_t) b * step, first + (int64_t) b * step + (int64_t) (0.2 * SR)); if (! st.empty()) { mn = std::min (mn, st[0]); mx = std::max (mx, st[0]); } }
        std::printf ("     humanize 5 ms: inizi tra %.1f e %.1f ms\n", mn, mx);
        check (mx - mn > 2 && mn > 39 && mx < 51, "humanize: timing che varia entro i limiti");
    }
    {   // macro: 100% = più rimbalzi e più forte; 0% = meno
        bounce::Params p; p.delayMs = 45; p.lengthMs = 15; p.bounces = 2;
        p.macro = 1; auto hi = run (p, in, first, false);
        p.macro = 0; auto lo = run (p, in, first, false);
        const auto sh = bounceStarts (hi, k2, k2 + (int64_t) (0.3 * SR)), sl = bounceStarts (lo, k2, k2 + (int64_t) (0.3 * SR));
        std::printf ("     macro 100%%: %zu rimbalzi, picco %.3f | macro 0%%: %zu rimbalzi, picco %.3f\n", sh.size(), peakIn (hi, k2, k2 + 14400), sl.size(), peakIn (lo, k2, k2 + 14400));
        check (sh.size() == 4 && sl.size() == 1 && peakIn (hi, k2, k2 + 14400) > 2 * peakIn (lo, k2, k2 + 14400), "macro BOUNCE");
    }
    {   // B1 (revisione Fable): pitch 0 + Variation: nessun palleggio deve sparire (cast fuori range su x86)
        const int st16 = (int) (SR * 0.1), nk = 1500;
        std::vector<float> roll ((size_t) (st16 * nk + SR), 0.0f);
        for (int b = 0; b < nk; ++b) for (int i = 0; i < (int) (SR * 0.06); ++i)
        { const double t = i / SR; roll[(size_t) (b * st16 + 2400 + i)] = (float) (0.8 * std::sin (2 * bounce::kPi * (60 + 300 * std::exp (-t * 60)) * t) * std::exp (-t * 30)); }
        bounce::Params p; p.delayMs = 30; p.lengthMs = 20; p.variation = 1.0f;
        auto w = run (p, roll, 2400, false);
        int weak = 0; float ref = 0;
        std::vector<float> pk;
        for (int b = 2; b < nk - 1; ++b) pk.push_back (peakIn (w, b * st16 + 2400 + (int) (0.025 * SR), b * st16 + 2400 + (int) (0.06 * SR)));
        for (float x : pk) ref = std::max (ref, x);
        for (float x : pk) if (x < ref * 0.3f) ++weak;
        std::printf ("     %zu kick con Variation 100%%: palleggi quasi muti %d\n", pk.size(), weak);
        check (weak == 0, "nessun palleggio sparisce con pitch 0 + Variation");
    }
    {   // B3/I1: rullata a sedicesimi, 4 rimbalzi, Length 250, Driven: CPU limitata dal tetto di voci
        std::vector<float> roll ((size_t) (SR * 20), 0.0f);
        const int st16 = (int) (SR * 60 / 160 / 4);
        for (int b = 0; b * st16 + (int) (SR * 0.06) < (int) roll.size(); ++b) for (int i = 0; i < (int) (SR * 0.06); ++i)
        { const double t = i / SR; roll[(size_t) (b * st16 + i)] += (float) (0.8 * std::sin (2 * bounce::kPi * (60 + 300 * std::exp (-t * 60)) * t) * std::exp (-t * 30)); }
        bounce::Params p; p.delayMs = 60; p.lengthMs = 250; p.bounces = 4; p.driven = true; p.driveType = 0; p.bpm = 160;
        p.fx = { 1, 0.7f, 1, 0.5f, 0.6f, 6000, -5, 1, 0.6f, 0.7f, 1, 12, 150 };   // con tutti gli effetti accesi
        bounce::Engine e; e.setParams (p); e.prepare (SR, 2);
        std::vector<float> L = roll, R = roll;
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t s0 = 0; s0 < L.size(); s0 += 512) { float* ch[2] = { L.data() + s0, R.data() + s0 }; e.process (ch, 2, (int) std::min<size_t> (512, L.size() - s0)); }
        const double cpu = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / 20.0 * 100.0;
        std::printf ("     caso estremo (sedicesimi, 4 rimbalzi, 250 ms, Driven, tutti gli FX, stereo 48 kHz): %.1f%% di un core\n", cpu);
        if (std::getenv ("CI") == nullptr) check (cpu < 30.0, "CPU limitata nel caso estremo (prima della correzione: ~64%)");
        else std::printf ("     (in CI la CPU si misura soltanto: le macchine condivise non sono affidabili per i tempi)\n");
    }
    std::printf (fails ? "\nPROBLEMI: %d\n" : "\nTUTTO OK\n", fails);
    return fails ? 1 : 0;
}
