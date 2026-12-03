#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include <complex>
#include <cstring>
#include "Neve73Tables.h"
#include "VoxalistSignalLevel.h"

// "EQ 73" -- the Neve 1073 class-A preamp + EQ module, two voicings, black box only (Tools/N73Reference, 2026-11-30):
//   VNTG = IK T-RackS EQ-73 (AU aufx,Tr26,Ikmm), BTQ = Waves Scheps 73 (mono AU aufx,N73M,ksWV).
// VNTG has IK's surface: Line / Mic, Input (the preamp's drive: level and saturation), HPF, Low, Presence 360 Hz .. 7.2 kHz,
//   High 12 kHz (always in), each +-16 dB, EQ in/out, Phase, Output. Its path (measured): Input -> curve (Line: clean, a soft odd knee from
//   ~-14 dBFS, an asymmetric clip from ~0.85 peak; Mic: +3 dB and a knee from ~-29 dBFS) -> the preamp's 10 Hz resonant
//   high-pass -> EQ (a fixed EQ-in response, then HPF, Low, Mid, High in series; with Low in, two bells for IK's Low x High
//   interaction, up to ~1.4 dB around 0.4-1.5 kHz) -> an even term (sgn (y) x a low-passed y through a fixed filter: the same
//   dBc at every level, -56 .. -68 dBc H2 by frequency, H4 / H6 ~7 / 11 dB under H2 at 1 kHz; it follows the EQ) -> Output.
// BTQ has Scheps' surface:
//   PreAmp switch +10 L .. -20 L (line), -20 M .. -80 M (mic) in 5 dB steps: more distortion, not more level;
//   Drive (line into the mic amp): gain and heavy distortion, mic positions only; PreAmp on/off;
//   HPF 50 / 80 / 160 / 300 Hz (3rd order); Low shelf 35 / 60 / 110 / 220 Hz, Mid bell 360 Hz .. 10 kHz,
//   High shelf 12 kHz, each +-15 dB; EQ in/out; Phase (after the EQ); Input / Output -24..+12 dB (Link = inverse).
//
// Signal path (measured): Input -> PreAmp curve -> 10 Hz all-pass -> HPF, Low, Mid, High -> Phase -> Output.
// - The EQ sections are independent (combined settings = the product of the single ones, 0.00-0.08 dB) and
//   each was fitted per position and per 1.5 dB knot: mid = one bell (0.01-0.04 dB rms), low / high = a 3rd-order
//   rational in polynomial coefficients (<= 0.03 dB rms), HPF = 3rd-order high-pass x a first-order shelf
//   (0.01-0.06 dB rms). Between knots the fitted parameters interpolate linearly. Low and High at 0 dB are not
//   flat (as on the hardware: 110 Hz at 0 dips -0.9 dB near 400 Hz), so both have a real off.
// - PreAmp on rotates the low-end phase (a 3rd-order all-pass at 10 Hz, after the curve; magnitude flat).
// - The PreAmp curve is memoryless (harmonics identical from 31 Hz to 6 kHz).
// Runs at the rate prepare() gets, which the slot keeps at >= 176.4 kHz (its own FIR 4x / 2x, like EQ 1A).
class Neve73Module
{
public:
    static constexpr int numPreSteps = 20;                         // +10 L .. -20 L (0..6), -20 M .. -80 M (7..19)
    static constexpr int firstMicStep = 7;
    static constexpr std::array<double, 4> hpfHz { 50.0, 80.0, 160.0, 300.0 };
    static constexpr std::array<double, 4> lowHz { 35.0, 60.0, 110.0, 220.0 };
    static constexpr std::array<double, 7> midHz { 360.0, 700.0, 1600.0, 3200.0, 4800.0, 7200.0, 10000.0 };
    static constexpr double highHz = 12000.0;
    static constexpr int numVntgMids = 6; // IK has no 10 kHz
    static constexpr double btqGainRange = 15.0; // Low / Mid / High: Scheps +-15, VNTG +-16 (Neve73Tables::Vntg::gainRange)

    enum Voice { vntg = 0, btq = 1 };

