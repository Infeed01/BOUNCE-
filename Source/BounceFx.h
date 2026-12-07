// BOUNCE - effetti sul solo palleggio (il kick resta pulito): Reverse Swell, Echo, Gated Space.
// Tutto a tempo coi BPM. Ogni effetto è una mandata: il palleggio resta, l'effetto si aggiunge col suo Mix.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bounce
{
struct FxParams
{
    float revMix = 0, revSize = 0.5f;                         // Reverse Swell: mandata 0..1, dimensione 0..1
    float echoMix = 0, echoBeats = 0.5f, echoFeedback = 0.45f, echoToneHz = 4000, echoPitchSt = 0;
    float spaceMix = 0, spaceSize = 0.4f, spaceGate = 0.7f;   // Gated Space: quanto resta aperto tra palleggio e kick dopo
    float diveMix = 0, diveDepthSt = 12, diveTimeMs = 180;    // Pitch Dive: il palleggio frena come un vinile
};

// ------------------------------------------------------------- riverbero FDN a 8 linee (Hadamard), con smorzamento
class Fdn
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        static const double ms[8] = { 29.7, 37.1, 41.1, 43.7, 47.9, 53.3, 59.9, 67.1 };
        for (int i = 0; i < 8; ++i)
        {
            const int n = (int) (ms[i] * 0.001 * sr * 1.6) + 4;   // fino a x1.6 per "Size"
            lines[(size_t) i].assign ((size_t) n, 0.0f);
            baseLen[(size_t) i] = ms[i] * 0.001 * sr;
        }
        static const double apMs[2] = { 4.7, 7.3 };
        for (int i = 0; i < 2; ++i) { ap[(size_t) i].assign ((size_t) (apMs[i] * 0.001 * sr) + 2, 0.0f); apPos[(size_t) i] = 0; }
        reset();
    }
    void reset()
    {
        for (auto& l : lines) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& a : ap) std::fill (a.begin(), a.end(), 0.0f);
        pos = 0; lp.fill (0.0);
    }
    // t60 in secondi, scala delle linee 0.6..1.6, smorzamento (frequenza di taglio del passa basso nel ritorno)
    void set (double t60, double scale, double dampHz)
    {
        for (int i = 0; i < 8; ++i)
        {
            len[(size_t) i] = std::clamp ((int) (baseLen[(size_t) i] * scale), 8, (int) lines[(size_t) i].size() - 1);
            g[(size_t) i] = std::pow (10.0, -3.0 * len[(size_t) i] / (std::max (0.05, t60) * sr));
        }
        dampA = std::exp (-2.0 * 3.14159265358979 * std::clamp (dampHz, 500.0, 18000.0) / sr);
    }
    // ingresso stereo, uscita stereo decorrelata
    void process (double inL, double inR, double& outL, double& outR) noexcept
    {
        double x = 0.5 * (inL + inR);
        for (int a = 0; a < 2; ++a)   // diffusione iniziale
        {
            auto& b = ap[(size_t) a]; const int n = (int) b.size(); int& p = apPos[(size_t) a];
            const double d = b[(size_t) p], y = -0.6 * x + d;
            b[(size_t) p] = (float) (x + 0.6 * y); if (++p >= n) p = 0; x = y;
        }
        std::array<double, 8> o;
        for (int i = 0; i < 8; ++i)
        {
            const auto& l = lines[(size_t) i]; const int n = (int) l.size();
            int r = (int) (pos % (uint32_t) n) - len[(size_t) i]; if (r < 0) r += n;
            double v = l[(size_t) r];
            lp[(size_t) i] = v + dampA * (lp[(size_t) i] - v);   // smorzamento delle alte nel ritorno
            o[(size_t) i] = lp[(size_t) i] * g[(size_t) i];
        }
        outL = o[0] - o[2] + o[4] - o[6] + 0.5 * (o[1] - o[5]);
        outR = o[1] - o[3] + o[5] - o[7] + 0.5 * (o[2] - o[6]);
        // Hadamard 8x8 (veloce) e rientro
        double h[8];
        for (int i = 0; i < 8; ++i) h[i] = o[(size_t) i];
        for (int s = 1; s < 8; s <<= 1)
            for (int i = 0; i < 8; i += s << 1)
                for (int j = i; j < i + s; ++j) { const double a = h[j], b = h[j + s]; h[j] = a + b; h[j + s] = a - b; }
        const double norm = 0.35355339059327373;   // 1/sqrt(8)
        for (int i = 0; i < 8; ++i)
        {
            auto& l = lines[(size_t) i]; const int n = (int) l.size();
            const double inj = (i & 1) ? inR - inL * 0.3 : inL - inR * 0.3;
            l[(size_t) (pos % (uint32_t) n)] = (float) (h[i] * norm + 0.35 * (x + 0.25 * inj));
        }
        ++pos;
    }
