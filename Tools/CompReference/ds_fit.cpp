// ds_fit <ds_targets.bin>: fits DeEsserModule::Voicing (De-Esser) to FabFilter Pro-DS renders exported by comp_probe.py
// dsexport (settings: Threshold, Range, Mode 0 Single Vocal / 1 Allround, Split, High-Pass, Low-Pass; Lookahead 10 ms,
// emulated like the slot: audio delayed 10 ms, detector undelayed; settings[6] = 1: Lookahead off). Stages: level + band,
// timing, both. Prints the Voicing.
#include "DeEsserModule.h"
#include "fit_common.h"

using namespace fit;
using V = DeEsserModule::Voicing;

static std::vector<double> run (const V& v, const Case& c)
{
    DeEsserModule m;
    m.prepare ({ FS, 512, 2 });
    m.setVoicing (v);
    m.setParameters (c.s[0], c.s[1], c.s[2] < 0.5f, c.s[3] > 0.5f ? DeEsserModule::Shape::shelf : DeEsserModule::Shape::wide, c.s[4], c.s[5], false);
    m.reset();
    const int la = c.s[6] > 0.5f ? 0 : 480; // 10 ms at 48 kHz
    const int pre = (int) (PRE * FS), n = pre + (int) c.x.size() + la;
    auto at = [&] (int k) { return k >= 0 && k < (int) c.x.size() ? c.x[(size_t) k] : 0.0f; };
    std::vector<double> y;
    y.reserve (c.x.size());
    juce::AudioBuffer<float> b (2, 512), d (2, 512);
    for (int s = 0; s < n; s += 512)
    {
        const int len = std::min (512, n - s);
        juce::AudioBuffer<float> chunk (b.getArrayOfWritePointers(), 2, 0, len);
        for (int i = 0; i < len; ++i)
        {
            const int k = s + i - pre;
            chunk.setSample (0, i, at (k - la)); chunk.setSample (1, i, at (k - la));
            d.setSample (0, i, at (k)); d.setSample (1, i, at (k));
        }
        if (la > 0) m.process (chunk, d.getArrayOfReadPointers(), 0);
        else        m.process (chunk);
        for (int i = 0; i < len; ++i) if (s + i >= pre + la) y.push_back (chunk.getSample (0, i));
    }
    y.resize (c.x.size());
    return y;
}

static double error (const V& v, const std::vector<Case>& cs, std::initializer_list<int> kinds, bool print = false)
{
    return fit::weightedError ([&v] (const Case& c) { return run (v, c); }, cs, kinds, print);
}