    struct Settings
    {
        int voice = vntg;
        int mic = 0;         // VNTG: Line / Mic
        int pre = 2;         // BTQ: 0L
        int preOn = 1;
        int drive = 0;
        int hpf = 0;         // 0 = off, 1..4 = hpfHz
        int lowFreq = 3;     // 0 = off, 1..4 = lowHz (default 110 Hz)
        float lowGain = 0.0f;
        int midFreq = 2;     // index into midHz (default 1.6 kHz)
        float midGain = 0.0f;
        int highOn = 1;
        float highGain = 0.0f;
        int eqIn = 1;
        int phase = 0;

        bool operator== (const Settings& o) const noexcept { return std::memcmp (this, &o, sizeof (Settings)) == 0; }
    };

    // Drive works on the mic positions only (Scheps switches a line position to -20 M).
    static int effectivePre (const Settings& s) noexcept
    {
        const auto p = juce::jlimit (0, numPreSteps - 1, s.pre);
        return s.drive != 0 ? juce::jmax (firstMicStep, p) : p;
    }

    void prepare (double rate)
    {
        fs = rate;
        inGain.reset (fs, 0.02);
        outGain.reset (fs, 0.02);
        // The all-pass (3rd-order Butterworth phase at 10 Hz) and the curve's DC block are fixed.
        const auto g10 = std::tan (juce::MathConstants<double>::pi * 10.0 / fs);
        // VNTG's even term: the low-pass that gives it its sawtooth-like lean, and its fixed filter (strictly proper cubic in
        // s / (2 pi 1 kHz)): a biquad over (s^2 + q1 s + q0) and 1 / (s - rd).
        const auto ev = expOf (std::array<double, 6> { Neve73Tables::Vntg::evenF[0], Neve73Tables::Vntg::evenF[1], Neve73Tables::Vntg::evenF[2],
                                                       Neve73Tables::Vntg::evenF[3], Neve73Tables::Vntg::evenF[4], Neve73Tables::Vntg::evenF[5] });
        const auto t1k = std::tan (juce::MathConstants<double>::pi * 1000.0 / fs);
        const auto rd = realRoot (ev[3], ev[4], ev[5]), q1 = ev[3] + rd, q0 = ev[4] + rd * q1, wq = std::sqrt (q0);
        for (auto& c : channels)
        {
            c.evenLp.setG (std::tan (juce::MathConstants<double>::pi * juce::jmin (Neve73Tables::Vntg::evenLpHz, 0.45 * fs) / fs));
            c.even2.setAnalog (wq * t1k, q1 / wq, ev[0], ev[1] / wq, ev[2] / q0);
            c.even1.set (-rd * t1k, 0.0, -1.0 / rd);
            c.ap1.setG (g10);
            c.ap2.setAnalog (g10, 1.0, 1.0, -1.0, 1.0);
            c.dcBlock.setG (std::tan (juce::MathConstants<double>::pi * 5.0 / fs));
            c.coupling.setG (std::tan (juce::MathConstants<double>::pi * Neve73Tables::driveCouplingHz / fs));
        }
        tables(); // sampled once, off the audio thread
        built = false;
        reset();
    }

    void reset()
    {
        for (auto& c : channels) c.reset();
        inGain.setCurrentAndTargetValue (inGain.getTargetValue());
        outGain.setCurrentAndTargetValue (outGain.getTargetValue());
    }

