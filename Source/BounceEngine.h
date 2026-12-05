#pragma once
// BOUNCE - motore del palleggio (Fase 1)
// C++ puro, nessuna dipendenza da JUCE: si testa offline e si usa identico nel plugin.
//
// Catena per ogni colpo di kick:
//   rilevamento -> inizio del colpo (indietro fino allo zero crossing) -> copia del punch (Length)
//   -> Drive (solo se Source = Driven) -> Low Cut 48 dB/ott -> passa basso che si apre (envelope)
//   -> livello -> sommato al segnale dry, che passa INTATTO (latenza zero, fase del kick invariata).

#include <algorithm>
#include <atomic>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bounce
{
constexpr double kPi = 3.14159265358979323846;

struct Params
{
    float delayMs     = 45.0f;    // distanza del rimbalzo dall'inizio del kick
    float lengthMs    = 40.0f;    // durata della copia del punch
    float lowCutHz    = 120.0f;    // sotto questa frequenza il palleggio non ha niente (fase protetta)
    float cutoffHz    = 400.0f;   // passa basso: punto di partenza (chiuso)
    float envAmount   = 0.18f;    // 0..1 -> apertura 0..8 ottave
    float envTimeMs   = 40.0f;    // tempo in cui il filtro si apre
    float resonance   = 0.2f;     // 0..1
    bool  driven      = false;    // Source: false = Clean, true = Driven
    int   driveType   = 0;        // 0 Soft, 1 Hard, 2 Fold, 3 Metal (intonato su Key)
    float driveDb     = 12.0f;    // 0..36 dB, usato solo se driven
    float keyHz       = 174.61f;  // tonalità per il Metal (default F)
    int   filterType  = 0;        // 0 Low Pass, 1 Band Pass, 2 High Pass, 3 Formant
    float levelDb     = -6.0f;    // volume del palleggio
    float sensitivity = 0.5f;     // 0..1 rilevamento colpi
    bool  solo        = false;    // ascolta solo il palleggio (per tararlo)
    float bpm         = 140.0f;   // tempo del progetto (display, sequencer, swing)

    // ---- Fase 2
    int   bounces     = 1;        // 1..4 rimbalzi per kick
    float decayDb     = -6.0f;    // ogni rimbalzo è più basso di tanto
    float ball        = 0.0f;     // 0..1: 0 = rimbalzi equidistanti, 1 = si avvicinano come una pallina
    float pitchSt     = 0.0f;     // pitch di tutto il palleggio (semitoni)
    float pitchStepSt = 0.0f;     // pitch aggiunto a ogni rimbalzo successivo (semitoni)
    float swing       = 0.0f;     // 0..1 sui sedicesimi in levare
    float humanizeMs  = 0.0f;     // spostamento casuale +-ms
    float macro       = 0.5f;     // macro BOUNCE: 0.5 = neutra
    std::array<float, 16> steps { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };   // probabilità per sedicesimo della battuta
    bool  ppqValid    = false;    // trasporto attivo: posizione in battuta nota
    double ppqAtBlock = 0.0;      // posizione (in quarti) del primo campione del blocco
};

// ------------------------------------------------------------------ filtri
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline double run (double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() noexcept { z1 = z2 = 0; }
    void setHP (double sr, double fc, double q)
    {
        const double w = 2.0 * kPi * fc / sr, c = std::cos (w), al = std::sin (w) / (2.0 * q), a0 = 1.0 + al;
        b0 = (1.0 + c) / 2.0 / a0; b1 = -(1.0 + c) / a0; b2 = b0;
        a1 = -2.0 * c / a0; a2 = (1.0 - al) / a0;
    }
};

// passa alto Butterworth 8° ordine (48 dB/ottava): quattro biquad con le Q di Butterworth
struct LowCut8
{
    std::array<Biquad, 4> s;
    void set (double sr, double fc)
    {
        static constexpr double q[4] = { 0.50979558, 0.60134489, 0.89997622, 2.56291545 };
        for (int i = 0; i < 4; ++i) s[(size_t) i].setHP (sr, fc, q[i]);
    }
    void reset() noexcept { for (auto& b : s) b.reset(); }
    inline double run (double x) noexcept { for (auto& b : s) x = b.run (x); return x; }
};

// passa basso a variabili di stato (TPT): stabile anche con il cutoff che si muove a ogni campione
struct SvfLP
{
    double ic1 = 0, ic2 = 0;
    void reset() noexcept { ic1 = ic2 = 0; }
    inline double run (double x, double g, double k) noexcept
    {
        const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const double v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1; ic2 = 2.0 * v2 - ic2;
        lastBp = v1; lastHp = x - k * v1 - v2;
        return v2;
    }
    double lastBp = 0, lastHp = 0;   // uscite passa banda e passa alto dell'ultimo campione
};

// ------------------------------------------------------------------ rilevatore di colpo
// Stessa logica di FORGE KICK: tre bande (tutto, >150 Hz, >1.5 kHz), ognuna confronta il suo
// inviluppo con la "valle" recente, così regge kick lunghi, distorti e con coda di rumble.
struct HitDetector
{
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        aF = coef (0.3); rF = coef (20.0); vR = coef (40.0);
        refractory = (int) (0.07 * sr);
        hp[0].setHP (sr, 150.0, 0.70710678); hp[1].setHP (sr, 1500.0, 0.70710678);
        reset();
    }
    void reset()
    {
        for (auto& b : env) b = 0;
        for (auto& b : valley) b = 0;
        hp[0].reset(); hp[1].reset();
        since = 1 << 30;
    }
    void setSensitivity (float s) // 0..1, 0.5 = come FORGE KICK
    {
        thrScale = (float) std::pow (10.0, (0.5 - s) * 2.0);      // +-20 dB sulle soglie
        ratioScale = 1.0f + (0.5f - s) * 0.8f;                     // 0.6..1.4 sul rapporto con la valle
    }
    bool process (double mono, double peak) noexcept
    {
        const double in[3] = { peak, std::abs (hp[0].run (mono)), std::abs (hp[1].run (mono)) };
        bool trig = false;
        for (int b = 0; b < 3; ++b)
        {
            const double x = in[b];
            env[b] = x > env[b] ? aF * (env[b] - x) + x : rF * (env[b] - x) + x;
            valley[b] = env[b] < valley[b] ? env[b] : vR * (valley[b] - env[b]) + env[b];
            const double t = thr[b] * thrScale;
            above[b] = env[b] > t && env[b] > valley[b] * ratio[b] * ratioScale + t * 0.2;
        }
        // per BOUNCE il colpo deve avere attacco sopra 150 Hz: il rumble o un basso da soli non fanno scattare
        trig = above[1] || above[2];
        lastHp = env[1];
        if (since < (1 << 30)) ++since;
        if (trig && since > refractory) { since = 0; return true; }
        return false;
    }

    double sr = 44100.0;
    int since = 1 << 30, refractory = 3087;
    double lastHp = 0;   // inviluppo della banda sopra 150 Hz, per trovare l'inizio preciso

private:
    double coef (double ms) const { return std::exp (-1.0 / (sr * ms * 0.001)); }
    Biquad hp[2];
    double env[3] {}, valley[3] {};
    bool above[3] {};
    static constexpr double thr[3] = { 0.05, 0.02, 0.01 }, ratio[3] = { 2.2, 3.0, 5.0 };
    double aF = 0, rF = 0, vR = 0;
    float thrScale = 1.0f, ratioScale = 1.0f;
};

