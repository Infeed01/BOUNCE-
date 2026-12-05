#pragma once
// Oversampling 4x per la distorsione del palleggio: due stadi halfband FIR (63 tap, finestra di Kaiser),
// in forma polifase: in salita metà dei campioni sono zeri e in discesa metà delle uscite si scartano,
// quindi ogni stadio fa solo i 32 prodotti che servono (circa un terzo del calcolo diretto).
// Solo sul ramo del palleggio: il dry non passa di qui, la latenza zero del kick resta.
// La latenza interna (kLatencyBase campioni) la compensa il motore anticipando il palleggio.
#include <array>
#include <cmath>

namespace bounce
{
struct HalfbandCoeffs
{
    static constexpr int N = 63, C = N / 2, T = 32;   // T tap pari (i = 0, 2, ..., 62), il centro (i = 31) vale 0.5
    std::array<double, T> even {};
    HalfbandCoeffs()
    {
        auto bessel0 = [] (double x) { double s = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
        const double beta = 9.0, pi = 3.14159265358979323846;
        for (int j = 0; j < T; ++j)
        {
            const int i = 2 * j, m = i - C;   // m dispari
            double h = std::sin (pi * m / 2.0) / (pi * m);
            const double r = (double) m / C;
            h *= bessel0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / bessel0 (beta);
            even[(size_t) j] = h;
        }
    }
    static const HalfbandCoeffs& get() { static const HalfbandCoeffs c; return c; }   // condivisi da tutte le voci
};

// x2 in salita: per ogni ingresso due uscite (pari = filtro dei tap pari, dispari = ingresso ritardato)
class Up2
{
public:
    void reset() noexcept { buf.fill (0.0); pos = 0; }
    inline void process (double x, double& y0, double& y1) noexcept
    {
        pos = (pos + 1) & 31;
        buf[(size_t) pos] = x;
        const auto& h = HalfbandCoeffs::get().even;
        double acc = 0;
        for (int j = 0; j < 32; ++j) acc += h[(size_t) j] * buf[(size_t) ((pos - j) & 31)];
        y0 = 2.0 * acc;                              // (zero-stuffing x2 compensato)
        y1 = buf[(size_t) ((pos - 15) & 31)];        // 2 * 0.5 * x[n - 15]
    }
private:
    std::array<double, 32> buf {};
    int pos = 0;
};

// /2 in discesa: due ingressi, un'uscita
class Down2
{
public:
    void reset() noexcept { ev.fill (0.0); od.fill (0.0); pos = 0; }
    inline double process (double a, double b) noexcept   // a = campione pari, b = dispari
    {
        pos = (pos + 1) & 31;
        ev[(size_t) pos] = a;
        od[(size_t) pos] = b;
        const auto& h = HalfbandCoeffs::get().even;
        double acc = 0;
        for (int j = 0; j < 32; ++j) acc += h[(size_t) j] * od[(size_t) ((pos - j) & 31)];   // tap pari sui campioni dispari
        return acc + 0.5 * ev[(size_t) ((pos - 15) & 31)];                                   // centro sul pari di 15 campioni fa
    }
private:
    std::array<double, 32> ev {}, od {};
    int pos = 0;
};

// 4x: su (2 stadi) -> funzione al 4x -> giù (2 stadi)
class Oversampler4x
{
public:
    // latenza totale alla frequenza base: 15.5 + 7.75 + 7.75 + 15.5
    static constexpr double kLatencyBase = 46.5;

    void reset() noexcept { u1.reset(); u2.reset(); d1.reset(); d2.reset(); }

    template <typename Fn>
    inline double process (double x, Fn&& fn) noexcept
    {
        double a0, a1, v0, v1, v2, v3;
        u1.process (x, a0, a1);                   // 2x
        u2.process (a0, v0, v1);                  // 4x
        u2.process (a1, v2, v3);
        v0 = fn (v0); v1 = fn (v1); v2 = fn (v2); v3 = fn (v3);
        const double b0 = d2.process (v0, v1);    // giù a 2x
        const double b1 = d2.process (v2, v3);
        return d1.process (b0, b1);               // giù a 1x
    }

private:
    Up2 u1, u2;
    Down2 d1, d2;
};
} // namespace bounce