    void setParameters (const Settings& s, float inputDb, float outputDb)
    {
        if (! built || ! (s == settings))
        {
            settings = s;
            build();
        }
        inGain.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-24.0f, 20.0f, inputDb)));
        outGain.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-24.0f, 12.0f, outputDb))
                                * (settings.phase != 0 ? -1.0 : 1.0));
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        if (settings.voice == vntg) { processVntg (buffer); return; }
        const int numChannels = juce::jmin (2, buffer.getNumChannels());
        const int n = buffer.getNumSamples();
        const bool pre = settings.preOn != 0, drive = pre && settings.drive != 0, eq = settings.eqIn != 0;
        const bool hpfOn = eq && settings.hpf > 0, lowOn = eq && settings.lowFreq > 0;
        const bool highOn = eq && settings.highOn != 0;
        const auto& stage = tables().stage[(size_t) (drive ? numPreSteps : effectivePre (settings))];
        const auto& rail = tables().rail;
        for (int i = 0; i < n; ++i)
        {
            const auto gi = inGain.getNextValue(), go = outGain.getNextValue();
            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto* x = buffer.getWritePointer (ch);
                auto& c = channels[(size_t) ch];
                double y = (double) x[i] * gi;
                if (pre)
                {
                    const auto d = stage.lookup (y) - y; // what the curve adds
                    if (drive)
                    {
                        // The coupling capacitor takes the pre-stage's DC off before the gain and the rail.
                        const auto u = driveGain * (y + (d - c.coupling.lowPass (d)));
                        const auto r = rail.lookup (u);
                        y = r - c.dcBlock.lowPass (r); // Drive's output loses its DC (5 Hz)
                    }
                    else
                    {
                        y += d - c.dcBlock.lowPass (d);
                    }
                    y = c.ap2.process (c.ap1.allPass (y));
                }
                if (hpfOn)  y = c.hpfShelf.process (c.hpf1.process (c.hpf2.process (y)));
                if (lowOn)  y = c.low1.process (c.low2.process (y));
                if (eq)     y = c.mid.process (y); // the 0 dB knot is exactly flat
                if (highOn) y = c.high1.process (c.high2.process (y));
                x[i] = (float) (y * go);
            }
        }
    }

    // VNTG: Input -> curve -> preamp low end -> EQ -> even term -> Output.
    void processVntg (juce::AudioBuffer<float>& buffer)
    {
        const int numChannels = juce::jmin (2, buffer.getNumChannels());
        const int n = buffer.getNumSamples();
        const bool eq = settings.eqIn != 0, hpfOn = eq && settings.hpf > 0, lowOn = eq && settings.lowFreq > 0;
        const auto& curve = tables().vntg[(size_t) (settings.mic != 0)];
        for (int i = 0; i < n; ++i)
        {
            const auto gi = inGain.getNextValue(), go = outGain.getNextValue();
            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto* x = buffer.getWritePointer (ch);
                auto& c = channels[(size_t) ch];
                auto y = c.pre1.process (c.pre2.process (curve.lookup ((double) x[i] * gi)));
                if (eq)
                {
                    y = c.eqLp.process (c.eqHi.process (c.eqLo1.process (c.eqLo2.process (y))));
                    if (hpfOn) y = c.hpfShelf.process (c.hpf1.process (c.hpf2.process (y)));
                    if (lowOn) y = c.low1.process (c.low2.process (y));
                    y = c.high1.process (c.high2.process (c.mid.process (y)));
                    if (lowOn) y = c.lh2.process (c.lh1.process (y));
                }
                const auto e = c.evenLp.lowPass (y);
                const auto d = c.even1.process (c.even2.process (y >= 0.0 ? e : -e));
                y += d - c.dcBlock.lowPass (d);
                x[i] = (float) (y * go);
            }
        }
    }

    // The EQ's analog response (dB) for these settings (Input / Output not included). Shared with the
    // card's screen and the validation.
    static double responseDb (const Settings& s, double hz)
    {
        if (s.eqIn == 0) return 0.0;
        const bool v = s.voice == vntg;
        const std::complex<double> sv (0.0, juce::MathConstants<double>::twoPi * hz);
        std::complex<double> h (1.0);
        if (v) // the fixed EQ-in response: a low part (3rd order) and a high part (a bell x a 2nd-order low-pass)
        {
            const auto e = expOf (Neve73Tables::Vntg::eqHigh); // wz, wp, Qz, Qp, K, wl, Ql
            h *= cubicRatio (expOf (Neve73Tables::Vntg::eqLow), sv / (juce::MathConstants<double>::twoPi * 30.0))
               * e[4] * (sv * sv + e[0] / e[2] * sv + e[0] * e[0]) / (sv * sv + e[1] / e[3] * sv + e[1] * e[1])
               * (e[5] * e[5]) / (sv * sv + e[5] / e[6] * sv + e[5] * e[5]);
        }
        if (s.hpf > 0)
        {
            const auto& p = hpfParams (s.voice, s.hpf);
            const auto w = sv / (juce::MathConstants<double>::twoPi * hpfHz[(size_t) juce::jlimit (1, 4, s.hpf) - 1]);
            const auto wb = juce::jmax (minShelfPole, std::exp (p[5]));
            h *= std::exp (p[0]) * w * w * w * (w + std::exp (p[4])) / ((w * w * w + std::exp (p[1]) * w * w + std::exp (p[2]) * w + std::exp (p[3])) * (w + wb));
        }
        if (s.lowFreq > 0)
        {
            const auto c = lowCoeffs (s.voice, s.lowFreq, s.lowGain);
            h *= cubicRatio (c, sv / (juce::MathConstants<double>::twoPi * lowHz[(size_t) juce::jlimit (1, 4, s.lowFreq) - 1]));
        }
        {
            const auto m = midParams (s.voice, s.midFreq, s.midGain);
            h *= m[4] * (sv * sv + m[0] / m[2] * sv + m[0] * m[0]) / (sv * sv + m[1] / m[3] * sv + m[1] * m[1]);
        }
        if (v || s.highOn != 0)
            h *= cubicRatio (highCoeffs (s.voice, s.highGain), sv / (juce::MathConstants<double>::twoPi * highHz));
        if (v && s.lowFreq > 0)
        {
            const auto b = lhBells (s);
            for (size_t k = 0; k < 2; ++k)
            {
                const auto a = std::pow (10.0, b[3 * k + 2] / 40.0), q = b[3 * k + 1];
                const auto w = sv / (juce::MathConstants<double>::twoPi * b[3 * k]);
                h *= (w * w + w * (a / q) + 1.0) / (w * w + w / (a * q) + 1.0);
            }
        }
        return 20.0 * std::log10 (std::abs (h) + 1.0e-12);
    }

    // The whole small-signal path (dB): VNTG adds its curve's slope at zero (Line / Mic) and the preamp's low end.
    static double linearDb (const Settings& s, double hz)
    {
        auto db = responseDb (s, hz);
        if (s.voice == vntg)
            db += 20.0 * std::log10 (vntgCurveValue (1.0e-4, s.mic != 0) / 1.0e-4)
                + 20.0 * std::log10 (std::abs (cubicRatio (expOf (Neve73Tables::Vntg::pre), std::complex<double> (0.0, hz / 10.0))));
        return db;
    }

    // A position's static curve, analytic (the tables sample it; the validation checks them against this).
    static double curveValue (double x, const Neve73Tables::Curve& k) noexcept
    {
        const auto ax = std::abs (x);
        return x + k.c * (std::pow (std::pow (ax, k.p1) + std::pow (k.e1, k.p1), 1.0 / k.p1) - k.e1)
                 + k.e * x * (1.0 - k.e2 / std::pow (std::pow (ax, k.p2) + std::pow (k.e2, k.p2), 1.0 / k.p2));
    }

    // VNTG's Line / Mic curve: the fitted slopes integrated (piecewise quadratic), each side on its own.
    static double vntgCurveValue (double x, bool mic) noexcept
    {
        namespace V = Neve73Tables::Vntg;
        const auto& s = x >= 0.0 ? (mic ? V::micUp : V::lineUp) : (mic ? V::micDown : V::lineDown);
        const auto ax = std::abs (x);
        double y = 0.0;
        for (int i = 0; i + 1 < V::numCurveKnots && ax > V::curveKnots[i]; ++i)
        {
            const auto k0 = V::curveKnots[i], k1 = V::curveKnots[i + 1], t = juce::jmin (ax, k1) - k0;
            y += t * (s[i] + 0.5 * (s[i + 1] - s[i]) * t / (k1 - k0));
        }
        constexpr int last = V::numCurveKnots - 1;
        y += s[last] * juce::jmax (0.0, ax - V::curveKnots[last]);
        return x >= 0.0 ? y : -y;
    }

    static double railValue (double u) noexcept
    {
        const auto a = u >= 0.0 ? Neve73Tables::driveAPlus : Neve73Tables::driveAMinus;
        return u / std::pow (1.0 + std::pow (std::abs (u / a), Neve73Tables::driveQ), 1.0 / Neve73Tables::driveQ);
    }