// ------------------------------------------------------------------ istantanea per il display
// L'ultimo kick (canale 1) e il suo palleggio, dall'inizio del colpo in poi, per disegnarli sulla griglia.
struct Snapshot
{
    std::vector<float> in, wet;   // campioni dall'inizio del colpo - preMs
    int n = 0;                    // campioni validi
    double sr = 48000, preMs = 5, delayMs = 0, lengthMs = 0, bpm = 140;
    uint32_t seq = 0;             // cresce a ogni nuovo colpo catturato
};

// ------------------------------------------------------------------ motore
class Engine
{
public:
    static constexpr int kMaxCh = 2, kVoices = 32;
    static constexpr double kMaxDelayMs = 600.0, kMaxLengthMs = 250.0, kMinDelayMs = 8.0;

    void prepare (double sampleRate, int numChannels)
    {
        sr = sampleRate;
        nch = std::clamp (numChannels, 1, kMaxCh);
        ringSize = 1;
        const int need = (int) (sr * (kMaxDelayMs * 4.0 + kMaxLengthMs * 2.0 + 200.0) * 0.001);   // anche 4 rimbalzi lunghi
        while (ringSize < need) ringSize <<= 1;
        for (auto& r : ring) r.assign ((size_t) ringSize, 0.0f);
        hpRing.assign ((size_t) ringSize, 0.0f);
        wetRing.assign ((size_t) ringSize, 0.0f);
        capMax = (int) (sr * kCapMaxMs * 0.001) + 8;
        for (auto& b : snaps) { b.in.assign ((size_t) capMax, 0.0f); b.wet.assign ((size_t) capMax, 0.0f); b.sr = sr; }
        mask = ringSize - 1;
        det.prepare (sr);
        det.setSensitivity (p.sensitivity);
        tailSamples = (int) (0.03 * sr);
        confirmSamples = (int) (0.004 * sr);
        hitRefDecay = std::exp (-1.0 / (sr * 3.0));   // il riferimento dei kick scende in ~3 s
        levelSm = dbToGain (p.levelDb);
        levelCoef = std::exp (-1.0 / (sr * 0.02));
        reset();
    }

