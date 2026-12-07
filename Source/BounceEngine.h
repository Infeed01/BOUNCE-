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
#include <mutex>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include "FoldShaper.h"
#include "Oversampler.h"
#include "BounceFx.h"

namespace bounce
{
constexpr double kPi = 3.14159265358979323846;

struct Params
{
    float delayMs     = 45.0f;    // distanza del rimbalzo dall'inizio del kick
    float lengthMs    = 40.0f;    // durata della copia del punch
    float lowCutHz    = 150.0f;   // sotto questa frequenza il palleggio non ha niente (fase protetta)
    float cutoffHz    = 400.0f;   // passa basso: punto di partenza (chiuso)
    float envAmount   = 0.18f;    // 0..1 -> apertura 0..8 ottave
    float envTimeMs   = 40.0f;    // tempo in cui il filtro si apre
    float resonance   = 0.2f;     // 0..1
    bool  driven      = false;    // Source: false = Clean, true = Driven
    int   driveType   = 0;        // 0 Soft, 1 Hard, 2 Fold, 3 Metal (Key), 4 Tri Fold, 5 Laser, 6 Diode, 7 Rectify, 8 Fuzz, 9 Crush, 10 Ring Metal, 11 Metal Lock
    float character   = 0.3f;     // colore del modello di distorsione (come Character in FORGE KICK)
    float driveDb     = 12.0f;    // 0..36 dB, usato solo se driven
    float keyHz       = 174.61f;  // tonalità per il Metal (default F)
    int   filterType  = 0;        // 0 Low Pass, 1 Band Pass, 2 High Pass, 3 Formant
    bool  slope24     = true;     // 24 dB/ott (due stadi) invece di 12
    bool  envFollow   = true;     // Follow: si apre sull'attacco e richiude col decadimento; false = Open (rampa che apre)
    float variation   = 0.3f;     // micro-variazioni per colpo (pitch, livello, cutoff)
    float ampDecay    = 1.5f;     // forma dell'inviluppo d'ampiezza: 0 = piatto (taglio come una clip), più alto = decade prima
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
    std::array<int, 16> types { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };       // cosa fa il kick su quel sedicesimo (StepType)
    int   fillEvery   = 0;        // 0 = niente fill; N = l'ultimo quarto di ogni N battute usa fillType su tutti i passi
    int   fillType    = 5;        // StepType del fill
    double barLenQ    = 4.0;      // lunghezza della battuta in quarti (dal tempo in chiave)
    FxParams fx;                  // pagina FX: effetti sul solo palleggio
    bool  ppqValid    = false;    // trasporto attivo: posizione in battuta nota
    double ppqAtBlock = 0.0;      // posizione (in quarti) del primo campione del blocco
    double ppqBarStart = 0.0;     // inizio dell'ultima battuta (in quarti), dall'host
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
        ic1 = sat (2.0 * v1 - ic1); ic2 = sat (2.0 * v2 - ic2);   // stati che saturano dolcemente: filtro "analogico"
        lastBp = v1; lastHp = x - k * v1 - v2;
        return v2;
    }
    double lastBp = 0, lastHp = 0;   // uscite passa banda e passa alto dell'ultimo campione
    static inline double sat (double z) noexcept   // lineare sotto ~0.5, morbido sopra (tanh razionale)
    {
        const double a = std::clamp (z * 0.5, -3.0, 3.0);
        return 2.0 * a * (27.0 + a * a) / (27.0 + 9.0 * a * a);
    }
};