private:
    // ---- the PreAmp curves (Tools/N73Reference/nl_fit.py, drive_fit.py), sampled once ----
    // On a warped axis w = x / (|x| + scale), 4096 steps over -1..1: fine steps around zero where the knees
    // are (~1e-5 there), coarse where the curve is straight; linear in between, the end slope beyond.
    struct Table
    {
        static constexpr int size = 4096;
        std::array<float, size + 1> y {};
        double scale = 1.0, endSlope = 1.0, xEnd = 1.0;
        double xAt (int i) const noexcept
        {
            const auto w = juce::jlimit (-1.0 + 0.5 / size, 1.0 - 0.5 / size, -1.0 + 2.0 * i / size);
            return scale * w / (1.0 - std::abs (w));
        }
        template <typename Fn> void build (double s, Fn&& fn)
        {
            scale = s;
            for (int i = 0; i <= size; ++i)
                y[(size_t) i] = (float) fn (xAt (i));
            xEnd = scale * (1.0 - 0.5 / size) / (0.5 / size);
            const auto xPrev = scale * (1.0 - 2.0 / size) / (2.0 / size);
            endSlope = ((double) y[size] - (double) y[size - 1]) / (xEnd - xPrev);
        }
        double lookup (double x) const noexcept
        {
            const auto ax = std::abs (x);
            if (ax >= xEnd) // straight beyond the table (each side with its own end slope)
                return x > 0.0 ? (double) y[size] + endSlope * (x - xEnd) : (double) y[0] + endSlopeLow * (x + xEnd);
            // The cell from the warped axis, the blend in x (exact wherever the curve is straight).
            const auto i = juce::jlimit (0, size - 1, (int) ((x / (ax + scale) + 1.0) * (0.5 * size)));
            const auto x0 = xAt (i), x1 = xAt (i + 1);
            const auto f = (x - x0) / (x1 - x0);
            return (double) y[(size_t) i] + f * ((double) y[(size_t) i + 1] - (double) y[(size_t) i]);
        }
        double endSlopeLow = 1.0;
    };

    struct Tables
    {
        std::array<Table, numPreSteps + 1> stage; // the 20 steps, then Drive's pre-stage
        Table rail;
        std::array<Table, 2> vntg;                // VNTG Line, Mic
        Tables()
        {
            for (int k = 0; k <= numPreSteps; ++k)
            {
                const auto& cv = k < numPreSteps ? Neve73Tables::curves[k] : Neve73Tables::driveCurve;
                auto& t = stage[(size_t) k];
                t.build (0.02, [&cv] (double x) { return curveValue (x, cv); });
                t.endSlopeLow = 1.0 - cv.c + cv.e; // the curve's slope far below zero (1 + c + e far above)
                t.endSlope = 1.0 + cv.c + cv.e;
            }
            rail.build (0.35, [] (double u) { return railValue (u); });
            rail.endSlope = rail.endSlopeLow = 0.0;
            for (int m = 0; m < 2; ++m)
            {
                namespace V = Neve73Tables::Vntg;
                vntg[(size_t) m].build (0.2, [m] (double x) { return vntgCurveValue (x, m != 0); }); // knees at ~0.05 and ~0.85
                vntg[(size_t) m].endSlope = (m != 0 ? V::micUp : V::lineUp)[V::numCurveKnots - 1];
                vntg[(size_t) m].endSlopeLow = (m != 0 ? V::micDown : V::lineDown)[V::numCurveKnots - 1];
            }
        }
    };

    static const Tables& tables() noexcept { static const Tables t; return t; }

    double driveGain = 1.0;

    // ---- one-pole TPT (H = c1 HP + c0 LP in s / wc) ----
    struct OnePole
    {
        double G = 0.0, c0 = 1.0, c1 = 0.0, z = 0.0;
        void setG (double g) noexcept { G = g / (1.0 + g); }
        void set (double g, double newC1, double newC0) noexcept { setG (g); c1 = newC1; c0 = newC0; }
        void reset() noexcept { z = 0.0; }
        double lowPass (double x) noexcept { const auto v = (x - z) * G; const auto lp = v + z; z = lp + v; return lp; }
        double process (double x) noexcept { const auto lp = lowPass (x); return c1 * (x - lp) + c0 * lp; }
        double allPass (double x) noexcept { const auto lp = lowPass (x); return (x - lp) - lp; } // (s - 1) / (s + 1): +180 deg at DC, 0 above
    };

    // dcBlock (5 Hz): on what the curve adds in the normal positions (the linear path stays untouched), on
    // Drive's whole output (Scheps keeps that offset; a vocal chain should not), on VNTG's even term.
    // pre / eqLo / eqHi + eqLp: VNTG's preamp low end and fixed EQ-in response.
    struct Channel
    {
        OnePole ap1, dcBlock, coupling, hpf1, hpfShelf, low1, high1, pre1, eqLo1, evenLp, even1;
        TptSvf ap2, hpf2, low2, mid, high2, pre2, eqLo2, eqHi, eqLp, lh1, lh2, even2;
        void reset() noexcept
        {
            for (auto* f : { &ap1, &dcBlock, &coupling, &hpf1, &hpfShelf, &low1, &high1, &pre1, &eqLo1, &evenLp, &even1 }) f->reset();
            for (auto* f : { &ap2, &hpf2, &low2, &mid, &high2, &pre2, &eqLo2, &eqHi, &eqLp, &lh1, &lh2, &even2 }) f->reset();
        }
    };

    // ---- EQ parameters: knot interpolation ----
    // VNTG Low x High interaction: { f1, Q1, g1, f2, Q2, g2 } (Hz, Q, dB), gains bilinear in the Low / High gain knots.
    static std::array<double, 6> lhBells (const Settings& s) noexcept
    {
        namespace V = Neve73Tables::Vntg;
        const auto l = juce::jlimit (1, 4, s.lowFreq) - 1;
        const auto pos = [] (float g) { return (juce::jlimit (-16.0, 16.0, (double) g) + 16.0) / V::lhKnotStep; };
        const auto u = pos (s.lowGain), v = pos (s.highGain);
        const auto i = juce::jmin (V::numLhKnots - 2, (int) u), j = juce::jmin (V::numLhKnots - 2, (int) v);
        const auto a = u - i, b = v - j;
        std::array<double, 6> out { V::lhShape[l][0], V::lhShape[l][1], 0.0, V::lhShape[l][2], V::lhShape[l][3], 0.0 };
        for (int k = 0; k < 2; ++k)
            out[(size_t) (3 * k + 2)] = (1.0 - a) * (1.0 - b) * V::lhGain[l][i][j][k] + a * (1.0 - b) * V::lhGain[l][i + 1][j][k]
                                      + (1.0 - a) * b * V::lhGain[l][i][j + 1][k] + a * b * V::lhGain[l][i + 1][j + 1][k];
        return out;
    }

    static constexpr double minShelfPole = 1.0e-3; // the HPF shelf's pole fits to ~0: kept off DC

    // 21 knots over +-range: BTQ +-15 (Scheps), VNTG +-16 (IK).
    template <size_t N>
    static std::array<double, N> knot (const double (&table)[Neve73Tables::numKnots][N], float gainDb, double range) noexcept
    {
        const auto t = (juce::jlimit (-range, range, (double) gainDb) + range) / (0.1 * range);
        const auto i = juce::jmin (Neve73Tables::numKnots - 2, (int) t);
        const auto f = t - i;
        std::array<double, N> out {};
        for (size_t k = 0; k < N; ++k)
            out[k] = table[i][k] + f * (table[i + 1][k] - table[i][k]);
        return out;
    }

    template <size_t N>
    static std::array<double, N> expOf (std::array<double, N> c) noexcept { for (auto& v : c) v = std::exp (v); return c; }
    static std::array<double, 7> expOf (const double (&c)[7]) noexcept { std::array<double, 7> a {}; std::copy (c, c + 7, a.begin()); return expOf (a); }

    static std::array<double, 7> lowCoeffs (int voice, int lowFreq, float gainDb) noexcept
    {
        const auto i = juce::jlimit (1, 4, lowFreq) - 1;
        return expOf (voice == vntg ? knot (Neve73Tables::Vntg::low[i], gainDb, Neve73Tables::Vntg::gainRange)
                                    : knot (Neve73Tables::low[i], gainDb, btqGainRange));
    }

    static std::array<double, 7> highCoeffs (int voice, float gainDb) noexcept
    {
        return expOf (voice == vntg ? knot (Neve73Tables::Vntg::high, gainDb, Neve73Tables::Vntg::gainRange)
                                    : knot (Neve73Tables::high, gainDb, btqGainRange));
    }

    // { wz, wp, Qz, Qp, K }
    static std::array<double, 5> midParams (int voice, int midFreq, float gainDb) noexcept
    {
        return expOf (voice == vntg ? knot (Neve73Tables::Vntg::mid[juce::jlimit (0, numVntgMids - 1, midFreq)], gainDb, Neve73Tables::Vntg::gainRange)
                                    : knot (Neve73Tables::mid[juce::jlimit (0, 6, midFreq)], gainDb, btqGainRange));
    }

    // ln of { K, a2, a1, a0, wa, wb } for HPF position 1..4
    static const double (&hpfParams (int voice, int hpf) noexcept)[6]
    {
        const auto k = juce::jlimit (1, 4, hpf) - 1;
        return voice == vntg ? Neve73Tables::Vntg::hpf[k] : Neve73Tables::hpf[k];
    }

    static std::complex<double> cubicRatio (const std::array<double, 7>& c, std::complex<double> w) noexcept
    {
        return (((c[0] * w + c[1]) * w + c[2]) * w + c[3]) / (((w + c[4]) * w + c[5]) * w + c[6]);
    }

    // The negative real root of s^3 + a2 s^2 + a1 s + a0 (all coefficients > 0), bisection then Newton.
    static double realRoot (double a2, double a1, double a0) noexcept
    {
        const auto f = [&] (double s) { return ((s + a2) * s + a1) * s + a0; };
        double lo = -(1.0 + juce::jmax (a2, a1, a0)), hi = 0.0; // f (lo) < 0 < f (0)
        for (int it = 0; it < 60; ++it)
        {
            const auto m = 0.5 * (lo + hi);
            (f (m) < 0.0 ? lo : hi) = m;
        }
        auto s = 0.5 * (lo + hi);
        for (int it = 0; it < 3; ++it)
        {
            const auto d = (3.0 * s + 2.0 * a2) * s + a1;
            if (std::abs (d) > 1.0e-300) s -= f (s) / d;
        }
        return s;
    }

    // A fitted 3rd-order rational (c = b3, b2, b1, b0, a2, a1, a0 in s / w0) as a biquad + a first-order
    // section, prewarped at w0.
    void buildCubic (const std::array<double, 7>& c, double w0, TptSvf& bq, OnePole& fo)
    {
        const auto rd = realRoot (c[4], c[5], c[6]);
        const auto q1 = c[4] + rd, q0 = c[5] + rd * q1;                        // den = (s - rd) (s^2 + q1 s + q0)
        const auto rn = realRoot (c[1] / c[0], c[2] / c[0], c[3] / c[0]);
        const auto m1 = c[1] / c[0] + rn, m0 = c[2] / c[0] + rn * m1;          // num = b3 (s - rn) (s^2 + m1 s + m0)
        const auto t = std::tan (juce::jmin (0.49 * juce::MathConstants<double>::pi, 0.5 * w0 / fs));
        const auto wq = std::sqrt (juce::jmax (1.0e-12, q0));
        bq.setAnalog (wq * t, q1 / wq, c[0], c[0] * m1 / wq, c[0] * m0 / q0);
        fo.set (-rd * t, 1.0, rn / rd);                                        // (s + |rn|) / (s + |rd|)
    }

    void build()
    {
        // A voicing change starts the whole module from rest.
        if (settings.voice != builtVoice)
        {
            for (auto& c : channels) c.reset();
            builtVoice = settings.voice;
        }
        const bool v = settings.voice == vntg;
        // A section switching on starts from rest (its state is whatever it held when it went off).
        const bool hpfNow = settings.hpf > 0, lowNow = settings.lowFreq > 0, highNow = v || settings.highOn != 0;
        for (auto& c : channels)
        {
            if (hpfNow && ! hpfWasOn)   { c.hpf2.reset(); c.hpf1.reset(); c.hpfShelf.reset(); }
            if (lowNow && ! lowWasOn)   { c.low2.reset(); c.low1.reset(); c.lh1.reset(); c.lh2.reset(); }
            if (highNow && ! highWasOn) { c.high2.reset(); c.high1.reset(); }
            if (settings.drive != 0 && ! driveWasOn) c.coupling.reset();
        }
        hpfWasOn = hpfNow; lowWasOn = lowNow; highWasOn = highNow; driveWasOn = settings.drive != 0;
        built = true;
        driveGain = Neve73Tables::driveG0 * std::pow (10.0, 5.0 * (effectivePre (settings) - firstMicStep) / 20.0);
        const auto tp = juce::MathConstants<double>::twoPi;
        const auto tw = [this] (double w) { return std::tan (juce::jmin (0.49 * juce::MathConstants<double>::pi, 0.5 * w / fs)); };
        auto& c0 = channels[0];
        if (settings.hpf > 0)
        {
            const auto k = (size_t) juce::jlimit (1, 4, settings.hpf) - 1;
            const auto& p = hpfParams (settings.voice, settings.hpf);
            const auto t = tw (tp * hpfHz[k]);
            const auto a2 = std::exp (p[1]), a1 = std::exp (p[2]), a0 = std::exp (p[3]);
            const auto rd = realRoot (a2, a1, a0);
            const auto q1 = a2 + rd, q0 = a1 + rd * q1, wq = std::sqrt (q0);
            c0.hpf2.setAnalog (wq * t, q1 / wq, std::exp (p[0]), 0.0, 0.0);    // K s^2 / (s^2 + q1 s + q0)
            c0.hpf1.set (-rd * t, 1.0, 0.0);                                    // s / (s + |rd|)
            const auto wb = juce::jmax (minShelfPole, std::exp (p[5]));
            c0.hpfShelf.set (wb * t, 1.0, std::exp (p[4]) / wb);                // (s + wa) / (s + wb)
        }
        if (settings.lowFreq > 0)
            buildCubic (lowCoeffs (settings.voice, settings.lowFreq, settings.lowGain), tp * lowHz[(size_t) juce::jlimit (1, 4, settings.lowFreq) - 1], c0.low2, c0.low1);
        {
            const auto m = midParams (settings.voice, settings.midFreq, settings.midGain);
            const auto r = m[0] / m[1];
            c0.mid.setAnalog (tw (m[1]), 1.0 / m[3], m[4], m[4] * r / m[2], m[4] * r * r);
        }
        if (highNow)
            buildCubic (highCoeffs (settings.voice, settings.highGain), tp * highHz, c0.high2, c0.high1);
        if (v)
        {
            buildCubic (expOf (Neve73Tables::Vntg::pre), tp * 10.0, c0.pre2, c0.pre1);
            buildCubic (expOf (Neve73Tables::Vntg::eqLow), tp * 30.0, c0.eqLo2, c0.eqLo1);
            const auto e = expOf (Neve73Tables::Vntg::eqHigh); // wz, wp, Qz, Qp, K, wl, Ql
            const auto r = e[0] / e[1];
            c0.eqHi.setAnalog (tw (e[1]), 1.0 / e[3], e[4], e[4] * r / e[2], e[4] * r * r);
            c0.eqLp.setAnalog (tw (e[5]), 1.0 / e[6], 0.0, 0.0, 1.0);
            if (lowNow)
            {
                const auto b = lhBells (settings);
                c0.lh1.set (TptSvf::Mode::bell, fs, b[0], b[1], b[2]);
                c0.lh2.set (TptSvf::Mode::bell, fs, b[3], b[4], b[5]);
            }
        }

        auto& c1 = channels[1];
        for (auto svf : { &Channel::hpf2, &Channel::low2, &Channel::mid, &Channel::high2, &Channel::pre2, &Channel::eqLo2, &Channel::eqHi, &Channel::eqLp, &Channel::lh1, &Channel::lh2 })
            (c1.*svf).copyCoefficients (c0.*svf);
        for (auto pair : { &Channel::hpf1, &Channel::hpfShelf, &Channel::low1, &Channel::high1, &Channel::pre1, &Channel::eqLo1 })
        {
            (c1.*pair).G = (c0.*pair).G; (c1.*pair).c0 = (c0.*pair).c0; (c1.*pair).c1 = (c0.*pair).c1;
        }
    }

    double fs = 192000.0;
    Settings settings;
    bool built = false, hpfWasOn = false, lowWasOn = false, highWasOn = false, driveWasOn = false;
    int builtVoice = -1;
    std::array<Channel, 2> channels {};
    juce::SmoothedValue<double> inGain { 1.0 }, outGain { 1.0 };
};
