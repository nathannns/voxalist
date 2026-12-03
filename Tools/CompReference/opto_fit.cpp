// opto_fit <targets.bin> [2a|3a] [sidechain|harm]: fits OptoCompressorModule::Voicing to Waves CLA-2A / CLA-3A
// renders (exported by comp_probe.py oexport CLA2A|CLA3A). Stage 1 = static curves + Hi Freq table,
// stage 2 = timing, stage 3 = static again, then (3A) harmonics + small-signal response. Same stimuli and
// measurements as comp_probe.py (peak / gain on a 0..100 scale, the 3A's 0..10 dials get a tenth).
// Prints a Voicing initialiser.
#include <JuceHeader.h>
#include "OptoCompressorModule.h"
#include <cstdio>
#include <fstream>
#include <functional>
#include <future>

namespace
{
constexpr double FS = 48000.0, PRE = 0.5;
using V = OptoCompressorModule::Voicing;
using Model = OptoCompressorModule::Model;
Model model = Model::la2a;
const OptoCompressorModule::Laws* laws = &OptoCompressorModule::la2aLaws;

struct Target { int kind, idx; std::vector<float> g; };
const int staticPr[] = { 30, 50, 70, 90, 50, 70 };
const bool staticLimit[] = { false, false, false, false, true, true };
const float hfValues[] = { 0, 25, 50, 75, 100 };
const double hfFreqs[] = { 100, 200, 400, 700, 1000, 1500, 2000, 3000, 4000, 6000, 8000, 10000, 14000 };
const double bursts[] = { 0.1, 1.0, 5.0 };
// Heavy reduction (comp_probe.py OPTO_RIPPLE): Peak Reduction %, Hz, dBFS RMS -> gain and H3.
const double rippleCases[][3] = { { 70, 100, -12 }, { 70, 100, 0 }, { 90, 100, -6 }, { 70, 1000, -12 }, { 70, 1000, 0 }, { 90, 1000, -6 } };

std::vector<Target> load (const char* path)
{
    std::vector<Target> t;
    std::ifstream in (path, std::ios::binary);
    int h[3];
    while (in.read ((char*) h, sizeof h))
    {
        Target x { h[0], h[1], std::vector<float> ((size_t) h[2]) };
        in.read ((char*) x.g.data(), h[2] * 4);
        t.push_back (std::move (x));
    }
    return t;
}

std::vector<double> tone (double f, const std::vector<double>& levels, double seg)
{
    const int n = (int) (seg * FS);
    std::vector<double> x;
    for (size_t j = 0; j < levels.size(); ++j)
        for (int i = 0; i < n; ++i)
            x.push_back (std::sqrt (2.0) * std::pow (10.0, levels[j] / 20.0)
                         * std::sin (2.0 * juce::MathConstants<double>::pi * f * (double) (j * (size_t) n + (size_t) i) / FS));
    return x;
}

std::vector<double> run (const V& v, const std::vector<double>& x, float pr, bool limit, float hf, float gainPct = -1.0f)
{
    OptoCompressorModule m { model };
    m.prepare ({ FS, 512, 2 });
    m.setVoicing (v);
    m.setParameters (gainPct < 0.0f ? laws->unityDial : gainPct * laws->dialMax / 100.0f, pr * laws->dialMax / 100.0f, limit, hf);
    m.reset();
    const int pre = (int) (PRE * FS), n = pre + (int) x.size();
    std::vector<double> y;
    y.reserve (x.size());
    juce::AudioBuffer<float> b (2, 512);
    for (int s = 0; s < n; s += 512)
    {
        const int len = std::min (512, n - s);
        juce::AudioBuffer<float> c (b.getArrayOfWritePointers(), 2, 0, len);
        for (int i = 0; i < len; ++i)
        {
            const int k = s + i - pre;
            const float v0 = k >= 0 ? (float) x[(size_t) k] : 0.0f;
            c.setSample (0, i, v0); c.setSample (1, i, v0);
        }
        m.process (c);
        for (int i = 0; i < len; ++i) if (s + i >= pre) y.push_back (c.getSample (0, i));
    }
    return y;
}

double ampAt (const std::vector<double>& s, int from, int to, double f)
{
    std::complex<double> acc = 0;
    for (int i = from; i < to; ++i) acc += s[(size_t) i] * std::polar (1.0, -2.0 * juce::MathConstants<double>::pi * f * (i - from) / FS);
    return 2.0 * std::abs (acc) / (to - from);
}

std::vector<float> staticCurve (const V& v, int k)
{
    std::vector<double> levels;
    for (double L = -45; L <= 0.5; L += 3) levels.push_back (L);
    const auto x = tone (1000, levels, 1.2);
    const auto y = run (v, x, (float) staticPr[k], staticLimit[k], 50.0f);
    const int n = (int) (1.2 * FS), w = (int) (0.3 * FS);
    std::vector<float> g;
    for (size_t i = 0; i < levels.size(); ++i)
    {
        double p = 0;
        for (int j = (int) (i + 1) * n - w; j < (int) (i + 1) * n; ++j) p += y[(size_t) j] * y[(size_t) j];
        g.push_back ((float) (10.0 * std::log10 (p / w + 1e-30) - levels[i]));
    }
    const auto g0 = g[0];
    for (auto& e : g) e -= g0;
    return g;
}

float hfPoint (const V& v, float hf, double f)
{
    const auto x = tone (f, { -50, -12 }, 1.5);
    const auto y = run (v, x, 50.0f, false, hf);
    const int a = (int) (1.0 * FS), b = (int) (1.4 * FS), c = (int) (2.5 * FS), d = (int) (2.95 * FS);
    const auto a0 = ampAt (y, a, b, f) / ampAt (x, a, b, f), a1 = ampAt (y, c, d, f) / ampAt (x, c, d, f);
    return (float) (20.0 * std::log10 (a1 / a0));
}

std::vector<float> timingTrack (const V& v, double D)
{
    std::vector<double> levels { -50, -50 };
    for (int i = 0; i < (int) (D * 10); ++i) levels.push_back (-12);
    for (int i = 0; i < 80; ++i) levels.push_back (-50);
    const auto x = tone (1000, levels, 0.1);
    const auto y = run (v, x, 50.0f, false, 50.0f);
    const int n = (int) x.size(), w = 96, hop = 48;
    auto amp = [&] (const std::vector<double>& s)
    {
        std::vector<std::complex<double>> cs ((size_t) n + 1);
        for (int i = 0; i < n; ++i) cs[(size_t) i + 1] = cs[(size_t) i] + s[(size_t) i] * std::polar (1.0, -2.0 * juce::MathConstants<double>::pi * 1000.0 * i / FS);
        std::vector<double> a;
        for (int i = 0; i < n; i += hop) { const int lo = std::max (0, i - w / 2), hi = std::min (n, lo + w); a.push_back (std::abs ((cs[(size_t) hi] - cs[(size_t) lo]) / (double) w)); }
        return a;
    };
    const auto ay = amp (y), ax = amp (x);
    std::vector<float> g;
    for (size_t i = 0; i < ay.size(); ++i) g.push_back ((float) (20.0 * std::log10 (std::max (ay[i], 1e-12) / std::max (ax[i], 1e-12))));
    std::vector<float> base;
    for (size_t i = 0; i < g.size(); ++i) { const double t = (double) i * hop / FS; if (t > 0.1 && t < 0.19) base.push_back (g[i]); }
    std::nth_element (base.begin(), base.begin() + (long) base.size() / 2, base.end());
    const auto g0 = base[base.size() / 2];
    for (auto& e : g) e -= g0;
    return g;
}

// H2, H3 (dBc) at Gain 55 %, no reduction: 50 / 100 / 200 Hz x -40 / -24 / -18 dBFS.
std::vector<float> harmonics (const V& v)
{
    std::vector<float> out;
    for (double f : { 50.0, 100.0, 200.0 })
        for (double L : { -40.0, -24.0, -18.0 })
        {
            const auto x = tone (f, { L }, 1.5);
            const auto y = run (v, x, 0.0f, false, 50.0f, 55.0f);
            const int a = (int) (1.0 * FS), b = (int) (1.4 * FS);
            const auto a1 = ampAt (y, a, b, f);
            out.push_back ((float) (20.0 * std::log10 (ampAt (y, a, b, 2 * f) / a1 + 1e-12)));
            out.push_back ((float) (20.0 * std::log10 (ampAt (y, a, b, 3 * f) / a1 + 1e-12)));
        }
    return out;
}

// [gain dB per case..., H3 dBc per case...]: the cell's ripple under heavy reduction.
std::vector<float> ripple (const V& v)
{
    std::vector<float> gains, h3;
    for (const auto& c : rippleCases)
    {
        const auto x = tone (c[1], { c[2] }, 2.5);
        const auto y = run (v, x, (float) c[0], false, 50.0f, 55.0f);   // comp_probe's opto(): Gain 5.5
        const int a = (int) (2.0 * FS), b = (int) (2.45 * FS);
        const auto a1 = ampAt (y, a, b, c[1]);
        gains.push_back ((float) (20.0 * std::log10 (a1 / ampAt (x, a, b, c[1]))));
        h3.push_back ((float) (20.0 * std::log10 (ampAt (y, a, b, 3.0 * c[1]) / a1 + 1e-12)));
    }
    gains.insert (gains.end(), h3.begin(), h3.end());
    return gains;
}

std::vector<float> response (const V& v)
{
    std::vector<float> g;
    for (double f : { 20.0, 30.0, 50.0, 100.0, 200.0, 1000.0, 5000.0, 10000.0, 15000.0, 18000.0, 20000.0 })
    {
        const auto x = tone (f, { -60 }, 1.0);
        const auto y = run (v, x, 0.0f, false, 50.0f);
        const int a = (int) (0.5 * FS), b = (int) (0.9 * FS);
        g.push_back ((float) (20.0 * std::log10 (ampAt (y, a, b, f) / ampAt (x, a, b, f))));
    }
    const auto ref = g[5];
    for (auto& e : g) e -= ref;
    return g;
}

double sq (double x) { return x * x; }

std::vector<double> nelderMead (std::function<double (const std::vector<double>&)> f, std::vector<double> x0, double step, int iters)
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
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2) { std::fprintf (stderr, "usage: opto_fit targets.bin [2a|3a] [sidechain]\n"); return 2; }
    const auto all = load (argv[1]);
    std::vector<const Target*> st, hf, tt, hm, rs, rp;
    for (const auto& t : all) (t.kind == 0 ? st : t.kind == 1 ? hf : t.kind == 2 ? tt : t.kind == 3 ? hm : t.kind == 4 ? rs : rp).push_back (&t);
    if (argc > 2 && std::string (argv[2]) == "3a") { model = Model::la3a; laws = &OptoCompressorModule::la3aLaws; }

    V v = model == Model::la3a ? OptoCompressorModule::cla3aVoicing : OptoCompressorModule::claVoicing;

    // Errors (dB rms) of each part, every curve / point in its own thread.
    const auto staticErr = [&] (const V& vv)
    {
        std::vector<std::future<double>> f;
        for (auto* t : st) f.push_back (std::async (std::launch::async, [&vv, t] { const auto g = staticCurve (vv, t->idx); double s = 0; for (size_t i = 0; i < g.size(); ++i) s += sq (g[i] - t->g[i]); return s / (double) g.size(); }));
        double s = 0; for (auto& x : f) s += x.get();
        return std::sqrt (s / (double) st.size());
    };
    const auto hfErr = [&] (const V& vv)
    {
        std::vector<std::future<double>> f;
        for (auto* t : hf)
            for (size_t j = 0; j < 13; ++j)
                f.push_back (std::async (std::launch::async, [&vv, t, j] { return sq (hfPoint (vv, hfValues[t->idx], hfFreqs[j]) - t->g[j]); }));
        double s = 0; for (auto& x : f) s += x.get();
        return std::sqrt (s / (double) f.size());
    };
    const auto timingErr = [&] (const V& vv)
    {
        std::vector<std::future<double>> f;
        for (auto* t : tt)
            f.push_back (std::async (std::launch::async, [&vv, t]
            {
                const auto g = timingTrack (vv, bursts[t->idx]);
                const double end = 0.2 + bursts[t->idx];
                double s = 0; int c = 0;
                for (size_t i = 0; i < std::min (g.size(), t->g.size()); ++i)
                {
                    const double tm = (double) i * 48 / FS;
                    if (tm < 0.15 || std::abs (tm - 0.2) < 0.003 || std::abs (tm - end) < 0.003) continue;
                    const double w = (tm > 0.2 && tm < 0.3) ? 5.0 : 1.0; // attack
                    s += w * sq (g[i] - t->g[i]); c += (int) w;
                }
                return s / c;
            }));
        double s = 0; for (auto& x : f) s += x.get();
        return std::sqrt (s / (double) f.size());
    };

    // Heavy-reduction gain (dB rms) and H3 (dB rms); in the costs as gain + 0.05 x H3 (H3 dB are coarse).
    const auto rippleErr = [&] (const V& vv, double* h3Out = nullptr)
    {
        if (rp.empty()) { if (h3Out) *h3Out = 0.0; return 0.0; }
        const auto g = ripple (vv);
        const size_t n = g.size() / 2;
        double sg = 0, sh = 0;
        for (size_t i = 0; i < n; ++i) { sg += sq (g[i] - rp[0]->g[i]); sh += sq (g[n + i] - rp[0]->g[n + i]); }
        if (h3Out) *h3Out = std::sqrt (sh / (double) n);
        return std::sqrt (sg / (double) n);
    };
    const auto rippleTerm = [&] (const V& vv) { double h3 = 0; const auto g = rippleErr (vv, &h3); return sq (0.5 * g) + sq (0.05 * h3); };

    auto staticStage = [&] (int iters)
    {
        auto get = [] (const V& a)
        {
            return std::vector<double> { a.thrBase, a.compSlope, std::log (a.compKneeDb), a.limSlope, a.limCurve * 10.0,
                                         std::log (a.limKneeDb), std::log (a.maxGrDb), std::log (a.emphHz), a.emphDb, a.flatPerHf * 100.0, a.flatPerHf2 * 1.0e4,
                                         std::log (a.scLowPassHz) };
        };
        auto put = [] (V a, const std::vector<double>& p)
        {
            a.thrBase = (float) p[0];
            a.compSlope = (float) p[1]; a.compKneeDb = (float) std::exp (p[2]); a.limSlope = (float) p[3]; a.limCurve = (float) (p[4] / 10.0);
            a.limKneeDb = (float) std::exp (p[5]); a.maxGrDb = (float) std::exp (p[6]); a.emphHz = (float) std::exp (p[7]); a.emphDb = (float) p[8];
            a.flatPerHf = (float) std::max (0.0, p[9] / 100.0); a.flatPerHf2 = (float) (p[10] / 1.0e4); a.scLowPassHz = (float) std::exp (p[11]);
            return a;
        };
        const auto cost = [&] (const V& vv) { return std::sqrt (sq (staticErr (vv)) + sq (hfErr (vv)) + rippleTerm (vv)); };
        std::fprintf (stderr, "static+hf: start %.3f (static %.3f, hf %.3f)\n", cost (v), staticErr (v), hfErr (v));
        v = put (v, nelderMead ([&] (const std::vector<double>& p) { return cost (put (v, p)); }, get (v), 0.25, iters));
        std::fprintf (stderr, "static+hf: end static %.3f, hf %.3f\n", staticErr (v), hfErr (v));
    };
    auto timingStage = [&] (int iters)
    {
        auto get = [] (const V& a)
        {
            return std::vector<double> { std::log (a.attackSec), std::log (a.fastReleaseSec), std::log (a.glowDecaySec), std::log (a.memoryShare / (1 - a.memoryShare)),
                                         std::log (a.memoryChargeSec), std::log (a.memoryReleaseSec), std::log (a.memoryReleaseSpanSec), std::log (a.memorySatDb),
                                         a.attackCurve, a.releaseCurve, a.memoryAdd };
        };
        auto put = [] (V a, const std::vector<double>& p)
        {
            a.attackSec = (float) std::exp (p[0]); a.fastReleaseSec = (float) std::exp (p[1]); a.glowDecaySec = (float) std::exp (p[2]);
            a.memoryShare = (float) (1.0 / (1.0 + std::exp (-p[3]))); a.memoryChargeSec = (float) std::exp (p[4]);
            a.memoryReleaseSec = (float) std::exp (p[5]); a.memoryReleaseSpanSec = (float) std::exp (p[6]); a.memorySatDb = (float) std::exp (p[7]);
            if (p.size() > 8) { a.attackCurve = (float) std::max (0.0, p[8]); a.releaseCurve = (float) std::max (0.0, p[9]); a.memoryAdd = (float) std::max (0.0, p[10]); }
            return a;
        };
        auto p0 = get (v);
        if (model == Model::la2a) p0.resize (8);   // the 2A keeps fixed cell speeds
        const auto cost = [&] (const V& vv) { return std::sqrt (sq (timingErr (vv)) + rippleTerm (vv)); };
        double h3 = 0; const auto g = rippleErr (v, &h3);
        std::fprintf (stderr, "timing: start %.3f (timing %.3f, heavy gain %.3f, H3 %.2f)\n", cost (v), timingErr (v), g, h3);
        v = put (v, nelderMead ([&] (const std::vector<double>& p) { return cost (put (v, p)); }, p0, 0.4, iters));
        const auto g1 = rippleErr (v, &h3);
        std::fprintf (stderr, "timing: end timing %.3f, heavy gain %.3f, H3 %.2f\n", timingErr (v), g1, h3);
    };

    // Sidechain only (threshold re-trimmed with it, everything else held).
    auto sidechainStage = [&] (int iters)
    {
        auto get = [] (const V& a)
        {
            return std::vector<double> { a.thrBase, std::log (a.emphHz), a.emphDb, a.flatPerHf * 100.0, a.flatPerHf2 * 1.0e4, std::log (a.scLowPassHz) };
        };
        auto put = [] (V a, const std::vector<double>& p)
        {
            a.thrBase = (float) p[0]; a.emphHz = (float) std::exp (std::min (p[1], std::log (16000.0))); a.emphDb = (float) p[2];
            a.flatPerHf = (float) std::max (0.0, p[3] / 100.0); a.flatPerHf2 = (float) (p[4] / 1.0e4); a.scLowPassHz = (float) std::exp (p[5]);
            return a;
        };
        const auto cost = [&] (const V& vv) { return std::sqrt (sq (staticErr (vv)) + sq (hfErr (vv))); };
        std::fprintf (stderr, "sidechain: start static %.3f, hf %.3f\n", staticErr (v), hfErr (v));
        v = put (v, nelderMead ([&] (const std::vector<double>& p) { return cost (put (v, p)); }, get (v), 0.2, iters));
        std::fprintf (stderr, "sidechain: end static %.3f, hf %.3f\n", staticErr (v), hfErr (v));
    };

    // Harmonics (from the iron's flux) + small-signal response; the response counts 3x (its dB are small).
    const auto harmErr = [&] (const V& vv)
    {
        if (hm.empty()) return 0.0;
        const auto g = harmonics (vv); double s = 0;
        for (size_t i = 0; i < g.size(); ++i) s += sq (g[i] - hm[0]->g[i]);
        return std::sqrt (s / (double) g.size());
    };
    const auto respErr = [&] (const V& vv)
    {
        if (rs.empty()) return 0.0;
        const auto g = response (vv); double s = 0;
        for (size_t i = 0; i < g.size(); ++i) s += sq (g[i] - rs[0]->g[i]);
        return std::sqrt (s / (double) g.size());
    };
    auto harmStage = [&] (int iters)
    {
        auto get = [] (const V& a)
        {
            return std::vector<double> { std::log (std::max (1e-6f, a.h2)), std::log (a.c2), std::log (std::max (1e-6f, a.h3)), std::log (a.c3),
                                         std::log (a.ironHz), std::log (a.outShelfHz), a.outShelfDb };
        };
        auto put = [] (V a, const std::vector<double>& p)
        {
            a.h2 = (float) std::exp (p[0]); a.c2 = (float) std::exp (p[1]); a.h3 = (float) std::exp (p[2]); a.c3 = (float) std::exp (p[3]);
            a.ironHz = (float) juce::jlimit (10.0, 300.0, std::exp (p[4]));
            a.outShelfHz = (float) juce::jlimit (3000.0, 22000.0, std::exp (p[5])); a.outShelfDb = (float) p[6];
            return a;
        };
        const auto cost = [&] (const V& vv) { return std::sqrt (sq (harmErr (vv)) + sq (3.0 * respErr (vv))); };
        std::fprintf (stderr, "harm: start harmonics %.3f, response %.3f\n", harmErr (v), respErr (v));
        v = put (v, nelderMead ([&] (const std::vector<double>& p) { return cost (put (v, p)); }, get (v), 0.3, iters));
        std::fprintf (stderr, "harm: end harmonics %.3f, response %.3f\n", harmErr (v), respErr (v));
    };

    const std::string mode = argc > 3 ? argv[3] : "";
    if (mode == "harm")
        harmStage (400);
    else if (mode == "joint")
    {
        // Statics, timing and cell speeds in one cost (the speed laws move the steady state), from small speed-ups.
        if (v.attackCurve == 0.0f && v.releaseCurve == 0.0f) { v.attackCurve = 0.5f; v.releaseCurve = 0.3f; v.memoryAdd = 0.1f; }
        auto get = [] (const V& a)
        {
            return std::vector<double> { a.thrBase, a.compSlope, std::log (a.compKneeDb), a.limSlope, a.limCurve * 10.0, std::log (a.limKneeDb),
                                         std::log (a.attackSec), std::log (a.fastReleaseSec), std::log (a.memoryShare / (1 - a.memoryShare)),
                                         std::log (a.memoryChargeSec), std::log (a.memoryReleaseSec), std::log (a.memoryReleaseSpanSec),
                                         a.attackCurve, a.releaseCurve, a.memoryAdd, std::log (a.scLowPassHz), a.emphDb };
        };
        auto put = [] (V a, const std::vector<double>& p)
        {
            a.thrBase = (float) p[0]; a.compSlope = (float) p[1]; a.compKneeDb = (float) std::exp (p[2]); a.limSlope = (float) p[3];
            a.limCurve = (float) (p[4] / 10.0); a.limKneeDb = (float) std::exp (p[5]);
            a.attackSec = (float) std::exp (p[6]); a.fastReleaseSec = (float) std::exp (p[7]); a.memoryShare = (float) (1.0 / (1.0 + std::exp (-p[8])));
            a.memoryChargeSec = (float) std::exp (p[9]); a.memoryReleaseSec = (float) std::exp (p[10]); a.memoryReleaseSpanSec = (float) std::exp (p[11]);
            a.attackCurve = (float) std::max (0.0, p[12]); a.releaseCurve = (float) std::max (0.0, p[13]); a.memoryAdd = (float) std::max (0.0, p[14]);
            a.scLowPassHz = (float) std::exp (p[15]); a.emphDb = (float) p[16];
            return a;
        };
        const auto cost = [&] (const V& vv) { return std::sqrt (sq (staticErr (vv)) + sq (hfErr (vv)) + sq (timingErr (vv)) + rippleTerm (vv)); };
        double h3 = 0; auto g = rippleErr (v, &h3);
        std::fprintf (stderr, "joint: start static %.3f hf %.3f timing %.3f heavy gain %.3f H3 %.2f\n", staticErr (v), hfErr (v), timingErr (v), g, h3);
        for (int pass = 0; pass < 2; ++pass)
        {
            v = put (v, nelderMead ([&] (const std::vector<double>& p) { return cost (put (v, p)); }, get (v), pass == 0 ? 0.15 : 0.08, pass == 0 ? 700 : 400));
            g = rippleErr (v, &h3);
            std::fprintf (stderr, "joint: pass %d static %.3f hf %.3f timing %.3f heavy gain %.3f H3 %.2f\n", pass, staticErr (v), hfErr (v), timingErr (v), g, h3);
        }
    }
    else if (mode == "sidechain")
    {
        v.emphHz = 3000.0f; v.emphDb = 7.5f; v.flatPerHf = 0.0122f; v.flatPerHf2 = 1.72e-4f; v.scLowPassHz = 12000.0f;
        sidechainStage (250);
        timingStage (250);
    }
    else
    {
        staticStage (500);
        timingStage (400);
        staticStage (300);
        if (! hm.empty()) harmStage (300);
    }

    double h3e = 0; const auto ge = rippleErr (v, &h3e);
    std::printf ("static %.3f dB, hf %.3f dB, timing %.3f dB, harmonics %.3f dB, response %.3f dB, heavy gain %.3f dB, heavy H3 %.2f dB (rms)\n",
                 staticErr (v), hfErr (v), timingErr (v), harmErr (v), respErr (v), ge, h3e);
    std::printf ("{ %.4ff, %.4ff, %.3ff, %.4ff, %.5ff, %.3ff, %.3ff,\n  %.5ff, %.5ff, %.5ff, %.4ff, %.4ff, %.4ff, %.4ff, %.3ff,\n  %.1ff, %.3ff, %.6ff, %.8ff, %.1ff,\n  %.6ff, %.4ff, %.6ff, %.4ff, %.1ff, %.3ff, %.1ff, %.2ff, %.4ff, %.4ff, %.4ff }\n",
                 v.thrBase, v.compSlope, v.compKneeDb, v.limSlope, v.limCurve, v.limKneeDb, v.maxGrDb,
                 v.attackSec, v.fastReleaseSec, v.glowDecaySec, v.memoryShare, v.memoryChargeSec, v.memoryReleaseSec, v.memoryReleaseSpanSec, v.memorySatDb,
                 v.emphHz, v.emphDb, v.flatPerHf, v.flatPerHf2, v.scLowPassHz, v.h2, v.c2, v.h3, v.c3, v.outShelfHz, v.outShelfDb, v.emphFade, v.ironHz,
                 v.attackCurve, v.releaseCurve, v.memoryAdd);
    return 0;
}
