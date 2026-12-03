// bus_fit <bus_targets.bin> [timing]: fits VintageBusVcaModule::Voicing (Bus Comp) to Waves SSLComp renders exported by
// comp_probe.py vexport (same stimuli, same measurements; settings = Threshold, ratio / attack / release switch).
// Stages: static (+ crest, ripple, vocal), timing (+ vocal), static, timing. Prints the Voicing initialiser.
#include "VcaCompressorModule.h"
#include "fit_common.h"

using namespace fit;
using V = VintageBusVcaModule::Voicing;

static std::vector<double> run (const V& v, const Case& c)
{
    VintageBusVcaModule m;
    m.prepare ({ FS, 512, 2 });
    m.setVoicing (v);
    m.setParameters (c.s[0], (int) c.s[2], (int) c.s[3], (int) c.s[1], 0.0f);
    m.reset();
    return runModule (m, c.x);
}

static double error (const V& v, const std::vector<Case>& cs, std::initializer_list<int> kinds, bool print = false)
{
    return fit::weightedError ([&v] (const Case& c) { return run (v, c); }, cs, kinds, print);
}

int main (int argc, char** argv)
{
    if (argc < 2) { std::fprintf (stderr, "usage: bus_fit bus_targets.bin\n"); return 2; }
    const auto cs = load (argv[1]);
    V v = VintageBusVcaModule::sslVoicing;
    if (v.ratioThrDb[2] == 0.0f) { v.ratioThrDb[2] = 2.0f; v.slope[2] = 0.9f; v.curve[2] = 0.0f; v.kneeDb[2] = 1.0f; }
    const auto report = [&] (const char* tag)
    {
        std::fprintf (stderr, "%s: static %.3f, timing %.3f, ripple %.3f, crest %.3f, vocal %.3f dB\n", tag,
                      error (v, cs, { 0 }), error (v, cs, { 1 }), error (v, cs, { 2 }), error (v, cs, { 3 }), error (v, cs, { 4 }));
    };
    report ("start");
    if (argc > 3 && std::string (argv[2]) == "check")   // bus_fit targets.bin check unseen.bin
    {
        fit::vocalReport ([&v] (const Case& c) { return run (v, c); }, load (argv[3]));
        return 0;
    }
    if (argc > 2 && std::string (argv[2]) == "show")
    {
        for (const auto& c : cs)
            if (c.kind >= 2)
            {
                const auto m = measure (run (v, c), c);
                std::fprintf (stderr, "kind %d f %.0f:", c.kind, c.f);
                for (size_t i = 0; i < m.size(); ++i) std::fprintf (stderr, " %.2f (target %.2f)", m[i], c.target[i]);
                std::fprintf (stderr, "\n");
            }
        return 0;
    }

    auto staticStage = [&] (int iters)
    {
        auto get = [] (const V& a)
        {
            std::vector<double> p { a.thrOffsetDb, a.ceilingDb, std::log (a.detAttackSec), std::log (a.detReleaseSec), a.rectAsym * 10.0 };
            for (size_t r = 0; r < 3; ++r) { p.push_back (a.slope[r]); p.push_back (a.curve[r] * 100.0); p.push_back (std::log (a.kneeDb[r])); }
            p.push_back (a.ratioThrDb[0]); p.push_back (a.ratioThrDb[2]);   // 4:1 is the Threshold's own scale
            return p;
        };
        auto put = [] (V a, const std::vector<double>& p)
        {
            a.thrOffsetDb = (float) p[0]; a.ceilingDb = (float) p[1]; a.detAttackSec = (float) std::exp (p[2]); a.detReleaseSec = (float) std::exp (p[3]);
            a.rectAsym = (float) (p[4] / 10.0);
            for (size_t r = 0; r < 3; ++r) { a.slope[r] = (float) p[5 + 3 * r]; a.curve[r] = (float) (p[6 + 3 * r] / 100.0); a.kneeDb[r] = (float) std::exp (p[7 + 3 * r]); }
            a.ratioThrDb[0] = (float) p[14]; a.ratioThrDb[2] = (float) p[15];
            return a;
        };
        v = put (v, nelderMead ([&] (const std::vector<double>& p) { return std::hypot (error (put (v, p), cs, { 0, 2, 3 }), error (put (v, p), cs, { 4 })); },
                               get (v), 0.2, iters));
        report ("static");
    };
    auto timingStage = [&] (int iters)
    {
        auto get = [] (const V& a)
        {
            std::vector<double> p { std::log (a.detAttackSec), std::log (a.detReleaseSec), std::log (a.autoFastSec), std::log (a.autoSlowSec),
                                    std::log (a.autoChargeSec), a.rectAsym * 10.0 };
            for (auto t : a.attackSec) p.push_back (std::log (t));
            for (auto t : a.releaseSec) p.push_back (std::log (t));
            for (size_t r : { 0u, 2u }) { p.push_back (std::log (a.ratioAttackScale[r])); p.push_back (std::log (a.ratioReleaseScale[r])); }
            return p;
        };
        auto put = [] (V a, const std::vector<double>& p)
        {
            a.detAttackSec = (float) std::exp (p[0]); a.detReleaseSec = (float) std::exp (p[1]); a.autoFastSec = (float) std::exp (p[2]);
            a.autoSlowSec = (float) std::exp (p[3]); a.autoChargeSec = (float) std::exp (p[4]);
            a.rectAsym = (float) (p[5] / 10.0);
            for (size_t i = 0; i < 6; ++i) a.attackSec[i] = (float) std::exp (p[6 + i]);
            for (size_t i = 0; i < 4; ++i) a.releaseSec[i] = (float) std::exp (p[12 + i]);
            a.ratioAttackScale[0] = (float) std::exp (p[16]); a.ratioReleaseScale[0] = (float) std::exp (p[17]);
            a.ratioAttackScale[2] = (float) std::exp (p[18]); a.ratioReleaseScale[2] = (float) std::exp (p[19]);
            return a;
        };
        v = put (v, nelderMead ([&] (const std::vector<double>& p) { return std::hypot (error (put (v, p), cs, { 1, 2, 3 }), error (put (v, p), cs, { 4 })); },
                               get (v), 0.3, iters));
        report ("timing");
    };

    if (argc > 2 && std::string (argv[2]) == "timing")
        timingStage (400);
    else
    {
        staticStage (500);
        timingStage (600);
        staticStage (300);
        timingStage (300);
    }
    error (v, cs, { 0, 1, 2, 3 }, true);

    std::printf ("{ %.4ff, { %.5ff, %.5ff, %.5ff }, { %.6ff, %.6ff, %.6ff }, { %.4ff, %.4ff, %.4ff },\n  %.4ff, %.7ff, %.6ff,"
                 "  %.5ff,\n  { %.6ff, %.6ff, %.6ff, %.6ff, %.6ff, %.6ff }, { %.5ff, %.5ff, %.5ff, %.5ff },\n  %.5ff, %.4ff, %.5ff, { %.3ff, 0.0f, %.3ff }, { %.3ff, 1.0f, %.3ff }, { %.3ff, 1.0f, %.3ff } }\n",
                 v.thrOffsetDb, v.slope[0], v.slope[1], v.slope[2], v.curve[0], v.curve[1], v.curve[2], v.kneeDb[0], v.kneeDb[1], v.kneeDb[2],
                 v.ceilingDb, v.detAttackSec, v.detReleaseSec, v.rectAsym,
                 v.attackSec[0], v.attackSec[1], v.attackSec[2], v.attackSec[3], v.attackSec[4], v.attackSec[5],
                 v.releaseSec[0], v.releaseSec[1], v.releaseSec[2], v.releaseSec[3],
                 v.autoFastSec, v.autoSlowSec, v.autoChargeSec, v.ratioThrDb[0], v.ratioThrDb[2],
                 v.ratioAttackScale[0], v.ratioAttackScale[2], v.ratioReleaseScale[0], v.ratioReleaseScale[2]);
    return 0;
}