private:
    double sr = 48000, dampA = 0.5;
    std::array<std::vector<float>, 8> lines;
    std::array<double, 8> baseLen {}, g {}, lp {};
    std::array<int, 8> len {};
    std::array<std::vector<float>, 2> ap;
    std::array<int, 2> apPos {};
    uint32_t pos = 0;
};

// ------------------------------------------------------------- pitch shifter a due teste (per le ripetizioni dell'Echo)
class PitchShift
{
public:
    void prepare (double sampleRate) { win = std::max (256, (int) (0.05 * sampleRate)); buf.assign ((size_t) (win * 2 + 8), 0.0f); reset(); }
    void reset() { std::fill (buf.begin(), buf.end(), 0.0f); w = 0; ph = 0; }
    double process (double x, double ratio) noexcept
    {
        const int n = (int) buf.size();
        buf[(size_t) w] = (float) x;
        if (std::abs (ratio - 1.0) < 1e-4) { const double y = x; if (++w >= n) w = 0; return y; }
        ph += (1.0 - ratio) / win; ph -= std::floor (ph);
        double y = 0;
        for (int t = 0; t < 2; ++t)
        {
            const double p = std::fmod (ph + 0.5 * t, 1.0), d = 2.0 + p * win;
            double rp = w - d; while (rp < 0) rp += n;
            const int i0 = (int) rp, i1 = (i0 + 1) % n; const double fr = rp - i0;
            const double s = buf[(size_t) i0] + (buf[(size_t) i1] - buf[(size_t) i0]) * fr;
            y += s * std::sin (3.14159265358979 * p);   // finestra: le due teste si danno il cambio senza click
        }
        if (++w >= n) w = 0;
        return y * 0.7071;
    }
private:
    std::vector<float> buf; int win = 2400, w = 0; double ph = 0;
};

