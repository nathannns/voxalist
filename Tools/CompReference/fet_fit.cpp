// fet_fit <fet_targets.bin> <revision 0|1>: fits FetCompressorModule::Voicing to Waves CLA-76 renders
// (exported by comp_probe.py export). Stage 1 = static curves (5 ratios), stage 2 = attack/release
// tracks (dials 1, 4, 7). Same stimuli and measurements as comp_probe.py. Prints a Voicing initialiser.
#include <JuceHeader.h>
#include "FetCompressorModule.h"
#include <cstdio>
#include <fstream>
#include <functional>
#include <thread>

namespace
{
constexpr double FS = 48000.0, PRE = 0.5;
using V = FetCompressorModule::Voicing;

struct Target { int rev, kind, idx; float loud; std::vector<float> g; };

std::vector<Target> load (const char* path)
{
    std::vector<Target> t;
    std::ifstream in (path, std::ios::binary);
    int h[3]; float loud; int n;
    while (in.read ((char*) h, sizeof h) && in.read ((char*) &loud, 4) && in.read ((char*) &n, 4))
    {
        Target x { h[0], h[1], h[2], loud, std::vector<float> ((size_t) n) };
        in.read ((char*) x.g.data(), n * 4);
        t.push_back (std::move (x));
    }
    return t;
}

// Runs the module on a mono stimulus (PRE of silence first), returns the output after PRE.
std::vector<double> run (const V& v, const std::vector<double>& x, int ratio, float dial)
{
    FetCompressorModule m;
    m.prepare ({ FS, 512, 2 });
    m.setVoicing (v);
    m.setParameters (10.0f, 0.0f, dial, dial, ratio); // Input +10 = CLA-76 Input -20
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

std::vector<double> tone (double f, const std::vector<double>& levels, double seg, std::vector<double>* lv = nullptr)
{
    const int n = (int) (seg * FS);
    std::vector<double> x;
    for (size_t j = 0; j < levels.size(); ++j)
        for (int i = 0; i < n; ++i)
        {
            const auto k = (double) (j * (size_t) n + (size_t) i);
            x.push_back (std::sqrt (2.0) * std::pow (10.0, levels[j] / 20.0) * std::sin (2.0 * juce::MathConstants<double>::pi * f * k / FS));
            if (lv) lv->push_back (levels[j]);
        }
    return x;
}

std::vector<float> staticCurve (const V& v, int ratio)
{
    std::vector<double> levels;
    for (double L = -60; L <= 0.5; L += 2) levels.push_back (L);
    const auto x = tone (1000, levels, 0.35);
    const auto y = run (v, x, ratio, 4.0f);
    const int n = (int) (0.35 * FS), w = (int) (0.15 * FS);
    std::vector<float> g;
    for (size_t i = 0; i < levels.size(); ++i)
    {
        double p = 0;
        for (int k = (int) (i + 1) * n - w; k < (int) (i + 1) * n; ++k) p += y[(size_t) k] * y[(size_t) k];
        g.push_back ((float) (10.0 * std::log10 (p / w + 1e-30) - levels[i]));
    }
    const auto g0 = g[0];
    for (auto& e : g) e -= g0;
    return g;
}

// Demodulated gain at 1 kHz, 2-cycle boxcar, 0.25 ms hops, relative to its median in 0.30-0.45 s.
std::vector<float> timingTrack (const V& v, float dial, double loud)
{
    std::vector<double> levels { -50, loud, loud, -50, -50, -50, -50 };
    const auto x = tone (1000, levels, 0.5);
    const auto y = run (v, x, 0, dial);
    const int n = (int) x.size(), w = 96, hop = 12;
    auto amp = [&] (const std::vector<double>& s)
    {
        std::vector<std::complex<double>> cs ((size_t) n + 1);
        for (int i = 0; i < n; ++i) cs[(size_t) i + 1] = cs[(size_t) i] + s[(size_t) i] * std::polar (1.0, -2.0 * juce::MathConstants<double>::pi * 1000.0 * i / FS);
        std::vector<double> a;
        for (int i = 0; i < n; i += hop)
        {
            const int lo = std::max (0, i - w / 2), hi = std::min (n, lo + w);
            a.push_back (std::abs ((cs[(size_t) hi] - cs[(size_t) lo]) / (double) w));
        }
        return a;
    };
    const auto ay = amp (y), ax = amp (x);
    std::vector<float> g;
    for (size_t i = 0; i < ay.size(); ++i) g.push_back ((float) (20.0 * std::log10 (std::max (ay[i], 1e-12) / std::max (ax[i], 1e-12))));
    std::vector<float> base;
    for (size_t i = 0; i < g.size(); ++i) { const double t = i * hop / FS; if (t > 0.3 && t < 0.45) base.push_back (g[i]); }
    std::nth_element (base.begin(), base.begin() + (long) base.size() / 2, base.end());
    const auto g0 = base[base.size() / 2];
    for (auto& e : g) e -= g0;
    return g;
}

double sq (double x) { return x * x; }

// Parameter vectors <-> Voicing (log / logit transforms keep things positive / bounded).
struct Stage
{
    std::function<std::vector<double> (const V&)> get;
    std::function<V (const V&, const std::vector<double>&)> put;
    std::function<double (const V&)> cost;
};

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
    if (argc < 3) { std::fprintf (stderr, "usage: fet_fit fet_targets.bin revision\n"); return 2; }
    const auto all = load (argv[1]);
    const int rev = std::atoi (argv[2]);
    std::vector<const Target*> st, tt;
    for (const auto& t : all) if (t.rev == rev) (t.kind == 0 ? st : tt).push_back (&t);

    V v = FetCompressorModule::voicingFor (rev);

    const auto staticCost = [&] (const V& vv)
    {
        std::vector<double> e (st.size());
        std::vector<std::thread> th;
        for (size_t k = 0; k < st.size(); ++k)
            th.emplace_back ([&, k] { const auto g = staticCurve (vv, st[k]->idx); double s = 0; for (size_t i = 0; i < g.size(); ++i) s += sq (g[i] - st[k]->g[i]); e[k] = s / (double) g.size(); });
        for (auto& t : th) t.join();
        double s = 0; for (auto x : e) s += x;
        return std::sqrt (s / (double) e.size());
    };
    const auto timingCost = [&] (const V& vv)
    {
        std::vector<double> e (tt.size());
        std::vector<std::thread> th;
        for (size_t k = 0; k < tt.size(); ++k)
            th.emplace_back ([&, k]
            {
                const auto g = timingTrack (vv, (float) tt[k]->idx, tt[k]->loud);
                double s = 0; int c = 0;
                for (size_t i = 0; i < std::min (g.size(), tt[k]->g.size()); ++i)
                {
                    const double t = i * 12 / FS;
                    if (t < 0.45 || t > 3.4 || std::abs (t - 0.5) < 0.003 || std::abs (t - 1.5) < 0.003) continue;
                    const double w = (t > 0.5 && t < 0.6) ? 10.0 : 1.0; // the attack is short: weight it up
                    s += w * sq (g[i] - tt[k]->g[i]); c += (int) w;
                }
                e[k] = s / c;
            });
        for (auto& t : th) t.join();
        double s = 0; for (auto x : e) s += x;
        return std::sqrt (s / (double) e.size());
    };

    const bool timingOnly = argc > 3 && std::string (argv[3]) == "timing";
    // Stage 1: static (threshold, ratio offsets, slopes, knees, FET floor).
    if (! timingOnly)
    {
        auto get = [] (const V& a)
        {
            std::vector<double> p { a.thresholdDb };
            for (int i = 1; i < 5; ++i) p.push_back (a.offsetDb[(size_t) i]);
            for (int i = 0; i < 5; ++i) p.push_back (a.slope[(size_t) i]);
            for (int i = 0; i < 5; ++i) p.push_back (std::log (a.kneeDb[(size_t) i]));
            p.push_back (std::log (a.rdsOn)); p.push_back (std::log (a.rdsSoft));
            return p;
        };
        auto put = [] (V a, const std::vector<double>& p)
        {
            size_t k = 0;
            a.thresholdDb = (float) p[k++];
            for (int i = 1; i < 5; ++i) a.offsetDb[(size_t) i] = (float) p[k++];
            for (int i = 0; i < 5; ++i) a.slope[(size_t) i] = (float) p[k++];
            for (int i = 0; i < 5; ++i) a.kneeDb[(size_t) i] = (float) std::exp (p[k++]);
            a.rdsOn = (float) std::exp (p[k++]); a.rdsSoft = (float) std::exp (p[k++]);
            return a;
        };
        std::fprintf (stderr, "static: start %.3f dB\n", staticCost (v));
        const auto best = nelderMead ([&] (const std::vector<double>& p) { return staticCost (put (v, p)); }, get (v), 0.3, 600);
        v = put (v, best);
        std::fprintf (stderr, "static: end %.3f dB\n", staticCost (v));
    }
    // Stage 2: timing.
    {
        auto get = [] (const V& a)
        {
            return std::vector<double> { std::log (a.attackSlowSec), std::log (a.attackFastSec), std::log (a.releaseSlowSec), std::log (a.releaseFastSec),
                                         std::log (a.tailWeight / (1.0 - a.tailWeight)), std::log (a.attackTailMult), std::log (a.releaseTailMult) };
        };
        auto put = [] (V a, const std::vector<double>& p)
        {
            a.attackSlowSec = (float) std::exp (p[0]); a.attackFastSec = (float) std::exp (p[1]);
            a.releaseSlowSec = (float) std::exp (p[2]); a.releaseFastSec = (float) std::exp (p[3]);
            a.tailWeight = (float) (1.0 / (1.0 + std::exp (-p[4])));
            a.attackTailMult = (float) std::max (1.0, std::exp (p[5])); a.releaseTailMult = (float) std::max (1.0, std::exp (p[6]));
            return a;
        };
        auto start = v;
        start.attackSlowSec = 5.0e-3f; start.attackFastSec = 1.0e-3f; start.releaseSlowSec = 3.0f; start.releaseFastSec = 0.15f;
        start.tailWeight = 0.3f; start.attackTailMult = 5.0f; start.releaseTailMult = 3.0f;
        std::fprintf (stderr, "timing: start %.3f dB\n", timingCost (start));
        const auto best = nelderMead ([&] (const std::vector<double>& p) { return timingCost (put (start, p)); }, get (start), 0.5, 700);
        v = put (start, best);
        std::fprintf (stderr, "timing: end %.3f dB\n", timingCost (v));
    }

    std::printf ("static %.3f dB rms, timing %.3f dB rms\n", staticCost (v), timingCost (v));
    std::printf ("{ %.3ff, {{ %.3ff, %.3ff, %.3ff, %.3ff, %.3ff }}, {{ %.4ff, %.4ff, %.4ff, %.4ff, %.4ff }}, {{ %.3ff, %.3ff, %.3ff, %.3ff, %.3ff }},\n"
                 "  %.5ff, %.4ff, %.6ff, %.6ff, %.4ff, %.5ff, %.4ff, %.3ff, %.3ff, %.1ff, %.4ff, %.1ff, %.4ff, %.4ff, %.2ff }\n",
                 v.thresholdDb, v.offsetDb[0], v.offsetDb[1], v.offsetDb[2], v.offsetDb[3], v.offsetDb[4],
                 v.slope[0], v.slope[1], v.slope[2], v.slope[3], v.slope[4], v.kneeDb[0], v.kneeDb[1], v.kneeDb[2], v.kneeDb[3], v.kneeDb[4],
                 v.rdsOn, v.rdsSoft, v.attackSlowSec, v.attackFastSec, v.releaseSlowSec, v.releaseFastSec,
                 v.tailWeight, v.attackTailMult, v.releaseTailMult, v.hfHz, v.hfQ, v.hf1Hz, v.h2, v.h3, v.ironDrive);
    return 0;
}