int main (int argc, char** argv)
{
    if (argc < 2) { std::fprintf (stderr, "usage: ds_fit ds_targets.bin\n"); return 2; }
    const auto cs = load (argv[1]);
    V v = DeEsserModule::proDsVoicing;
    const auto report = [&] (const char* tag)
    {
        std::fprintf (stderr, "%s: static %.3f, timing %.3f, tones %.3f, vocal %.3f, split %.3f dB\n", tag,
                      error (v, cs, { 0 }), error (v, cs, { 1 }), error (v, cs, { 3 }), error (v, cs, { 4 }), error (v, cs, { 6 }));
    };
    report ("start");
    if (argc > 3 && std::string (argv[2]) == "check")   // ds_fit targets.bin check unseen.bin ("s" windows only)
    {
        const auto other = load (argv[3]);
        fit::vocalReport ([&v] (const Case& c) { return run (v, c); }, other);
        if (std::any_of (other.begin(), other.end(), [] (const Case& c) { return c.kind == 3; }))
            std::printf ("  tones: %.3f dB rms\n", error (v, other, { 3 }));
        return 0;
    }
    if (argc > 2 && std::string (argv[2]) == "show")
    {
        for (const auto& c : cs)
        {
            if (c.kind == 3) { const auto m = measure (run (v, c), c); std::fprintf (stderr, "tone %.0f Hz hp %.0f lp %.0f mode %.0f: %.2f (target %.2f)\n", c.f, c.s[4], c.s[5], c.s[2], m[0], c.target[0]); }
            if (c.kind == 1 || c.kind == 4)
            {
                const auto m = measure (run (v, c), c);
                std::vector<std::pair<double, size_t>> worst;
                for (size_t i = 0; i < std::min (m.size(), c.target.size()); ++i) if (c.weight[i] > 0) worst.push_back ({ std::abs (m[i] - c.target[i]), i });
                std::sort (worst.rbegin(), worst.rend());
                std::fprintf (stderr, "worst:");
                for (size_t k = 0; k < 4 && k < worst.size(); ++k) std::fprintf (stderr, " [%zu/%zu] %.1f vs %.1f", worst[k].second, m.size(), m[worst[k].second], c.target[worst[k].second]);
                std::fprintf (stderr, "\nkind %d s %.0f %.0f %.0f:", c.kind, c.s[0], c.s[1], c.s[2]);
                for (size_t i = c.kind == 1 ? 590 : 400; i < m.size() && i < (c.kind == 1 ? 640u : 2400u); i += c.kind == 1 ? 2 : 100)
                    std::fprintf (stderr, " %.1f/%.1f(w%.0f)", m[i], c.target[i], c.weight[i]);
                std::fprintf (stderr, "\n");
            }
        }
        return 0;
    }
    const auto all = [&] (const V& vv) { return std::hypot (error (vv, cs, { 0, 3, 6 }), error (vv, cs, { 1 }), error (vv, cs, { 4 })); };

    auto get = [] (const V& a)
    {
        return std::vector<double> { std::log (a.detAttackSec), std::log (a.detReleaseSec), a.floorBelowThrDb, a.topDb, std::log (a.cornerDb),
                                     std::log (a.vowelHz), a.maskCentreDb, std::log (a.maskWidthDb), std::log (a.maskReleaseSec),
                                     a.boxFrac, std::log (a.attackSec), std::log (a.releaseSec), std::log (a.shelfRatio), std::log (a.shelfQ), a.bandWidthDb };
    };
    auto put = [] (V a, const std::vector<double>& p)
    {
        a.detAttackSec = (float) std::exp (p[0]); a.detReleaseSec = (float) std::exp (p[1]); a.floorBelowThrDb = (float) p[2]; a.topDb = (float) p[3];
        a.cornerDb = (float) std::exp (p[4]); a.vowelHz = (float) juce::jlimit (100.0, 6000.0, std::exp (p[5])); a.maskCentreDb = (float) p[6];
        a.maskWidthDb = (float) std::exp (p[7]); a.maskReleaseSec = (float) std::exp (p[8]); a.boxFrac = (float) juce::jlimit (0.1, 1.0, p[9]);
        a.attackSec = (float) std::exp (p[10]); a.releaseSec = (float) std::exp (p[11]);
        a.shelfRatio = (float) juce::jlimit (0.05, 2.0, std::exp (p[12])); a.shelfQ = (float) std::exp (p[13]); a.bandWidthDb = (float) p[14];
        return a;
    };
    for (int pass = 0; pass < 2; ++pass)
    {
        v = put (v, nelderMead ([&] (const std::vector<double>& p) { return all (put (v, p)); }, get (v), pass == 0 ? 0.3 : 0.15, pass == 0 ? 500 : 300));
        report ("pass");
    }
    error (v, cs, { 0, 1, 3, 4, 6 }, true);
    std::printf ("{ %.7ff, %.6ff, %.4ff, %.4ff, %.4ff, %.1ff, %.4ff, %.4ff, %.4ff,\n  %.4ff, %.6ff, %.6ff, %.5ff, %.5ff, %.3ff }\n",
                 v.detAttackSec, v.detReleaseSec, v.floorBelowThrDb, v.topDb, v.cornerDb, v.vowelHz, v.maskCentreDb, v.maskWidthDb, v.maskReleaseSec,
                 v.boxFrac, v.attackSec, v.releaseSec, v.shelfRatio, v.shelfQ, v.bandWidthDb);
    return 0;
}
