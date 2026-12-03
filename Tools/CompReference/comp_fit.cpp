// comp_fit <comp_targets.bin>: fits PlatinumCompModule::Voicing (Comp) to FabFilter Pro-C 2 Clean renders exported by
// comp_probe.py cexport (settings: Threshold, Ratio, Knee 0..1, Attack ms, Release ms, Auto). Stages: static
// (+ crest, vocal), timing (+ ripple, crest, vocal), static, timing. Prints the Voicing initialiser.
#include "PlatinumCompModule.h"
#include "fit_common.h"

using namespace fit;
using V = PlatinumCompModule::Voicing;

static std::vector<double> run (const V& v, const Case& c)
{
    PlatinumCompModule m;
    m.prepare ({ FS, 512, 2 });
    m.setVoicing (v);
    m.setParameters (c.s[0], c.s[1], c.s[2], c.s[3], c.s[4], c.s[5] > 0.5f, 0.0f);
    m.reset();
    return runModule (m, c.x);
}

static double error (const V& v, const std::vector<Case>& cs, std::initializer_list<int> kinds, bool print = false)
{
    return fit::weightedError ([&v] (const Case& c) { return run (v, c); }, cs, kinds, print);
}

static double logit (double p) { return std::log (p / (1.0 - p)); }
static double sigm (double x) { return 1.0 / (1.0 + std::exp (-x)); }

int main (int argc, char** argv)
{
    if (argc < 2) { std::fprintf (stderr, "usage: comp_fit comp_targets.bin\n"); return 2; }
    const auto cs = load (argv[1]);
    V v = PlatinumCompModule::proC2Voicing;
    const double vocalWeight = std::getenv ("VOCAL_WEIGHT") ? std::atof (std::getenv ("VOCAL_WEIGHT")) : 1.0;
    const auto report = [&] (const char* tag)
    {
        std::fprintf (stderr, "%s: static %.3f, timing %.3f, ripple %.3f, crest %.3f, vocal %.3f dB\n", tag,
                      error (v, cs, { 0 }), error (v, cs, { 1 }), error (v, cs, { 2 }), error (v, cs, { 3 }), error (v, cs, { 4 }));
    };
    if (argc > 3 && std::string (argv[2]) == "check")   // comp_fit targets.bin check unseen.bin
    {
        report ("current");
        fit::vocalReport ([&v] (const Case& c) { return run (v, c); }, load (argv[3]));
        return 0;
    }
    if (std::getenv ("COMP_START_TAIL"))   // Pro-C's release tail: ~40 % of the reduction in a parallel stage that charges in ~0.3 s
    {
        v.memShare = 0.45f; v.memChargeSec = 0.35f; v.memReleaseSec = 0.10f;
    }
    v.slowAttackFloorSec = std::max (v.slowAttackFloorSec, 1.0e-5f);   // fitted in log
    report ("start");
    if (argc > 2 && std::string (argv[2]) == "cases")
    {
        error (v, cs, { 1 }, true);
        return 0;
    }

    auto staticStage = [&] (int iters)
    {
        auto get = [] (const V& a) { return std::vector<double> { a.thrOffsetDb, a.slopeScale * 10.0, std::log (a.kneeDbPerUnit), logit (a.peakShare), std::log (a.rmsSec) }; };
        auto put = [] (V a, const std::vector<double>& p)
        {
            a.thrOffsetDb = (float) p[0]; a.slopeScale = (float) (p[1] / 10.0); a.kneeDbPerUnit = (float) std::exp (p[2]);
            a.peakShare = (float) sigm (p[3]); a.rmsSec = (float) std::exp (p[4]);
            return a;
        };
        v = put (v, nelderMead ([&] (const std::vector<double>& p) { return std::hypot (error (put (v, p), cs, { 0, 3 }), vocalWeight * error (put (v, p), cs, { 4 })); },
                               get (v), 0.2, iters));
        report ("static");
    };
    auto timingStage = [&] (int iters)
    {
        auto get = [] (const V& a)
        {
            return std::vector<double> { std::log (a.attackScale), std::log (a.attackFloorSec), std::log (a.releaseScale), std::log (a.releaseFloorSec),
                                         logit (a.autoShortShare), std::log (a.autoChargeSec), std::log (a.autoForgetSec), logit (a.peakShare), std::log (a.rmsSec),
                                         logit (a.slowShare), std::log (a.slowAttackScale), std::log (a.slowAttackFloorSec), std::log (a.slowReleaseSec),
                                         logit (std::max (1.0e-3f, a.memShare)), std::log (a.memChargeSec), std::log (a.memReleaseSec) };
        };
        auto put = [] (V a, const std::vector<double>& p)
        {
            a.attackScale = (float) std::exp (p[0]); a.attackFloorSec = (float) std::exp (p[1]); a.releaseScale = (float) std::exp (p[2]);
            a.releaseFloorSec = (float) std::exp (p[3]); a.autoShortShare = (float) sigm (p[4]); a.autoChargeSec = (float) std::exp (p[5]);
            a.autoForgetSec = (float) std::exp (p[6]); a.peakShare = (float) sigm (p[7]); a.rmsSec = (float) std::exp (p[8]);
            a.slowShare = (float) sigm (p[9]); a.slowAttackScale = (float) std::exp (p[10]); a.slowAttackFloorSec = (float) std::exp (p[11]);
            a.slowReleaseSec = (float) std::exp (p[12]);
            a.memShare = (float) sigm (p[13]); a.memChargeSec = (float) std::exp (p[14]); a.memReleaseSec = (float) std::exp (p[15]);
            return a;
        };
        // Ripple (H3 at 100 Hz / 1 kHz) as its own term: inside the tracks' pooled weight it counts for nothing.
        v = put (v, nelderMead ([&] (const std::vector<double>& p)
                                { const auto a = put (v, p); return std::hypot (std::hypot (error (a, cs, { 1, 3 }), vocalWeight * error (a, cs, { 4 })), 0.03 * error (a, cs, { 2 })); },
                               get (v), 0.3, iters));
        report ("timing");
    };

    const int scale = std::getenv ("FIT_ITERS") ? std::atoi (std::getenv ("FIT_ITERS")) : 1;
    staticStage (300 * scale);
    timingStage (900 * scale);
    staticStage (200 * scale);
    timingStage (600 * scale);
    error (v, cs, { 0, 1, 2, 3, 4 }, true);

    std::printf ("{ %.4ff, %.5ff, %.4ff, %.5ff, %.6ff, %.5ff, %.7ff, %.5ff, %.6ff, %.5ff, %.5ff, %.5ff, %.5ff, %.4ff, %.6ff, %.5ff, %.4ff, %.4ff, %.4ff }\n",
                 v.thrOffsetDb, v.slopeScale, v.kneeDbPerUnit, v.peakShare, v.rmsSec, v.attackScale, v.attackFloorSec,
                 v.releaseScale, v.releaseFloorSec, v.autoShortShare, v.autoChargeSec, v.autoForgetSec,
                 v.slowShare, v.slowAttackScale, v.slowAttackFloorSec, v.slowReleaseSec, v.memShare, v.memChargeSec, v.memReleaseSec);
    return 0;
}
