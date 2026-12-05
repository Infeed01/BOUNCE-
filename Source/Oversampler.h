#pragma once
// Oversampling 4x per la distorsione del palleggio: due stadi halfband FIR (finestra di Kaiser, ~-90 dB).
// Toglie l'aliasing che rende "digitale/plasticoso" il suono distorto. Solo sul ramo del palleggio:
// il dry non passa di qui, quindi la latenza zero del kick resta. La latenza interna (kLatencyBase campioni)
// la compensa il motore anticipando il palleggio.
#include <array>
#include <cmath>

namespace bounce
{
class HalfbandFIR
{
public:
    static constexpr int N = 63, C = N / 2;   // halfband: tap pari (diversi dal centro) = 0

    HalfbandFIR()
    {
        auto bessel0 = [] (double x) { double s = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
        const double beta = 9.0;
        nz = 0;
        for (int i = 0; i < N; ++i)
        {
            const int m = i - C;
            double h;
            if (m == 0) h = 0.5;
            else if (m % 2 == 0) h = 0.0;
            else h = std::sin (3.14159265358979323846 * m / 2.0) / (3.14159265358979323846 * m);
            const double r = (double) m / C;
            h *= bessel0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / bessel0 (beta);
            if (h != 0.0) { tapIdx[(size_t) nz] = i; tapVal[(size_t) nz] = h; ++nz; }
        }
    }

    void reset() noexcept { buf.fill (0.0); pos = 0; }

    // spinge un campione e restituisce l'uscita filtrata
    inline double push (double x) noexcept
    {
        buf[(size_t) pos] = x;
        double y = 0;
        for (int k = 0; k < nz; ++k) y += tapVal[(size_t) k] * buf[(size_t) ((pos - tapIdx[(size_t) k] + 2 * N) % N)];
        pos = (pos + 1) % N;
        return y;
    }
    // spinge senza calcolare (campione scartato dalla decimazione)
    inline void pushOnly (double x) noexcept { buf[(size_t) pos] = x; pos = (pos + 1) % N; }

private:
    std::array<double, N> buf {};
    std::array<int, N> tapIdx {};
    std::array<double, N> tapVal {};
    int nz = 0, pos = 0;
};

// 4x: su (2 stadi) -> funzione al 4x -> giù (2 stadi)
class Oversampler4x
{
public:
    // latenza totale in campioni alla frequenza base: (C/2 + C/4) * 2 = 1.5 * C
    static constexpr double kLatencyBase = 1.5 * HalfbandFIR::C;

    void reset() noexcept { u1.reset(); u2.reset(); d1.reset(); d2.reset(); }

    template <typename Fn>
    inline double process (double x, Fn&& fn) noexcept
    {
        double up4[4];
        const double a0 = u1.push (2.0 * x), a1 = u1.push (0.0);       // 2x
        up4[0] = u2.push (2.0 * a0); up4[1] = u2.push (0.0);            // 4x
        up4[2] = u2.push (2.0 * a1); up4[3] = u2.push (0.0);
        for (auto& v : up4) v = fn (v);
        d2.pushOnly (up4[0]); const double b0 = d2.push (up4[1]);       // giù a 2x
        d2.pushOnly (up4[2]); const double b1 = d2.push (up4[3]);
        d1.pushOnly (b0);     return d1.push (b1);                      // giù a 1x
    }

private:
    HalfbandFIR u1, u2, d1, d2;
};
} // namespace bounce