// ------------------------------------------------------------- catena degli effetti
class FxChain
{
public:
    static constexpr int kSlots = 4;
    static constexpr double kMaxRevSec = 1.6, kMaxEchoSec = 2.2;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        spaceVerb.prepare (sr);
        for (auto& sl : slots) sl.verb.prepare (sr);
        for (auto& s : slots) for (auto& b : s.buf) b.assign ((size_t) (kMaxRevSec * sr) + 8, 0.0f);
        for (auto& e : echo) e.assign ((size_t) (kMaxEchoSec * sr) + 8, 0.0f);
        for (auto& p : shift) p.prepare (sr);
        for (auto& b : diveBuf) b.assign ((size_t) (2.0 * sr) + 8, 0.0f);
        smA = std::exp (-1.0 / (0.02 * sr));
        gateAtt = std::exp (-1.0 / (0.003 * sr)); gateRel = std::exp (-1.0 / (0.008 * sr));
        hpA = std::exp (-2.0 * 3.14159265358979 * 150.0 / sr);
        reset();
    }
    void reset()
    {
        spaceVerb.reset();
        for (auto& s : slots) { s.state = 0; s.verb.reset(); for (auto& b : s.buf) std::fill (b.begin(), b.end(), 0.0f); }
        resetEcho();
        resetDive();
        revOn = echoOn = spaceOn = diveOn = false;
        revSm = echoSm = spaceSm = diveSm = 0; gate = 0; gateOpenAt = gateCloseAt = -1;
    }
    void set (const FxParams& np, double bpm, double bounceDelayMs)
    {
        fp = np;
        beatMs = 60000.0 / std::clamp (bpm, 30.0, 400.0);
        delayMs = bounceDelayMs;
        spaceVerb.set (0.25 + 2.5 * fp.spaceSize, 0.6 + 0.8 * fp.spaceSize, 7000);
        echoLen = std::clamp ((int) std::lround (fp.echoBeats * beatMs * 0.001 * sr), 16, (int) echo[0].size() - 2);
        toneA = std::exp (-2.0 * 3.14159265358979 * std::clamp ((double) fp.echoToneHz, 300.0, 18000.0) / sr);
        // effetto acceso: se riparte da spento si svuota, così non torna fuori una coda vecchia
        const bool r = fp.revMix > 0.0005f, e = fp.echoMix > 0.0005f, s = fp.spaceMix > 0.0005f;
        if (r && ! revOn) for (auto& sl : slots) sl.state = 0;
        if (e && ! echoOn) resetEcho();
        if (s && ! spaceOn) spaceVerb.reset();
        const bool d = fp.diveMix > 0.0005f;
        if (d && ! diveOn) resetDive();
        revOn = r; echoOn = e; spaceOn = s; diveOn = d;
    }
    bool active() const noexcept { return revOn || echoOn || spaceOn || diveOn || revSm > 1e-4 || echoSm > 1e-4 || spaceSm > 1e-4 || diveSm > 1e-4; }

    // un kick riconosciuto (inizio del colpo in campioni)
    void onKick (int64_t onset) noexcept
    {
        const double D = beatMs * 0.001 * sr, b = std::max (0.0, delayMs * 0.001 * sr);
        // Gated Space: si chiude sul colpo, si riapre col palleggio, resta aperto per Gate del tempo fino al kick dopo
        gateCloseAtKick = onset;
        nextDiveStart = onset + (int64_t) b;   // Pitch Dive: riparte dal pitch giusto a ogni palleggio
        gateOpenAt = onset + (int64_t) b;
        const double free = std::max (0.0, D * std::ceil (std::max (1.0, (b + 1.0) / D)) - b);
        gateCloseAt = gateOpenAt + (int64_t) (std::clamp ((double) fp.spaceGate, 0.05, 1.0) * free) - (int64_t) (0.004 * sr);
        if (! revOn) return;
        // Reverse Swell: si registra il riverbero del palleggio per W e lo si suona al contrario subito dopo,
        // così finisce esattamente su un kick (k battute dopo questo): W = (k*D - b) / 2
        double k = std::ceil ((b + 2.0 * 0.12 * D) / D), W = (k * D - b) * 0.5;
        while (W > kMaxRevSec * sr - 8 && k > 1) { k -= 1; W = (k * D - b) * 0.5; }
        if (W < 0.03 * sr || W > kMaxRevSec * sr - 8) return;
        for (auto& s : slots)
            if (s.state == 0)
            {
                // riverbero tutto suo, che si spegne dentro la finestra: al contrario diventa una salita netta
                s.state = 1; s.start = onset + (int64_t) b; s.len = (int) W; s.pos = 0;
                s.verb.reset();
                s.verb.set (W / sr * (0.7 + 2.3 * fp.revSize), 0.7 + 0.9 * fp.revSize, 6000 + 6000 * fp.revSize);
                return;
            }
    }

    // un campione: wet = palleggio (già col suo livello) -> si aggiungono gli effetti
    void process (double* wet, int nch, int64_t now) noexcept
    {
        diveSm = (diveOn ? fp.diveMix : 0.0) + smA * (diveSm - (diveOn ? fp.diveMix : 0.0));
        if (diveOn || diveSm > 1e-4) processDive (wet, nch, now);
        const double inL = wet[0], inR = nch > 1 ? wet[1] : wet[0];
        revSm  = (revOn ? fp.revMix : 0.0) + smA * (revSm - (revOn ? fp.revMix : 0.0));
        echoSm = (echoOn ? fp.echoMix : 0.0) + smA * (echoSm - (echoOn ? fp.echoMix : 0.0));
        spaceSm = (spaceOn ? fp.spaceMix : 0.0) + smA * (spaceSm - (spaceOn ? fp.spaceMix : 0.0));
        double addL = 0, addR = 0;

        if (revOn || revSm > 1e-4)
        {
            for (auto& s : slots)
            {
                if (s.state == 1 && now >= s.start)          // registra
                {
                    double rl, rr; s.verb.process (inL, inR, rl, rr);
                    s.buf[0][(size_t) s.pos] = (float) rl; s.buf[1][(size_t) s.pos] = (float) rr;
                    if (++s.pos >= s.len) { s.state = 2; s.pos = s.len - 1; }
                }
                else if (s.state == 2)                       // suona al contrario: cresce verso il kick
                {
                    const int done = s.len - 1 - s.pos, fadeIn = std::max (1, s.len / 6), fadeOut = std::max (1, (int) (0.004 * sr));
                    double g = std::min (1.0, (double) done / fadeIn) * std::min (1.0, (double) (s.pos + 1) / fadeOut);
                    addL += s.buf[0][(size_t) s.pos] * g * revSm * 3.2;
                    addR += s.buf[1][(size_t) s.pos] * g * revSm * 3.2;
                    if (--s.pos < 0) s.state = 0;
                }
            }
        }
        if (echoOn || echoSm > 1e-4)
        {
            const int n = (int) echo[0].size();
            int r = ePos - echoLen; if (r < 0) r += n;
            const double dl = echo[0][(size_t) r], dr = echo[1][(size_t) r];
            const double fb = std::clamp ((double) fp.echoFeedback, 0.0, 0.9), ratio = std::exp2 (std::clamp ((double) fp.echoPitchSt, -12.0, 12.0) / 12.0);
            // ritorno: passa basso (Tone) e passa alto a 150 Hz (il sub resta pulito), poi pitch per ripetizione
            auto fbPath = [&] (double x, int k) {
                tone[(size_t) k] = x + toneA * (tone[(size_t) k] - x);
                const double hp = tone[(size_t) k] - hpS[(size_t) k]; hpS[(size_t) k] += (1.0 - hpA) * hp;
                return shift[(size_t) k].process (std::tanh (hp), ratio);
            };
            const double back0 = fbPath (dl, 0), back1 = fbPath (dr, 1);
            // ping-pong: il palleggio entra a sinistra, ogni ripetizione cambia lato
            echo[0][(size_t) ePos] = (float) (0.5 * (inL + inR) + fb * back1);
            echo[1][(size_t) ePos] = (float) (fb * back0);
            if (++ePos >= n) ePos = 0;
            if (nch > 1) { addL += dl * echoSm; addR += dr * echoSm; }
            else { addL += (dl + dr) * 0.7 * echoSm; addR += (dl + dr) * 0.7 * echoSm; }
        }
        if (spaceOn || spaceSm > 1e-4)
        {
            double sl, sr2; spaceVerb.process (inL, inR, sl, sr2);
            const bool open = gateOpenAt >= 0 && now >= gateOpenAt && now < gateCloseAt;
            const double tgt = open ? 1.0 : 0.0;
            gate = tgt + (tgt > gate ? gateAtt : gateRel) * (gate - tgt);
            addL += sl * gate * spaceSm * 1.6; addR += sr2 * gate * spaceSm * 1.6;
        }
        if (nch > 1) { wet[0] += addL; wet[1] += addR; }
        else wet[0] += 0.5 * (addL + addR);
    }

