// rvox_fit <rvox_targets.bin> [check <rvox_unseen.bin>]: fits RenaissanceVoxModule's ARC (Voicing) to Waves RVox's own
// gain, sample by sample (comp_probe.py rvexport, kind 7: gain dB every f samples; settings Gate, Comp, Gain). The module
// runs on a constant 1.0 with x as its lookahead key, so its output IS its gain, 64 samples late like RVox's audio.
#include "RenaissanceVoxModule.h"
#include "fit_common.h"

using namespace fit;
using V = RenaissanceVoxModule::Voicing;

static std::vector<float> gainDb (const V& v, const Case& c)
{
    RenaissanceVoxModule m;
    constexpr int la = 64, blk = 512;
    m.prepare ({ FS, (juce::uint32) blk, 2 });
    m.setLookahead (la);
    m.setVoicing (v);
    m.setParameters (c.s[0], c.s[1], c.s[2]);
    m.reset();
    const int pre = (int) (PRE * FS), n = pre + (int) c.x.size() + la;
    std::vector<float> g;
    g.reserve (c.x.size());
    juce::AudioBuffer<float> a (2, blk), k (2, blk);
    for (int s = 0; s < n; s += blk)
    {
        const int len = std::min (blk, n - s);
        juce::AudioBuffer<float> chunk (a.getArrayOfWritePointers(), 2, 0, len);
        for (int i = 0; i < len; ++i)
        {
            const int j = s + i - pre;
            const float x = j >= 0 && j < (int) c.x.size() ? c.x[(size_t) j] : 0.0f;
            k.setSample (0, i, x); k.setSample (1, i, x);
            chunk.setSample (0, i, 1.0f); chunk.setSample (1, i, 1.0f);
        }
        m.process (chunk, k.getArrayOfReadPointers(), 0);
        for (int i = 0; i < len; ++i)
            if (s + i >= pre + la) g.push_back (20.0f * std::log10 (std::max (1.0e-9f, chunk.getSample (0, i))));
    }
    return g;
}

struct Score { double rms, med, p95, win; };

// Per case: rms / median / p95 of the per-sample gain error, and the median |error| of 10 ms output windows (signal x gain).
static Score score (const V& v, const Case& c)
{
    const auto g = gainDb (v, c);
    const int dec = (int) c.f;
    std::vector<double> a; double s = 0, w = 0;
    for (size_t i = 0; i < c.target.size(); ++i)
    {
        if (c.weight[i] <= 0.0f) continue;
        const double d = g[i * (size_t) dec] - c.target[i];
        s += c.weight[i] * d * d; w += c.weight[i]; a.push_back (std::abs (d));
    }
    auto pct = [] (std::vector<double> q, double p) { if (q.empty()) return 0.0; std::sort (q.begin(), q.end()); return q[(size_t) (p * (double) (q.size() - 1))]; };
    std::vector<double> wins;
    const size_t win = 480;
    for (size_t b = 0; b + win <= c.x.size(); b += win)
    {
        double px = 0, pm = 0, pr = 0;
        for (size_t i = b; i < b + win; i += (size_t) dec)
        {
            const double x2 = (double) c.x[i] * c.x[i];
            px += x2; pm += x2 * std::pow (10.0, g[i] / 10.0); pr += x2 * std::pow (10.0, c.target[i / (size_t) dec] / 10.0);
        }
        if (10.0 * std::log10 (px / (double) (win / (size_t) dec) + 1e-30) > -45.0)
            wins.push_back (std::abs (10.0 * std::log10 ((pm + 1e-30) / (pr + 1e-30))));
    }
    return { std::sqrt (s / std::max (1e-9, w)), pct (a, 0.5), pct (a, 0.95), pct (wins, 0.5) };
}

static std::vector<Score> scoreAll (const V& v, const std::vector<Case>& cs)
{
    std::vector<std::future<Score>> f;
    for (const auto& c : cs) f.push_back (std::async (std::launch::async, [&v, &c] { return score (v, c); }));
    std::vector<Score> r;
    for (auto& x : f) r.push_back (x.get());
    return r;
}

static void report (const V& v, const std::vector<Case>& cs)
{
    const auto r = scoreAll (v, cs);
    for (size_t i = 0; i < cs.size(); ++i)
        std::printf ("  case %2zu (Gate %.0f Comp %.0f, %5.1f s): rms %.3f, median |d| %.3f, p95 %.3f dB | 10 ms windows median |d| %.3f\n", i,
                     cs[i].s[0], cs[i].s[1], cs[i].x.size() / FS, r[i].rms, r[i].med, r[i].p95, r[i].win);
}

int main (int argc, char** argv)
{
    if (argc < 2) { std::fprintf (stderr, "usage: rvox_fit rvox_targets.bin [check rvox_unseen.bin]\n"); return 2; }
    V v = RenaissanceVoxModule::rvoxVoicing;
    if (argc >= 4 && std::string (argv[2]) == "check") { report (v, load (argv[3])); return 0; }
    if (argc >= 9 && std::string (argv[2]) == "eval") // eval memCharge memRelease fastMin fastMax fastShape fastDepthShape
    {
        v.fastDepthShape = std::stof (argv[8]);
        v.memChargeSec = std::stof (argv[3]); v.memReleaseSec = std::stof (argv[4]);
        v.fastMinSec = std::stof (argv[5]); v.fastMaxSec = std::stof (argv[6]); v.fastShape = std::stof (argv[7]);
        report (v, load (argv[1])); return 0;
    }
    if (argc >= 4 && std::string (argv[2]) == "dump") // model gain dB per sample, case after case (float32)
    {
        std::ofstream out (argv[3], std::ios::binary);
        for (const auto& c : load (argv[1])) { const auto g = gainDb (v, c); out.write ((const char*) g.data(), (std::streamsize) (g.size() * 4)); }
        return 0;
    }
    const auto cs = load (argv[1]);
    report (v, cs);

    auto get = [] (const V& a)
    {
        return std::vector<double> { std::log (a.memChargeSec), std::log (a.memReleaseSec),
                                     std::log (a.fastMinSec), std::log (a.fastMaxSec), std::log (a.fastShape), std::log (a.fastDepthShape) };
    };
    auto put = [] (V a, const std::vector<double>& p)
    {
        a.memChargeSec = (float) std::exp (p[0]); a.memReleaseSec = (float) std::exp (p[1]);
        a.fastMinSec = (float) juce::jlimit (1.0e-6, 0.05, std::exp (p[2])); a.fastMaxSec = (float) juce::jlimit (1.0e-4, 2.0, std::exp (p[3]));
        a.fastShape = (float) juce::jlimit (0.1, 40.0, std::exp (p[4])); a.fastDepthShape = (float) juce::jlimit (0.01, 40.0, std::exp (p[5]));
        return a;
    };
    v = put (v, nelderMead ([&] (const std::vector<double>& p)
    {
        const auto r = scoreAll (put (v, p), cs);
        double s = 0; for (const auto& e : r) s += e.rms * e.rms;
        return std::sqrt (s / (double) r.size());
    }, get (v), 0.3, argc >= 3 ? std::atoi (argv[2]) : 300));
    report (v, cs);

    std::printf ("{\n    %.5ff, %.5ff,\n    %.6ff, %.5ff, %.4ff, %.4ff,\n    %.4ff\n}\n",
                 v.memChargeSec, v.memReleaseSec, v.fastMinSec, v.fastMaxSec, v.fastShape, v.fastDepthShape, v.gateReleaseSec);
    return 0;
}