// passa alto Linkwitz-Riley 8° ordine (48 dB/ott): due Butterworth di 4° in serie (Q 0.54 e 1.31).
// Molta meno risonanza del Butterworth di 8° (Q 2.56): niente rimbombo al taglio, ma il sub resta fuori.
struct LowCutLR4
{
    Biquad a, b, c, d;
    void set (double sr, double fc)
    {
        a.setHP (sr, fc, 0.54119610); b.setHP (sr, fc, 1.30656296);
        c.setHP (sr, fc, 0.54119610); d.setHP (sr, fc, 1.30656296);
    }
    void reset() noexcept { a.reset(); b.reset(); c.reset(); d.reset(); }
    inline double run (double x) noexcept { return d.run (c.run (b.run (a.run (x)))); }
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
// tipi di passo del sequencer
enum StepType { stepOff = 0, stepBounce, stepDouble, stepOctave, stepGhost, stepRoll, kNumStepTypes };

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
    static constexpr int kMaxCh = 2, kVoices = 32, kMaxVoicesUsed = 24, kMaxSounding = 8;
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
        for (auto& v : voices) for (auto& b : v.combBuf) b.assign ((size_t) std::max (64, (int) (sr / 20.0) + 4), 0.0f);
        {
            // la UI può leggere le istantanee mentre l'host richiama prepare: si riallocano sotto lock
            std::lock_guard<std::mutex> lk (snapMutex);
            for (auto& b : snaps) { b.in.assign ((size_t) capMax, 0.0f); b.wet.assign ((size_t) capMax, 0.0f); b.sr = sr; b.n = 0; }
            snapSeq.store (0);
        }
        mask = ringSize - 1;
        det.prepare (sr);
        det.setSensitivity (p.sensitivity);
        tailSamples = (int) (0.03 * sr);
        confirmSamples = (int) (0.004 * sr);
        hitRefDecay = std::exp (-1.0 / (sr * 3.0));   // il riferimento dei kick scende in ~3 s
        levelSm = dbToGain (p.levelDb);
        levelCoef = std::exp (-1.0 / (sr * 0.02));
        soloCoef = std::exp (-1.0 / (sr * 0.005));
        soloSm = p.solo ? 1.0 : 0.0;
        fx.prepare (sr);
        fx.set (p.fx, p.bpm, p.delayMs);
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
        fx.reset();
    }

    void setParams (const Params& np)
    {
        if (np.sensitivity != p.sensitivity) det.setSensitivity (np.sensitivity);
        p = np;
        fx.set (p.fx, p.bpm, p.delayMs);
    }

    // canali processati sul posto; ritorna quanti colpi ha riconosciuto in questo blocco
    int process (float* const* ch, int numCh, int n) noexcept
    {
        const int c = std::min (numCh, nch);
        if (c <= 0 || n <= 0) return 0;
        blockStart = now;
        const double levelTarget = dbToGain (p.levelDb);
        int found = 0;
        for (int i = 0; i < n; ++i)
        {
            // 1) scrivi l'ingresso nel buffer circolare e cerca il colpo
            double mono = 0, peak = 0;
            for (int k = 0; k < c; ++k)
            {
                float x = ch[k][i];
                if (! std::isfinite (x)) x = 0.0f;   // un NaN/Inf in ingresso non deve bloccare il rilevatore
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
                        fx.onKick (lastOnset);
                    }
                    else det.since = det.refractory + 1;   // falso allarme: pronto per il prossimo
                }
            }
            hitRef *= hitRefDecay;

            // 2) somma le voci
            levelSm = levelTarget + levelCoef * (levelSm - levelTarget);
            soloSm = (p.solo ? 1.0 : 0.0) + soloCoef * (soloSm - (p.solo ? 1.0 : 0.0));   // niente click quando si accende Solo
            double wet[kMaxCh] = { 0, 0 };
            for (int k = 0; k < c; ++k)
            {
                for (auto& v : voices) if (v.active) wet[k] += v.render (*this, k);
                wet[k] *= levelSm;
            }
            wetRing[(size_t) (now & mask)] = (float) wet[0];   // il display mostra il palleggio senza effetti
            if (fx.active()) fx.process (wet, c, now);
            for (int k = 0; k < c; ++k)
                ch[k][i] = (float) ((double) ch[k][i] * (1.0 - soloSm) + wet[k]);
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
        std::lock_guard<std::mutex> lk (snapMutex);   // mai preso dal thread audio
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
        int len = 0, pos = 0, attack = 1, envTime = 1, envAtk = 1, tailLen = 0, fadeOut = 480;
        double cutLo = 400, octaves = 1, kRes = 1.4, resComp = 1, gDrive = 1, character = 0.3, osFs = 192000;
        bool driven = false, slope24 = true, envFollow = true, normDone = false, dying = false;
        double gain = 1.0, rate = 1.0, peakIn = 1.0, decayK = 1.5;
        int driveType = 0, filterType = 0, chans = 2, combPos = 0;
        double resAmt = 0.2, combPeriod = 100, combFb = 0.8, gCache = 0, mCache = 0;
        std::array<LowCutLR4, kMaxCh> hp, preHp;
        std::array<std::array<SvfLP, 2>, kMaxCh> lp;
        std::array<std::array<SvfLP, 3>, kMaxCh> fmt;
        std::array<Oversampler4x, kMaxCh> os;
        std::array<fold::State, kMaxCh> fst;
        std::array<std::vector<float>, kMaxCh> combBuf;   // allocati in prepare (fino a 50 ms)
        float damp[kMaxCh] {};

        // Hermite a 4 punti: pitch pulito anche con Pitch / Pitch Step
        static inline double hermite (const Engine& e, int k, int64_t i, double t) noexcept
        {
            const double xm1 = e.readRing (k, i - 1), x0 = e.readRing (k, i), x1 = e.readRing (k, i + 1), x2 = e.readRing (k, i + 2);
            const double c1 = 0.5 * (x1 - xm1), c2 = xm1 - 2.5 * x0 + 2.0 * x1 - 0.5 * x2, c3 = 0.5 * (x2 - xm1) + 1.5 * (x0 - x1);
            return ((c3 * t + c2) * t + c1) * t + x0;
        }

        // uscita con dissolvenza negli ultimi 10 ms della coda (mai un taglio netto)
        inline double render (const Engine& e, int k) noexcept
        {
            if (pos < 0) return 0.0;
            double y = renderRaw (e, k);
            const int left = len + tailLen - pos;
            if (left < fadeOut) y *= 0.5 - 0.5 * std::cos (kPi * left / fadeOut);
            return y;
        }

        inline double ampEnv() const noexcept
        {
            // pre-roll: dissolvenza PRIMA dell'inizio del colpo, così il transiente passa a guadagno pieno;
            // poi decadimento esponenziale naturale e chiusura morbida nell'ultimo 15%
            if (pos < attack) return 0.5 - 0.5 * std::cos (kPi * pos / attack);
            const double t = (double) (pos - attack) / std::max (1, len - attack);
            double a = std::exp (-decayK * t);
            if (t > 0.85) a *= 0.5 + 0.5 * std::cos (kPi * (t - 0.85) / 0.15);
            return a;
        }

        inline double renderRaw (const Engine& e, int k) noexcept
        {
            if (driven && ! normDone) normalise (e);
            double x = 0.0;
            if (pos < len)
            {
                const double sp = pos * rate;
                const double fl = std::floor (sp);
                x = hermite (e, k, srcStart + (int64_t) fl, sp - fl);
            }
            if (driven)
            {
                // drive: sub tolto prima (niente intermodulazione), ingresso normalizzato sul picco del punch,
                // modelli di FORGE KICK a 4x, poi inviluppo DOPO la distorsione e livello che segue il kick
                const double pre = pos < attack ? (0.5 - 0.5 * std::cos (kPi * pos / attack)) : (pos < len ? 1.0 : 0.0);
                double u = preHp[(size_t) k].run (x * pre) / peakIn;
                auto& st = fst[(size_t) k];
                const int model = foldModel();
                const float c = (float) character, fs = (float) osFs;
                const double gd = gDrive;
                u = os[(size_t) k].process (u, [&] (double v) { return (double) fold::process (model, (float) (v * gd), c, st, fs); });
                if (driveType == 3) u = comb (u, k);
                x = u * peakIn * (pos < len ? ampEnv() : (driveType == 3 ? 1.0 : 0.0)) * gain;
            }
            else x *= (pos < len ? ampEnv() : 0.0) * gain;

            // il Low Cut è l'ULTIMO stadio (dopo il filtro che satura): qualunque prodotto basso generato
            // da drive o saturazione viene tolto, così il sub del kick resta intatto
            return hp[(size_t) k].run (filterStage (e, k, x));
        }

        inline double filterStage (const Engine& e, int k, double x) noexcept
        {
            // cutoff calcolato una volta per campione (canale 0), riusato dagli altri canali
            if (k == 0)
            {
                const double tt = (double) pos;
                double e2;
                if (envFollow) e2 = tt < envAtk ? tt / envAtk : std::exp (-(tt - envAtk) / envTime);   // si apre sull'attacco, poi richiude
                else { const double r = std::min (1.0, tt / envTime); e2 = 1.0 - (1.0 - r) * (1.0 - r); }  // Open: rampa che apre
                mCache = e2;
                const double fc = std::min (cutLo * std::exp2 (octaves * e2), e.sr * 0.45);
                gCache = std::tan (kPi * fc / e.sr);
            }
            const double g = gCache, e2 = mCache;
            auto& f = lp[(size_t) k];
            const double k1 = slope24 ? 1.4142 : kRes;   // in 24 dB il primo stadio è piatto, la risonanza sta nel secondo
            switch (filterType)
            {
                case 1:  { f[0].run (x, g, k1); double y = f[0].lastBp * k1; if (slope24) { f[1].run (y, g, kRes); y = f[1].lastBp * kRes; } return y * 1.4; }
                case 2:  { f[0].run (x, g, k1); double y = f[0].lastHp;      if (slope24) { f[1].run (y, g, kRes); y = f[1].lastHp; }        return y * resComp; }
                case 3:
                {
                    static constexpr double fO[3] = { 450, 800, 2830 }, fA[3] = { 800, 1150, 2900 }, w[3] = { 1.0, 0.7, 0.35 };
                    const double m = std::min (1.0, octaves * e2 * 0.25), sc = std::clamp (cutLo / 400.0, 0.25, 4.0);
                    const double kq = 0.25 - 0.17 * resAmt;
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
                default: { double y = f[0].run (x, g, k1); if (slope24) y = f[1].run (y, g, kRes); return y * resComp; }
            }
        }

        int foldModel() const noexcept
        {
            static constexpr int map[12] = { fold::SoftClip, fold::HardClip, fold::SineFold, fold::SineFold, fold::TriFold, fold::Laser,
                                             fold::Diode, fold::Rectify, fold::Fuzz, fold::Crush, fold::Metal, fold::MetalLock };
            return map[std::clamp (driveType, 0, 11)];
        }

        // picco del punch disponibile (per normalizzare il drive): calcolato al primo campione
        void normalise (const Engine& e) noexcept
        {
            normDone = true;
            double pk = 1e-4;
            const int64_t end = std::min<int64_t> (e.now, srcStart + (int64_t) (len * rate));
            for (int64_t i = srcStart; i < end; ++i)
                for (int k = 0; k < chans; ++k) pk = std::max (pk, (double) std::abs (e.readRing (k, i)));
            peakIn = pk;
        }

        // Metal (Key): pettine accordato con smorzamento degli alti nel ciclo: suono metallico in tonalità
        inline double comb (double x, int k) noexcept
        {
            auto& b = combBuf[(size_t) k];
            const int size = (int) b.size();
            double rp = (double) combPos - combPeriod;
            while (rp < 0) rp += size;
            const int i0 = (int) rp, i1 = (i0 + 1) % size;
            const double fr = rp - i0, d = b[(size_t) i0] * (1.0 - fr) + b[(size_t) i1] * fr;
            damp[k] += 0.6f * (float) (d - damp[k]);   // un polo: gli alti si spengono prima, come una barra vera
            const double y = x + combFb * damp[k];
            b[(size_t) combPos] = (float) y;
            if (k == chans - 1) combPos = (combPos + 1) % size;
            return std::tanh (y * (1.0 - combFb) * 1.5);
        }
        inline void advance() noexcept
        {
            ++pos;
            if (pos >= len + tailLen) active = false;
        }
        // sfuma e libera la voce in "samples" campioni (usato quando ci sono troppe voci)
        void fadeAway (int samples) noexcept
        {
            dying = true;
            if (pos < 0) { active = false; return; }   // non ha ancora suonato: si libera subito
            const int end = pos + samples;
            if (end < len + tailLen) { tailLen = end - len; fadeOut = std::min (fadeOut, samples); }
        }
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
            // fine cattura subito dopo il palleggio: lo schermo si aggiorna quasi in tempo reale
            const double winMs = std::clamp (span + p.lengthMs + 20.0, 120.0, kCapMaxMs - kCapPreMs);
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
        int type = stepBounce;
        if (p.ppqValid)
        {
            // sequencer: in che sedicesimo della battuta cade questo kick, e cosa deve fare
            ppqOn = p.ppqAtBlock + (double) (onset - blockStart) / spb;
            // il kick può cadere già nella battuta dopo quella che l'host ha dato a inizio blocco
            const double barLen = std::max (1.0, p.barLenQ), bar16 = barLen * 4.0;
            double pos16 = (ppqOn - p.ppqBarStart) * 4.0 + 0.25;
            const double barOff = std::floor (pos16 / bar16);
            pos16 -= barOff * bar16;
            const int step = ((int) std::floor (pos16) % 16 + 16) % 16;
            lastStep = step;
            type = std::clamp (p.types[(size_t) step], 0, kNumStepTypes - 1);
            lastFill = false;
            double chance = std::clamp ((double) p.steps[(size_t) step], 0.0, 1.0);
            if (p.fillEvery > 0 && pos16 >= bar16 - 4.0)   // ultimo quarto della battuta
            {
                const long long bar = (long long) std::floor ((p.ppqBarStart + 0.01) / barLen + barOff);
                if (((bar % p.fillEvery) + p.fillEvery) % p.fillEvery == p.fillEvery - 1)
                {
                    type = std::clamp (p.fillType, 1, kNumStepTypes - 1);
                    chance = 1.0;
                    lastFill = true;
                }
            }
            if (type == stepOff || rnd() >= chance) return;   // questo kick niente palleggio
        }

        const double delayMs = std::clamp ((double) p.delayMs, kMinDelayMs, kMaxDelayMs);
        double r = 1.0 - 0.6 * std::clamp ((double) p.ball, 0.0, 1.0);
        // il tipo di passo cambia il palleggio di questo kick
        double typeDb = 0, typePitch = 0, typeEnv = 1, typeCut = 1, typeLen = 1, typeDecay = 0;
        int nbT = nb;
        double tMs = 0, spacing = delayMs;
        switch (type)
        {
            case stepDouble:   // un colpo in più a metà strada: "ta-ta"
                startOne (onset, c, std::max (kMinDelayMs, delayMs * 0.5 + jitterMs (beatMs, ppqOn, delayMs * 0.5)),
                          std::pow (10.0, (macroDb - 5.0) / 20.0), 0.8, std::exp2 (std::clamp ((double) p.pitchSt, -24.0, 24.0) / 12.0), macroEnv, 1.0);
                break;
            case stepOctave: typePitch = -12; break;
            case stepGhost:  typeDb = -11; typeEnv = 0.6; typeCut = 0.75; typeLen = 0.6; break;
            case stepRoll:   nbT = 4; spacing = delayMs * 0.5; r = 1.0; typeDecay = -3; typeLen = 0.7; break;
            default: break;
        }
        for (int j = 0; j < nbT; ++j)
        {
            tMs += spacing;                    // 1° rimbalzo a Delay, poi distanze che si accorciano (Ball)
            spacing *= r;
            const double at = tMs + jitterMs (beatMs, ppqOn, tMs);
            const double relDb = macroDb + typeDb + j * (std::min (0.0, (double) p.decayDb) + typeDecay);
            const double pitch = std::clamp ((double) p.pitchSt + typePitch + j * p.pitchStepSt, -24.0, 24.0);
            if (j < 4) lastBounceMs[(size_t) j] = std::max (kMinDelayMs, at);
            lastBounceCount = j + 1;
            const double var = std::clamp ((double) p.variation, 0.0, 1.0);   // micro-variazioni: mai due colpi identici
            const double vCents = (rnd() * 2.0 - 1.0) * 8.0 * var, vDb = (rnd() * 2.0 - 1.0) * 0.8 * var, vCut = 1.0 + (rnd() * 2.0 - 1.0) * 0.05 * var;
            startOne (onset, c, std::max (kMinDelayMs, at), std::pow (10.0, (relDb + vDb) / 20.0), std::pow (0.85, j) * typeLen,
                      std::exp2 ((pitch + vCents * 0.01) / 12.0), macroEnv * typeEnv, vCut * typeCut);
        }
    }

    // humanize e swing applicati a un colpo che cade tMs dopo il kick
    double jitterMs (double beatMs, double ppqOn, double tMs) noexcept
    {
        double d = 0;
        if (p.humanizeMs > 0) d += (rnd() * 2.0 - 1.0) * std::min (10.0, (double) p.humanizeMs);
        if (p.ppqValid && p.swing > 0)     // swing: i sedicesimi in levare arrivano un po' dopo
        {
            const double pos16 = (ppqOn + (tMs + d) / beatMs) * 4.0, nearest = std::round (pos16);
            if (((long long) nearest & 1) && std::abs (pos16 - nearest) < 0.25) d += p.swing * (beatMs / 4.0) / 3.0;
        }
        return d;
    }

    // voce per un nuovo rimbalzo. Tetto: max 24 voci in totale e 8 che suonano insieme (CPU limitata
    // anche con rullate, 4 rimbalzi e drive). Oltre il tetto la voce più vecchia sfuma in 3 ms (niente click)
    // e intanto si usa uno slot libero; solo se non c'è proprio niente si riusa la più vecchia.
    Voice* allocVoice() noexcept
    {
        int total = 0, sounding = 0;
        Voice* oldest = nullptr; Voice* oldestSounding = nullptr;
        for (auto& vv : voices)
            if (vv.active && ! vv.dying)
            {
                ++total;
                if (oldest == nullptr || vv.born < oldest->born) oldest = &vv;
                if (vv.pos >= 0) { ++sounding; if (oldestSounding == nullptr || vv.born < oldestSounding->born) oldestSounding = &vv; }
            }
        const int fade = std::max (8, (int) (0.003 * sr));
        if (sounding >= kMaxSounding && oldestSounding != nullptr) oldestSounding->fadeAway (fade);
        else if (total >= kMaxVoicesUsed && oldest != nullptr) oldest->fadeAway (fade);
        for (auto& vv : voices) if (! vv.active) return &vv;
        Voice* v = &voices[0];
        for (auto& vv : voices) if (vv.born < v->born) v = &vv;
        return v;
    }

    void startOne (int64_t onset, int c, double atMs, double gain, double shrink, double rate, double envMul, double cutMul) noexcept
    {
        Voice* v = allocVoice();

        // pre-roll di 1.5 ms prima del colpo (la dissolvenza sta lì, non sul transiente) e, col drive,
        // compensazione della latenza dell'oversampling: il transiente esce comunque esattamente al Delay
        const bool drv = p.driven;
        const int preroll = std::max (2, (int) (0.0015 * sr));
        const int osLat = drv ? (int) std::lround (Oversampler4x::kLatencyBase) : 0;
        int64_t outStart = onset + (int64_t) std::llround (atMs * 0.001 * sr) - preroll - osLat;
        const int64_t srcStart = onset - (int64_t) std::llround (preroll * rate);
        if (outStart <= now) outStart = now + 1;   // non si può suonare nel passato

        int len = preroll + std::max (8, (int) std::llround (std::clamp ((double) p.lengthMs, 5.0, kMaxLengthMs) * shrink * 0.001 * sr));
        if (rate > 1.0)   // pitch in su: la copia legge più in fretta, non deve superare l'audio già arrivato
        {
            // confronto in double: con rate appena sopra 1 il quoziente supera INT_MAX (cast indefinito su x86)
            const double maxLen = (double) (outStart - srcStart - 4) / (rate - 1.0);
            if (maxLen < (double) len) len = std::max (preroll + 8, (int) maxLen);
        }
        if (outStart - srcStart + (int64_t) len > (int64_t) ringSize - 16) return;   // troppo lontano per il buffer

        v->active = true;
        v->dying = false;
        v->born = now;
        v->srcStart = srcStart;
        v->outStart = outStart;
        v->gain = gain;
        v->rate = rate;
        v->len = len;
        v->attack = preroll;
        v->decayK = std::clamp ((double) p.ampDecay, 0.0, 8.0);
        v->normDone = false;
        v->peakIn = 1.0;
        v->tailLen = tailSamples;
        v->envTime = std::max (1, (int) (std::max (1.0f, p.envTimeMs) * shrink * 0.001 * sr));
        v->envAtk = preroll + std::max (1, (int) (0.002 * sr));   // il filtro si apre in 2 ms, sul transiente
        v->envFollow = p.envFollow;
        v->slope24 = p.slope24;
        v->cutLo = std::clamp ((double) p.cutoffHz * shrink * cutMul, 40.0, 18000.0);   // i rimbalzi dopo sono più chiusi
        // escursione: 18% = ~3 ottave, 100% = 10 ottave
        v->octaves = 10.0 * std::pow (std::clamp ((double) p.envAmount * envMul, 0.0, 1.0), 0.7);
        v->kRes = 2.0 - 1.9 * std::clamp ((double) p.resonance, 0.0, 1.0);   // k = 1/Q: 2 (Q 0.5) .. 0.1 (Q 10)
        v->resComp = std::min (1.0, std::sqrt (v->kRes / 1.4142));             // la risonanza non fa saltare il volume
        v->driven = drv;
        v->character = std::clamp ((double) p.character, 0.0, 1.0);
        v->osFs = sr * 4.0;
        v->driveType = std::clamp (p.driveType, 0, 11);
        v->filterType = std::clamp (p.filterType, 0, 3);
        v->chans = c;
        v->resAmt = std::clamp ((double) p.resonance, 0.0, 1.0);
        // -0.67 campioni: il ritardo di fase dello smorzamento nel ciclo, così la nota resta intonata
        v->combPeriod = std::clamp (sr / std::clamp ((double) p.keyHz, 40.0, 2000.0) - 0.67, 2.0, (double) v->combBuf[0].size() - 2);
        v->combFb = 0.6 + 0.3 * std::clamp ((double) p.driveDb / 36.0, 0.0, 1.0);   // più drive = più risonanza metallica
        v->fadeOut = std::max (1, (int) (0.01 * sr));
        if (v->driven && v->driveType == 3)   // il Metal risuona: coda finché il pettine scende di ~60 dB (max 400 ms)
        {
            const double periods = std::log (0.001) / std::log (v->combFb);
            v->tailLen = std::max (tailSamples, (int) std::min (0.4 * sr, periods * v->combPeriod));
        }
        v->combPos = 0;
        v->gDrive = dbToGain (std::clamp ((double) p.driveDb, 0.0, 36.0));
        const double lc = std::clamp ((double) p.lowCutHz, 120.0, 500.0);
        for (int k = 0; k < kMaxCh; ++k)
        {
            v->hp[(size_t) k].set (sr, lc);
            v->hp[(size_t) k].reset();
            v->preHp[(size_t) k].set (sr, lc * 0.6);
            v->preHp[(size_t) k].reset();
            for (auto& f : v->lp[(size_t) k]) f.reset();
            for (auto& f : v->fmt[(size_t) k]) f.reset();
            std::fill (v->combBuf[(size_t) k].begin(), v->combBuf[(size_t) k].end(), 0.0f);
            v->os[(size_t) k].reset();
            v->fst[(size_t) k] = fold::State();
            v->fst[(size_t) k].lockWant = (float) (std::clamp ((double) p.keyHz, 40.0, 2000.0) * 2.0);   // Metal Lock un'ottava sopra la Key
            v->damp[k] = 0.0f;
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
    FxChain fx;
    std::array<Snapshot, 2> snaps;
    std::atomic<uint32_t> snapSeq { 0 };
    mutable std::mutex snapMutex;
    int64_t capStart = 0, capEnd = -1;
    int capMax = 0;
    double capDelayMs = 0;

    Params p;
    uint64_t rng = 0x9E3779B97F4A7C15ull;
    int64_t blockStart = 0;
public:
    std::atomic<int> lastStep { -1 };
    bool lastFill = false;   // test: l'ultimo kick ha usato il fill   // sedicesimo dell'ultimo kick (test e sequencer nel display)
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
    double levelSm = 0.5, levelCoef = 0.999, soloSm = 0.0, soloCoef = 0.999;
};
} // namespace bounce