private:
    // Pitch Dive: il palleggio passa da una linea di ritardo letta a velocità che cala (come un nastro che si ferma)
    void processDive (double* wet, int nch, int64_t now) noexcept
    {
        const int n = (int) diveBuf[0].size();
        for (int k = 0; k < nch; ++k) diveBuf[(size_t) k][(size_t) dW] = (float) wet[k];
        if (nextDiveStart >= 0 && now >= nextDiveStart)   // nuovo palleggio: si riparte a velocità piena, la frenata vecchia sfuma
        {
            dOld = dCur; rOld = rCur; fadeOld = 1.0; dCur = 0; diveT0 = nextDiveStart; nextDiveStart = -1;
        }
        double r = 1.0;
        if (diveT0 >= 0)
        {
            const double x = std::min (1.0, (double) (now - diveT0) / std::max (1.0, fp.diveTimeMs * 0.001 * sr));
            r = 1.0 - (1.0 - std::exp2 (-std::clamp ((double) fp.diveDepthSt, 0.0, 36.0) / 12.0)) * x;
        }
        rCur = r;
        auto read = [&] (int k, double d) {
            d = std::clamp (d, 0.0, (double) n - 4.0);
            double rp = dW - d; while (rp < 0) rp += n;
            const int i0 = (int) rp, i1 = (i0 + 1) % n; const double fr = rp - i0;
            return diveBuf[(size_t) k][(size_t) i0] + (diveBuf[(size_t) k][(size_t) i1] - diveBuf[(size_t) k][(size_t) i0]) * fr; };
        const double room = n - 8.0;
        for (int k = 0; k < nch; ++k)
        {
            double y = dCur < room ? read (k, dCur) : 0.0;
            if (fadeOld > 0) y = y * (1.0 - fadeOld) + (dOld < room ? read (k, dOld) : 0.0) * fadeOld;
            wet[k] = wet[k] * (1.0 - diveSm) + y * diveSm;
        }
        dCur += 1.0 - r;
        if (fadeOld > 0) { dOld += 1.0 - rOld; fadeOld = std::max (0.0, fadeOld - 1.0 / (0.004 * sr)); }
        if (++dW >= n) dW = 0;
    }
    void resetDive() { for (auto& b : diveBuf) std::fill (b.begin(), b.end(), 0.0f); dW = 0; dCur = dOld = 0; rCur = rOld = 1; fadeOld = 0; diveT0 = nextDiveStart = -1; }

    void resetEcho() { for (auto& e : echo) std::fill (e.begin(), e.end(), 0.0f); ePos = 0; tone.fill (0); hpS.fill (0); for (auto& p : shift) p.reset(); }

    struct Slot { int state = 0; int64_t start = 0; int len = 0, pos = 0; std::array<std::vector<float>, 2> buf; Fdn verb; };
    FxParams fp;
    double sr = 48000, beatMs = 428.57, delayMs = 214.0, smA = 0.999;
    Fdn spaceVerb;
    std::array<Slot, kSlots> slots;
    std::array<std::vector<float>, 2> echo;
    std::array<PitchShift, 2> shift;
    std::array<double, 2> tone {}, hpS {};
    double toneA = 0.5, hpA = 0.98;
    int ePos = 0, echoLen = 1000;
    bool revOn = false, echoOn = false, spaceOn = false;
    double revSm = 0, echoSm = 0, spaceSm = 0, gate = 0, gateAtt = 0.99, gateRel = 0.99;
    int64_t gateOpenAt = -1, gateCloseAt = -1, gateCloseAtKick = -1;
    std::array<std::vector<float>, 2> diveBuf;
    int dW = 0; double dCur = 0, dOld = 0, rCur = 1, rOld = 1, fadeOld = 0, diveSm = 0; bool diveOn = false;
    int64_t diveT0 = -1, nextDiveStart = -1;
};
} // namespace bounce
