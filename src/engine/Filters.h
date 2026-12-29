#pragma once

#include "EffectParts.h"

namespace deadbeat::parts
{

inline double bend (double hz, double rate)    { return std::tan (pi * juce::jmin (hz, rate * 0.49) / rate); }

// Andrew Simper's state-variable filter, which stays steady while its gain moves
struct Svf
{
    enum { lowShelf, bell, highShelf };

    double a1 = 1.0, a2 = 0.0, a3 = 0.0, k = 1.0, m0 = 1.0, m1 = 0.0, m2 = 0.0;
    struct State { double one = 0.0, two = 0.0; };

    void aim (double g, double damping)
    {
        k = damping;
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    double next (State& s, double in) const
    {
        const auto v3 = in - s.two, v1 = a1 * s.one + a2 * v3, v2 = s.two + a2 * s.one + a3 * v3;
        s.one = 2.0 * v1 - s.one;
        s.two = 2.0 * v2 - s.two;
        return m0 * in + m1 * v1 + m2 * v2;
    }

    // g is the bent frequency, tan (pi f / rate)
    void setBand (int shape, double g, double db, double q)
    {
        const auto a = std::pow (10.0, db / 40.0);
        if (shape == bell)
        {
            aim (g, 1.0 / (q * a));
            m0 = 1.0; m1 = k * (a * a - 1.0); m2 = 0.0;
        }
        else if (shape == lowShelf)
        {
            aim (g / std::sqrt (a), 1.0 / q);
            m0 = 1.0; m1 = k * (a - 1.0); m2 = a * a - 1.0;
        }
        else
        {
            aim (g * std::sqrt (a), 1.0 / q);
            m0 = a * a; m1 = k * (1.0 - a) * a; m2 = 1.0 - a * a;
        }
    }

    void setLow (double g, double q)     { aim (g, 1.0 / q); m0 = 0.0; m1 = 0.0; m2 = 1.0; }
    void setHigh (double g, double q)    { aim (g, 1.0 / q); m0 = 1.0; m1 = -k; m2 = -1.0; }

    // Just what a band works on, for its detector and for listening to it
    void setPart (int shape, double g, double q)
    {
        if (shape == lowShelf)   return setLow (g, 0.7071);
        if (shape == highShelf)  return setHigh (g, 0.7071);
        aim (g, 1.0 / q);
        m0 = 0.0; m1 = k; m2 = 0.0;
    }
};

// Up to 72 dB per octave with no bump at the corner
struct Cut
{
    static constexpr size_t most = 6;
    std::array<Svf, most> filters;
    std::array<std::array<Svf::State, most>, 2> states {};
    std::array<double, 2> single {};
    double g = 0.0;
    int order = 0;                                                    // 0 is off
    bool low = true;

    void set (bool isLow, int newOrder, double newG)
    {
        low = isLow;
        order = newOrder;
        g = newG;
        for (int i = 0; i < order / 2; ++i)
        {
            const auto angle = order % 2 == 0 ? pi * (2.0 * i + 1.0) / (2.0 * order) : pi * (i + 1.0) / order;
            const auto q = 1.0 / (2.0 * std::cos (angle));
            low ? filters[(size_t) i].setHigh (g, q) : filters[(size_t) i].setLow (g, q);
        }
    }

    double next (size_t side, double x)
    {
        for (size_t i = 0; i < (size_t) (order / 2); ++i)
            x = filters[i].next (states[side][i], x);
        if (order % 2 == 1)
        {
            auto& s = single[side];
            const auto v = (x - s) * g / (1.0 + g), under = v + s;
            s = under + v;
            x = low ? x - under : under;
        }
        return x;
    }
};

} // namespace deadbeat::parts
