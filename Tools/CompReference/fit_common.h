#pragma once
// Shared by bus_fit / comp_fit: case files written by comp_probe.py (header: kind, nx, nt, 8 settings floats; then
// x, target, weight as float32), the same measurements as comp_probe.py, weighted errors and Nelder-Mead.
// kind 0 static staircase (f = seconds per step), 1 gain track at f, 2 H2 / H3 at f, 3 steady gain at f,
// 4 gain of f-second windows (real vocal), 6 gains at the De-Esser split probe tones. The fitter supplies run (voicing, case) -> output.
#include <JuceHeader.h>
#include <cstdio>
#include <fstream>
#include <functional>
#include <future>

namespace fit
{
constexpr double FS = 48000.0, PRE = 0.5;

struct Case { int kind; float f; std::array<float, 8> s; std::vector<float> x, target, weight; };

inline std::vector<Case> load (const char* path)
{
    std::vector<Case> cs;
    std::ifstream in (path, std::ios::binary);
    struct { int kind, nx, nt; float f; float s[8]; } h;
    while (in.read ((char*) &h, sizeof h))
    {
        Case c { h.kind, h.f, {}, std::vector<float> ((size_t) h.nx), std::vector<float> ((size_t) h.nt), std::vector<float> ((size_t) h.nt) };
        std::copy (h.s, h.s + 8, c.s.begin());
        in.read ((char*) c.x.data(), h.nx * 4); in.read ((char*) c.target.data(), h.nt * 4); in.read ((char*) c.weight.data(), h.nt * 4);
        cs.push_back (std::move (c));
    }
    return cs;
}

// Runs a stereo module (process (AudioBuffer&)) on x in both channels after PRE seconds of silence.
template <typename Module>
std::vector<double> runModule (Module& m, const std::vector<float>& x)
{
    const int pre = (int) (PRE * FS), n = pre + (int) x.size();
    std::vector<double> y;
    y.reserve (x.size());
    juce::AudioBuffer<float> b (2, 512);
    for (int s = 0; s < n; s += 512)
    {
        const int len = std::min (512, n - s);
        juce::AudioBuffer<float> chunk (b.getArrayOfWritePointers(), 2, 0, len);
        for (int i = 0; i < len; ++i)
        {
            const int k = s + i - pre;
            const float v0 = k >= 0 ? x[(size_t) k] : 0.0f;
            chunk.setSample (0, i, v0); chunk.setSample (1, i, v0);
        }
        m.process (chunk);
        for (int i = 0; i < len; ++i) if (s + i >= pre) y.push_back (chunk.getSample (0, i));
    }
    return y;
}

template <typename S> inline double ampAt (const S& s, int from, int to, double f)
{
    std::complex<double> acc = 0;
    for (int i = from; i < to; ++i) acc += (double) s[(size_t) i] * std::polar (1.0, -2.0 * juce::MathConstants<double>::pi * f * (i - from) / FS);
    return 2.0 * std::abs (acc) / (to - from);
}

template <typename S> inline double rmsDb (const S& s, int from, int to)
{
    double p = 0; for (int i = from; i < to; ++i) p += (double) s[(size_t) i] * s[(size_t) i];
    return 10.0 * std::log10 (p / (to - from) + 1e-30);
}

// comp_probe.gain_track: |moving average (np.convolve 'same') of s e^{-j w t}| per signal, ratio in dB, every hop.
inline std::vector<double> gainTrack (const std::vector<double>& y, const std::vector<float>& x, double f)
{
    const int n = (int) x.size(), w = std::max (4, (int) (FS / f * 2)), off = (w - 1) / 2, hop = 24;
    auto amp = [&] (auto&& at)
    {
        std::vector<std::complex<double>> cs ((size_t) n + 1);
        for (int i = 0; i < n; ++i) cs[(size_t) i + 1] = cs[(size_t) i] + at (i) * std::polar (1.0, -2.0 * juce::MathConstants<double>::pi * f * i / FS);
        std::vector<double> a;
        for (int i = 0; i < n; i += hop)
        {
            const int hi = std::min (n, i + off + 1), lo = std::max (0, i + off + 1 - w);
            a.push_back (std::abs ((cs[(size_t) hi] - cs[(size_t) lo]) / (double) w));
        }
        return a;
    };
    const auto ay = amp ([&] (int i) { return y[(size_t) i]; }), ax = amp ([&] (int i) { return (double) x[(size_t) i]; });
    std::vector<double> g (ay.size()), base;
    for (size_t i = 0; i < g.size(); ++i)
    {
        g[i] = 20.0 * std::log10 (std::max (ay[i], 1e-12) / std::max (ax[i], 1e-12));
        const double t = (double) i * hop / FS;
        if (t > 0.15 && t < 0.29) base.push_back (g[i]);
    }
    std::sort (base.begin(), base.end());
    const double med = base.size() % 2 ? base[base.size() / 2] : 0.5 * (base[base.size() / 2 - 1] + base[base.size() / 2]);
    for (auto& e : g) e -= med;
    return g;
}

inline std::vector<double> measure (const std::vector<double>& y, const Case& c)
{
    std::vector<double> out;
    if (c.kind == 0)
    {
        const int n = (int) std::lround (c.f * FS), w = (int) (0.2 * FS);
        for (size_t i = 0; i < c.target.size(); ++i)
        {
            const int hi = (int) (i + 1) * n;
            out.push_back (rmsDb (y, hi - w, hi) - rmsDb (c.x, hi - w, hi));
        }
        if (c.s[7] < 0.5f) // s[7] = 1: absolute gains (makeup matters), else relative to the first step
        {
            const auto g0 = out[0];
            for (auto& e : out) e -= g0;
        }
    }
    else if (c.kind == 1) out = gainTrack (y, c.x, c.f);
    else if (c.kind == 4)
    {
        const int w = (int) std::lround (c.f * FS);
        for (size_t i = 0; i < c.target.size(); ++i)
            out.push_back (rmsDb (y, (int) i * w, (int) (i + 1) * w) - rmsDb (c.x, (int) i * w, (int) (i + 1) * w));
    }
    else if (c.kind == 6) // gains at the De-Esser split probe tones (comp_probe.DS_PROBE_F), 0.7-1.4 s
    {
        const int a = (int) (0.7 * FS), b = (int) (1.4 * FS);
        for (double f : { 500.0, 2000.0, 4000.0, 6000.0, 7500.0, 10000.0, 14000.0, 17000.0 })
            out.push_back (20.0 * std::log10 (ampAt (y, a, b, f) / ampAt (c.x, a, b, f)));
    }
    else if (c.kind == 2)
    {
        const int a = (int) (1.0 * FS), b = (int) (1.4 * FS);
        const auto a1 = ampAt (y, a, b, c.f);
        out = { 20.0 * std::log10 (ampAt (y, a, b, 2 * c.f) / a1 + 1e-12), 20.0 * std::log10 (ampAt (y, a, b, 3 * c.f) / a1 + 1e-12) };
    }
    else
    {
        const int a = (int) (0.6 * c.x.size()), b = (int) (0.95 * c.x.size());
        out = { 20.0 * std::log10 (ampAt (y, a, b, c.f) / ampAt (c.x, a, b, c.f)) };
    }
    return out;
}

// Weighted rms error (dB) over the cases whose kind is in `kinds`.
template <typename Run>
double weightedError (Run&& run, const std::vector<Case>& cs, std::initializer_list<int> kinds, bool print = false)
{
    std::vector<std::future<std::pair<double, double>>> f;
    for (const auto& c : cs)
        if (std::find (kinds.begin(), kinds.end(), c.kind) != kinds.end())
            f.push_back (std::async (std::launch::async, [&run, &c]
            {
                const auto m = measure (run (c), c);
                double s = 0, w = 0;
                for (size_t i = 0; i < std::min (m.size(), c.target.size()); ++i)
                {
                    if ((c.kind == 1 || c.kind == 4) && c.target[i] < -100.0) continue; // latency-shift padding at the reference's end
                    const double d = (c.kind == 2 ? std::max (m[i], -120.0) : m[i]) - c.target[i]; // dBc floors at -120
                    s += c.weight[i] * d * d; w += c.weight[i];
                }
                return std::make_pair (s, w);
            }));
    double s = 0, w = 0; int k = 0;
    for (auto& x : f)
    {
        const auto r = x.get(); s += r.first; w += r.second;
        if (print) std::fprintf (stderr, "    case %d: %.3f dB\n", k, std::sqrt (r.first / std::max (1e-9, r.second)));
        ++k;
    }
    return std::sqrt (s / std::max (1e-9, w));
}

// Real-vocal report (kind 4 cases): per case, the median signed and absolute gain difference (dB) of the
// weighted windows and the 95th percentile of |difference|.
template <typename Run>
void vocalReport (Run&& run, const std::vector<Case>& cs)
{
    int k = 0;
    for (const auto& c : cs)
    {
        if (c.kind != 4) continue;
        const auto m = measure (run (c), c);
        std::vector<double> d, a;
        for (size_t i = 0; i < std::min (m.size(), c.target.size()); ++i)
            if (c.weight[i] > 0.0f && c.target[i] > -100.0f) { d.push_back (m[i] - c.target[i]); a.push_back (std::abs (m[i] - c.target[i])); }
        if (d.empty()) continue;
        auto pct = [] (std::vector<double> v, double q) { std::sort (v.begin(), v.end()); return v[(size_t) (q * (double) (v.size() - 1))]; };
        std::printf ("  vocal case %d (settings %.2f %.0f %.0f %.0f %.0f %.0f): median %+.2f dB, median |d| %.2f, p95 |d| %.2f", k,
                     c.s[0], c.s[1], c.s[2], c.s[3], c.s[4], c.s[5], pct (d, 0.5), pct (a, 0.5), pct (a, 0.95));
        std::vector<double> dc, ac;   // the windows the reference actually turns down (> 0.3 dB)
        for (size_t i = 0; i < std::min (m.size(), c.target.size()); ++i)
            if (c.weight[i] > 0.0f && c.target[i] < -0.3f && c.target[i] > -100.0f) { dc.push_back (m[i] - c.target[i]); ac.push_back (std::abs (m[i] - c.target[i])); }
        if (dc.size() > 4)
            std::printf (" | cut windows (%zu): median %+.2f, median |d| %.2f, p95 |d| %.2f", dc.size(), pct (dc, 0.5), pct (ac, 0.5), pct (ac, 0.95));
        std::printf ("\n");
        ++k;
    }
}

inline std::vector<double> nelderMead (std::function<double (const std::vector<double>&)> f, std::vector<double> x0, double step, int iters)
{
    const size_t n = x0.size();
    std::vector<std::vector<double>> s (n + 1, x0);
    std::vector<double> fv (n + 1);
    for (size_t i = 0; i < n; ++i) s[i + 1][i] += step;
    for (size_t i = 0; i <= n; ++i) fv[i] = f (s[i]);
    for (int it = 0; it < iters; ++it)
    {
        std::vector<size_t> o (n + 1);
        for (size_t i = 0; i <= n; ++i) o[i] = i;
        std::sort (o.begin(), o.end(), [&] (size_t a, size_t b) { return fv[a] < fv[b]; });
        auto s2 = s; auto f2 = fv;
        for (size_t i = 0; i <= n; ++i) { s[i] = s2[o[i]]; fv[i] = f2[o[i]]; }
        std::vector<double> c (n, 0.0);
        for (size_t i = 0; i < n; ++i) for (size_t j = 0; j < n; ++j) c[j] += s[i][j] / (double) n;
        auto pt = [&] (double a) { std::vector<double> r (n); for (size_t j = 0; j < n; ++j) r[j] = c[j] + a * (s[n][j] - c[j]); return r; };
        auto r = pt (-1.0); const double fr = f (r);
        if (fr < fv[0]) { auto e = pt (-2.0); const double fe = f (e); if (fe < fr) { s[n] = e; fv[n] = fe; } else { s[n] = r; fv[n] = fr; } }
        else if (fr < fv[n - 1]) { s[n] = r; fv[n] = fr; }
        else
        {
            auto cc = pt (0.5); const double fc = f (cc);
            if (fc < fv[n]) { s[n] = cc; fv[n] = fc; }
            else for (size_t i = 1; i <= n; ++i) { for (size_t j = 0; j < n; ++j) s[i][j] = s[0][j] + 0.5 * (s[i][j] - s[0][j]); fv[i] = f (s[i]); }
        }
        if (it % 50 == 0) std::fprintf (stderr, "  it %d cost %.4f\n", it, fv[0]);
    }
    return s[0];
}
} // namespace fit
