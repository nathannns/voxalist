// rider_fit <rider_targets.bin> [stages]: fits VocalRiderModule::Voicing (Rider) to Waves Vocal Rider renders exported by
// comp_probe.py vrexport (kind 4 = gain of 5 ms windows on tones, 10 ms on vocal; settings target, sens, min, max, idle, fast).
// Stages: law (k, a, floor), timing (detectors, hold, slew, smoothing), voice (activity thresholds, idle decay, park), all.
#include "VocalRiderModule.h"
#include "fit_common.h"

using namespace fit;
using V = VocalRiderModule::Voicing;

static std::vector<double> run (const V& v, const Case& c)
{
    VocalRiderModule m;
    m.prepare ({ FS, 512, 2 });
    m.setVoicing (v);
    m.setParameters (c.s[0], c.s[1], c.s[2], c.s[3], c.s[4], c.s[5] > 0.5f, 0.0f);
    m.reset();
    return runModule (m, c.x);
}

static double err (const V& v, const std::vector<Case>& cs, bool vocalOnly = false, bool print = false)
{
    std::vector<Case> sel;
    for (const auto& c : cs) if (! vocalOnly || c.f > 0.006f) sel.push_back (c);
    return fit::weightedError ([&v] (const Case& c) { return run (v, c); }, sel, { 4 }, print);
}

// Parameter vector <-> voicing (times and rates in log space).
static std::vector<double> get (const V& a)
{
    return { a.k, a.a, a.floorDb, std::log (a.atkSec[0]), std::log (a.atkSec[1]), std::log (a.holdSec[0]), std::log (a.holdSec[1]),
             std::log (a.relSec[0]), std::log (a.relSec[1]), std::log (a.slowAtkSec), std::log (a.slowRelSec), std::log (a.msSec),
             a.vadRelDb, a.vadAbsDb, std::log (a.idleDecayDbPerSec), std::log (a.parkHoldSec), std::log (a.slewDbPerSec),
             std::log (a.parkSlewDbPerSec), std::log (a.gainSec), std::log (a.absWidthDb), a.absSlope, a.absCurve };
}

static V put (V a, const std::vector<double>& p)
{
    auto e = [] (double x, double lo, double hi) { return (float) juce::jlimit (lo, hi, std::exp (x)); };
    a.k = (float) juce::jlimit (0.1, 20.0, p[0]); a.a = (float) juce::jlimit (0.0, 3.0, p[1]); a.floorDb = (float) juce::jlimit (-80.0, -20.0, p[2]);
    a.atkSec = { e (p[3], 1e-4, 1.0), e (p[4], 1e-4, 1.0) }; a.holdSec = { e (p[5], 1e-3, 3.0), e (p[6], 1e-3, 3.0) };
    a.relSec = { e (p[7], 0.01, 10.0), e (p[8], 0.01, 10.0) }; a.slowAtkSec = e (p[9], 0.005, 10.0); a.slowRelSec = e (p[10], 0.01, 30.0);
    a.msSec = e (p[11], 2e-4, 0.2); a.vadRelDb = (float) juce::jlimit (3.0, 40.0, p[12]); a.vadAbsDb = (float) juce::jlimit (-90.0, -30.0, p[13]);
    a.idleDecayDbPerSec = e (p[14], 0.05, 30.0); a.parkHoldSec = e (p[15], 0.01, 3.0); a.slewDbPerSec = e (p[16], 0.5, 100.0);
    a.parkSlewDbPerSec = e (p[17], 0.5, 100.0); a.gainSec = e (p[18], 1e-5, 0.2);
    a.absWidthDb = e (p[19], 0.3, 30.0); a.absSlope = (float) juce::jlimit (0.3, 3.0, p[20]); a.absCurve = (float) juce::jlimit (-0.1, 0.1, p[21]);
    return a;
}

int main (int argc, char** argv)
{
    if (argc < 2) { std::fprintf (stderr, "usage: rider_fit rider_targets.bin [iterations scale]\n"); return 2; }
    const auto cs = load (argv[1]);
    const double scale = argc > 2 ? std::atof (argv[2]) : 1.0;
    V v = VocalRiderModule::vocalRiderVoicing;
    if (argc > 3) // rider_fit file 0 <case>: model vs Vocal Rider every 100 ms
    {
        const auto& c = cs[(size_t) std::atoi (argv[3])];
        const auto m = measure (run (v, c), c);
        const int step = (int) std::lround (0.1 / c.f);
        for (size_t i = 0; i < m.size(); i += (size_t) step)
            std::printf ("%5.1f %6.2f %6.2f%s\n", i * c.f, m[i], c.target[i], c.weight[i] > 0 ? "" : " (unweighted)");
        return 0;
    }
    const auto report = [&] (const char* tag) { std::fprintf (stderr, "%s: all %.3f, vocal %.3f dB\n", tag, err (v, cs), err (v, cs, true)); };
    report ("start");
    // stage over a subset of the vector (indices), cost = all cases + vocal again (the ear's case)
    auto stage = [&] (const char* tag, std::vector<int> idx, int iters, double step)
    {
        auto full = get (v);
        std::vector<double> x0;
        for (int i : idx) x0.push_back (full[(size_t) i]);
        auto with = [&] (const std::vector<double>& p) { auto f = full; for (size_t j = 0; j < idx.size(); ++j) f[(size_t) idx[j]] = p[j]; return put (v, f); };
        const auto best = nelderMead ([&] (const std::vector<double>& p) { const auto tv = with (p); return std::hypot (err (tv, cs), err (tv, cs, true)); },
                                      x0, step, (int) (iters * scale));
        v = with (best);
        report (tag);
    };
    // RIDER_STAGES (default "law,timing,voice,all"); RIDER_FIX_LAW=1 keeps k / a / floor (the measured static law) out of "all".
    const juce::String stages (std::getenv ("RIDER_STAGES") != nullptr ? std::getenv ("RIDER_STAGES") : "law,timing,voice,all");
    const bool fixLaw = std::getenv ("RIDER_FIX_LAW") != nullptr;
    for (const auto& name : juce::StringArray::fromTokens (stages, ",", ""))
    {
        if (name == "law") stage ("law", { 0, 1, 2 }, 120, 0.1);
        if (name == "timing") stage ("timing", { 3, 4, 5, 6, 7, 8, 9, 10, 11, 16, 18 }, 400, 0.3);
        if (name == "voice") stage ("voice", { 12, 13, 14, 15, 17, 19, 20, 21 }, 300, 0.3);
        if (name == "all")
        {
            std::vector<int> idx;
            for (int i = fixLaw ? 3 : 0; i < 22; ++i) idx.push_back (i);
            stage ("all", idx, 700, 0.15);
        }
    }
    err (v, cs, false, true);
    std::printf ("{ %.4ff, %.4ff, %.3ff, { %.5ff, %.5ff }, { %.4ff, %.4ff }, { %.4ff, %.4ff },\n  %.4ff, %.4ff, %.5ff, %.3ff, %.3ff, %.4ff, %.4ff, %.4ff, %.4ff, %.6ff, %.3ff, %.4ff, %.5ff }\n",
                 v.k, v.a, v.floorDb, v.atkSec[0], v.atkSec[1], v.holdSec[0], v.holdSec[1], v.relSec[0], v.relSec[1], v.slowAtkSec, v.slowRelSec,
                 v.msSec, v.vadRelDb, v.vadAbsDb, v.idleDecayDbPerSec, v.parkHoldSec, v.slewDbPerSec, v.parkSlewDbPerSec, v.gainSec, v.absWidthDb, v.absSlope, v.absCurve);
    return 0;
}