    void reset()
    {
        for (auto& r : ring) std::fill (r.begin(), r.end(), 0.0f);
        std::fill (hpRing.begin(), hpRing.end(), 0.0f);
        std::fill (wetRing.begin(), wetRing.end(), 0.0f);
        capEnd = -1;
        for (auto& v : voices) v.active = false;
        det.reset();
        pending = -1; pendingMax = 0; hitRef = 0;
        now = 0;
        hits = 0;
    }

    void setParams (const Params& np)
    {
        if (np.sensitivity != p.sensitivity) det.setSensitivity (np.sensitivity);
        p = np;
    }

    // canali processati sul posto; ritorna quanti colpi ha riconosciuto in questo blocco
    int process (float* const* ch, int numCh, int n) noexcept
    {
        const int c = std::min (numCh, nch);
        blockStart = now;
        const double levelTarget = dbToGain (p.levelDb);
        int found = 0;
        for (int i = 0; i < n; ++i)
        {
            // 1) scrivi l'ingresso nel buffer circolare e cerca il colpo
            double mono = 0, peak = 0;
            for (int k = 0; k < c; ++k)
            {
                const float x = ch[k][i];
                ring[(size_t) k][(size_t) (now & mask)] = x;
                mono += x; peak = std::max (peak, (double) std::abs (x));
            }
            mono /= c;
            const bool hit = det.process (mono, peak);
            hpRing[(size_t) (now & mask)] = (float) det.lastHp;
            // conferma del colpo: si aspettano 4 ms e si guarda quanto sale l'attacco sopra 150 Hz.
            // Se è molto più piccolo dei kick recenti (un picco di rumble) si scarta e il rilevatore
            // torna subito pronto, così il kick vero che arriva dopo non viene perso.
            if (hit && pending < 0) { pending = confirmSamples; pendingMax = 0; }
            if (pending >= 0)
            {
                pendingMax = std::max (pendingMax, det.lastHp);
                if (pending-- == 0)
                {
                    pending = -1;
                    if (pendingMax >= 0.15 * hitRef)
                    {
                        hitRef = std::max (hitRef, pendingMax);
                        startVoice (c); ++found; ++hits;
                    }
                    else det.since = det.refractory + 1;   // falso allarme: pronto per il prossimo
                }
            }
            hitRef *= hitRefDecay;

            // 2) somma le voci
            levelSm = levelTarget + levelCoef * (levelSm - levelTarget);
            for (int k = 0; k < c; ++k)
            {
                double wet = 0;
                for (auto& v : voices) if (v.active) wet += v.render (*this, k);
                const float dry = ch[k][i];
                ch[k][i] = (float) ((p.solo ? 0.0 : (double) dry) + wet * levelSm);
                if (k == 0) wetRing[(size_t) (now & mask)] = (float) (wet * levelSm);
            }
            if (capEnd >= 0 && now >= capEnd) finishCapture();
            for (auto& v : voices) if (v.active) v.advance();
            ++now;
        }
        return found;
    }

    int64_t totalHits() const noexcept { return hits; }

    // per il display (thread della grafica): copia l'ultima istantanea se è nuova rispetto a lastSeq
    bool copySnapshot (Snapshot& dst, uint32_t lastSeq) const
    {
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            const uint32_t s0 = snapSeq.load (std::memory_order_acquire);
            if (s0 == lastSeq || s0 == 0) return false;
            const auto& src = snaps[(size_t) (s0 & 1u)];
            dst.n = src.n; dst.sr = src.sr; dst.preMs = src.preMs; dst.delayMs = src.delayMs; dst.lengthMs = src.lengthMs; dst.bpm = src.bpm;
            dst.in.assign (src.in.begin(), src.in.begin() + src.n);
            dst.wet.assign (src.wet.begin(), src.wet.begin() + src.n);
            dst.seq = s0;
            if (snapSeq.load (std::memory_order_acquire) == s0) return true;   // nessuna scrittura nel frattempo
        }
        return false;
    }
    // ultimo inizio di colpo trovato (in campioni assoluti), per i test
    int64_t lastOnset = -1;

private:
    static double dbToGain (double db) { return std::pow (10.0, db / 20.0); }
    inline float readRing (int k, int64_t idx) const noexcept { return ring[(size_t) k][(size_t) (idx & mask)]; }

    struct Voice
    {
        bool active = false;
        int64_t srcStart = 0, outStart = 0, born = 0;
        int len = 0, pos = 0, attack = 1, release = 1, envTime = 1;
        double cutLo = 400, octaves = 1, kRes = 1.4, gDrive = 1, normDrive = 1;
        bool driven = false;
        double gain = 1.0, rate = 1.0;
        int driveType = 0, filterType = 0, chans = 2, combPos = 0, fadeOut = 480;
        double resAmt = 0.2, combPeriod = 100, combFb = 0.8;
        static constexpr int kCombSize = 4096;   // fino a ~40 ms: basta per la nota più bassa anche a 192 kHz
        std::array<LowCut8, kMaxCh> hp;
        std::array<SvfLP, kMaxCh> lp;
        std::array<std::array<SvfLP, 3>, kMaxCh> fmt;
        std::array<std::array<float, kCombSize>, kMaxCh> combBuf {};
        int64_t tailEnd = 0;

        // pos = campioni dall'inizio del palleggio in uscita (può essere < 0: ancora in attesa)
        // uscita della voce con dissolvenza negli ultimi 10 ms della coda (mai un taglio netto)
        inline double render (const Engine& e, int k) noexcept
        {
            if (pos < 0) return 0.0;
            const double y = renderRaw (e, k);
            const int left = len + tailLen - pos;
            return left < fadeOut ? y * (0.5 - 0.5 * std::cos (kPi * left / fadeOut)) : y;
        }
        inline double renderRaw (const Engine& e, int k) noexcept
        {
            double x = 0.0;
            if (pos < len)
            {
                const double sp = pos * rate;                   // pitch: lettura più veloce o più lenta
                const int64_t i0 = srcStart + (int64_t) sp;
                const double fr = sp - std::floor (sp);
                x = (e.readRing (k, i0) * (1.0 - fr) + e.readRing (k, i0 + 1) * fr) * gain;
                // inviluppo d'ampiezza: attacco a coseno, poi rilascio a coseno sull'ultimo 35%
                double a = 1.0;
                if (pos < attack) a = 0.5 - 0.5 * std::cos (kPi * pos / attack);
                const int rs = len - release;
                if (pos >= rs) a *= 0.5 + 0.5 * std::cos (kPi * (pos - rs) / release);
                x *= a;
                if (driven) x = shape (x, k);
            }
            else if (driven && driveType == 3) x = comb (0.0, k);   // il risuonatore Metal suona fino in fondo
            x = hp[(size_t) k].run (x);
            // filtro che parte chiuso e si apre (curva veloce all'inizio, morbida alla fine)
            const double t = std::min (1.0, (double) pos / envTime);
            const double e2 = 1.0 - (1.0 - t) * (1.0 - t);
            double fc = cutLo * std::exp2 (octaves * e2);
            fc = std::min (fc, e.sr * 0.45);
            const double g = std::tan (kPi * fc / e.sr);
            auto& f = lp[(size_t) k];
            switch (filterType)
            {
                case 1:  f.run (x, g, kRes); return f.lastBp * kRes * 1.4;      // Band Pass
                case 2:  f.run (x, g, kRes); return f.lastHp;                   // High Pass risonante
                case 3:                                                          // Formant: vocale O -> A
                {
                    static constexpr double fO[3] = { 450, 800, 2830 }, fA[3] = { 800, 1150, 2900 }, w[3] = { 1.0, 0.7, 0.35 };
                    const double m = std::min (1.0, octaves * e2 * 0.5), sc = std::clamp (cutLo / 400.0, 0.25, 4.0);
                    const double kq = 0.25 - 0.17 * resAmt;                       // Q 4..12
                    double y = 0;
                    for (int i = 0; i < 3; ++i)
                    {
                        const double ff = std::min ((fO[i] + (fA[i] - fO[i]) * m) * sc, e.sr * 0.45);
                        auto& bf = fmt[(size_t) k][(size_t) i];
                        bf.run (x, std::tan (kPi * ff / e.sr), kq);
                        y += w[i] * bf.lastBp * kq;
                    }
                    return y * 2.0;
                }
                default: return f.run (x, g, kRes);                              // Low Pass
            }
        }

        // tipi di drive: tutti con picco ~1 a pieno drive, così il volume resta comparabile
        inline double shape (double x, int k) noexcept
        {
            const double u = gDrive * x;
            switch (driveType)
            {
                case 1:  return u / std::pow (1.0 + std::pow (std::abs (u), 8.0), 0.125);        // Hard: clip con ginocchio corto
                case 2:  return std::sin (u * kPi * 0.5);                                         // Fold: si ripiega oltre 1
                case 3:  return comb (std::sin (u * kPi * 0.5), k);                               // Metal: piega + risonatore sulla tonalità
                default: return std::tanh (u) * normDrive;                                        // Soft
            }
        }
        // risonatore a pettine accordato su Key: armoniche della nota, suono metallico che resta in tonalità
        inline double comb (double x, int k) noexcept
        {
            auto& b = combBuf[(size_t) k];
            double rp = (double) combPos - combPeriod;
            while (rp < 0) rp += kCombSize;
            const int i0 = (int) rp, i1 = (i0 + 1) & (kCombSize - 1);
            const double fr = rp - i0, d = b[(size_t) i0] * (1.0 - fr) + b[(size_t) i1] * fr;
            const double y = x + combFb * d;
            b[(size_t) combPos] = (float) y;
            if (k == chans - 1) combPos = (combPos + 1) & (kCombSize - 1);
            return std::tanh (y * (1.0 - combFb) * 1.5);
        }
        inline void advance() noexcept
        {
            ++pos;
            if (pos >= len + tailLen) active = false;
        }
        int tailLen = 0;
    };

    void startVoice (int c) noexcept
    {
        // inizio del colpo: negli ultimi 12 ms si guarda l'inviluppo sopra 150 Hz; l'inizio è il primo
        // campione dell'ultima salita oltre il 25% tra il livello di partenza (rumble, coda) e il picco,
        // poi si torna allo zero crossing precedente (max 1.5 ms) così la copia parte pulita
        const int64_t win = (int64_t) (0.012 * sr);
        const int64_t w0 = std::max<int64_t> (0, now - win);
        int64_t jMax = w0;
        double mx = 0;
        for (int64_t j = w0; j <= now; ++j) { const double v = hpRing[(size_t) (j & mask)]; if (v >= mx) { mx = v; jMax = j; } }
        int64_t jMin = jMax;
        double base = mx;
        for (int64_t j = w0; j <= jMax; ++j) { const double v = hpRing[(size_t) (j & mask)]; if (v <= base) { base = v; jMin = j; } }
        // ultima salita prima del picco: si parte dal picco e si torna indietro finché si resta sopra il 25%
        // (così un picco di rumble prima dell'attacco non anticipa l'inizio)
        const double th = base + 0.25 * (mx - base);
        int64_t onset = jMax;
        while (onset > jMin && hpRing[(size_t) ((onset - 1) & mask)] >= th) --onset;
        auto monoAt = [&] (int64_t idx) { double m = 0; for (int k = 0; k < c; ++k) m += readRing (k, idx); return m; };
        const int64_t limit = onset - (int64_t) (0.0015 * sr);
        double prev = monoAt (onset);
        for (int64_t j = onset - 1; j > limit && j >= 0; --j)
        {
            const double cur = monoAt (j);
            if (cur == 0.0 || (cur < 0.0) != (prev < 0.0)) { onset = j + 1; break; }
            prev = cur;
        }
        if (onset < 0) onset = 0;
        lastOnset = onset;
        if (capEnd < 0)   // cattura per il display: dall'inizio del colpo fino a dopo il palleggio
        {
            capStart = onset - (int64_t) (kCapPreMs * 0.001 * sr);
            const double r = 1.0 - 0.6 * std::clamp ((double) p.ball, 0.0, 1.0);
            double span = 0, sp = p.delayMs;
            for (int j = 0; j < std::clamp (p.bounces + 1, 1, 4); ++j) { span += sp; sp *= r; }
            const double winMs = std::clamp (span + p.lengthMs + 80.0, 150.0, kCapMaxMs - kCapPreMs);
            capEnd = std::min<int64_t> (capStart + capMax - 1, onset + (int64_t) (winMs * 0.001 * sr));
            capDelayMs = std::clamp ((double) p.delayMs, kMinDelayMs, kMaxDelayMs);
        }

        spawnBounces (onset, c);
    }

    double rnd() noexcept   // 0..1, deterministico (xorshift)
    {
        rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
        return (double) (rng >> 11) * (1.0 / 9007199254740992.0);
    }

    void spawnBounces (int64_t onset, int c) noexcept
    {
        // macro BOUNCE: 50% neutra; sopra = più rimbalzi, più forte, filtro più aperto; sotto = il contrario
        const double m = std::clamp ((double) p.macro, 0.0, 1.0) - 0.5;
        const int nb = std::clamp (p.bounces + (int) std::lround (m * 4.0), 1, 4);
        const double macroDb = m * 12.0, macroEnv = std::exp2 (m * 2.0);

        const double bpm = std::clamp ((double) p.bpm, 30.0, 400.0), beatMs = 60000.0 / bpm, spb = sr * 60.0 / bpm;
        double ppqOn = 0;
        if (p.ppqValid)
        {
            // sequencer: in che sedicesimo della battuta cade questo kick
            ppqOn = p.ppqAtBlock + (double) (onset - blockStart) / spb;
            const int step = ((int) std::floor (ppqOn * 4.0 + 0.25) % 16 + 16) % 16;
            lastStep = step;
            if (rnd() >= std::clamp ((double) p.steps[(size_t) step], 0.0, 1.0)) return;   // questo kick niente palleggio
        }

        const double delayMs = std::clamp ((double) p.delayMs, kMinDelayMs, kMaxDelayMs);
        const double r = 1.0 - 0.6 * std::clamp ((double) p.ball, 0.0, 1.0);
        double tMs = 0, spacing = delayMs;
        for (int j = 0; j < nb; ++j)
        {
            tMs += spacing;                    // 1° rimbalzo a Delay, poi distanze che si accorciano (Ball)
            spacing *= r;
            double at = tMs;
            if (p.humanizeMs > 0) at += (rnd() * 2.0 - 1.0) * std::min (10.0, (double) p.humanizeMs);
            if (p.ppqValid && p.swing > 0)     // swing: i sedicesimi in levare arrivano un po' dopo
            {
                const double pos16 = (ppqOn + at / beatMs) * 4.0, nearest = std::round (pos16);
                if (((long long) nearest & 1) && std::abs (pos16 - nearest) < 0.25) at += p.swing * (beatMs / 4.0) / 3.0;
            }
            const double relDb = macroDb + j * std::min (0.0, (double) p.decayDb);
            const double pitch = std::clamp ((double) p.pitchSt + j * p.pitchStepSt, -24.0, 24.0);
            if (j < 4) lastBounceMs[(size_t) j] = std::max (kMinDelayMs, at);
            lastBounceCount = j + 1;
            startOne (onset, c, std::max (kMinDelayMs, at), std::pow (10.0, relDb / 20.0), std::pow (0.85, j), std::exp2 (pitch / 12.0), macroEnv);
        }
    }

    void startOne (int64_t onset, int c, double atMs, double gain, double shrink, double rate, double envMul) noexcept
    {
        // voce libera, altrimenti la più vecchia
        Voice* v = nullptr;
        for (auto& vv : voices) if (! vv.active) { v = &vv; break; }
        if (v == nullptr) { v = &voices[0]; for (auto& vv : voices) if (vv.born < v->born) v = &vv; }

        int64_t outStart = onset + (int64_t) std::llround (atMs * 0.001 * sr);
        if (outStart <= now) outStart = now + 1;   // non si può suonare nel passato

        int len = std::max (8, (int) std::llround (std::clamp ((double) p.lengthMs, 5.0, kMaxLengthMs) * shrink * 0.001 * sr));
        if (rate > 1.0)   // pitch in su: la copia legge più in fretta, non deve superare l'audio già arrivato
            len = std::max (8, std::min (len, (int) ((double) (outStart - onset - 2) / (rate - 1.0))));
        if (outStart - onset + (int64_t) (len * rate) > (int64_t) ringSize - 16) return;   // troppo lontano per il buffer

        v->active = true;
        v->born = now;
        v->srcStart = onset;
        v->outStart = outStart;
        v->gain = gain;
        v->rate = rate;
        v->len = len;
        v->attack = std::max (1, (int) (0.0005 * sr));
        v->release = std::max (1, (int) (v->len * 0.35));
        v->tailLen = tailSamples;
        v->envTime = std::max (1, (int) (std::max (1.0f, p.envTimeMs) * shrink * 0.001 * sr));
        v->cutLo = std::clamp ((double) p.cutoffHz * shrink, 40.0, 18000.0);   // i rimbalzi dopo sono più chiusi
        v->octaves = std::clamp ((double) p.envAmount * envMul, 0.0, 1.0) * 8.0;
        v->kRes = 2.0 - 1.9 * std::clamp ((double) p.resonance, 0.0, 1.0);   // k = 1/Q: 2 (Q 0.5) .. 0.1 (Q 10)
        v->driven = p.driven;
        v->driveType = std::clamp (p.driveType, 0, 3);
        v->filterType = std::clamp (p.filterType, 0, 3);
        v->chans = c;
        v->resAmt = std::clamp ((double) p.resonance, 0.0, 1.0);
        v->combPeriod = std::clamp (sr / std::clamp ((double) p.keyHz, 40.0, 2000.0), 2.0, (double) Voice::kCombSize - 2);
        v->combFb = 0.6 + 0.3 * std::clamp ((double) p.driveDb / 36.0, 0.0, 1.0);   // più drive = più risonanza metallica
        v->fadeOut = std::max (1, (int) (0.01 * sr));
        if (v->driven && v->driveType == 3)   // il Metal risuona: coda finché il pettine scende di ~60 dB (max 400 ms)
        {
            const double periods = std::log (0.001) / std::log (v->combFb);
            v->tailLen = std::max (tailSamples, (int) std::min (0.4 * sr, periods * v->combPeriod));
        }
        v->combPos = 0;
        v->gDrive = dbToGain (std::clamp ((double) p.driveDb, 0.0, 36.0));
        v->normDrive = 1.0 / std::tanh (v->gDrive);
        for (int k = 0; k < kMaxCh; ++k)
        {
            v->hp[(size_t) k].set (sr, std::clamp ((double) p.lowCutHz, 100.0, 500.0));
            v->hp[(size_t) k].reset();
            v->lp[(size_t) k].reset();
            for (auto& f : v->fmt[(size_t) k]) f.reset();
            v->combBuf[(size_t) k].fill (0.0f);
        }
        // pos = now - outStart (negativo: la voce aspetta il suo momento); render al campione t usa t - outStart
        v->pos = (int) (now - outStart);
    }

    void finishCapture() noexcept
    {
        const uint32_t next = snapSeq.load (std::memory_order_relaxed) + 1;
        auto& b = snaps[(size_t) (next & 1u)];
        const int n = (int) std::min<int64_t> (capMax, capEnd - capStart + 1);
        for (int j = 0; j < n; ++j)
        {
            const int64_t idx = capStart + j;
            b.in[(size_t) j]  = idx >= 0 ? ring[0][(size_t) (idx & mask)] : 0.0f;
            b.wet[(size_t) j] = idx >= 0 ? wetRing[(size_t) (idx & mask)] : 0.0f;
        }
        b.n = n; b.sr = sr; b.preMs = kCapPreMs; b.delayMs = capDelayMs; b.lengthMs = p.lengthMs; b.bpm = p.bpm;
        snapSeq.store (next, std::memory_order_release);
        capEnd = -1;
    }

    static constexpr double kCapPreMs = 5.0, kCapMaxMs = 750.0;
    std::vector<float> wetRing;
    std::array<Snapshot, 2> snaps;
    std::atomic<uint32_t> snapSeq { 0 };
    int64_t capStart = 0, capEnd = -1;
    int capMax = 0;
    double capDelayMs = 0;

    Params p;
    uint64_t rng = 0x9E3779B97F4A7C15ull;
    int64_t blockStart = 0;
public:
    std::atomic<int> lastStep { -1 };   // sedicesimo dell'ultimo kick (test e sequencer nel display)
    std::array<double, 4> lastBounceMs {};   // per i test e il display: dove sono stati messi i rimbalzi
    int lastBounceCount = 0;
private:
    double sr = 44100.0;
    int nch = 2, ringSize = 0, mask = 0, tailSamples = 0;
    std::array<std::vector<float>, kMaxCh> ring;
    std::vector<float> hpRing;
    std::array<Voice, kVoices> voices;
    HitDetector det;
    int64_t now = 0, hits = 0;
    int pending = -1, confirmSamples = 192;
    double pendingMax = 0, hitRef = 0, hitRefDecay = 0.99999;
    double levelSm = 0.5, levelCoef = 0.999;
};
} // namespace bounce
