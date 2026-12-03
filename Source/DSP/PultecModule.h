#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include <complex>
#include <cstring>

// "EQ 1A" -- passive program equaliser after the Pulse Techniques EQP-1A: the passive LC/RC
// network (low boost + low atten at 20/30/60/100 Hz, resonant high boost at 3..16 kHz with
// Bandwidth, high atten shelf at 5/10/20 kHz), the unit around it and its tube make-up stage.
//
// Topology: the EQP-1A network as drawn by A. Barrera, "Pultec EQP-1A Modeling with Wave Digital
// Filters" (UPF master thesis 2023, CC BY 4.0, zenodo.org/records/8382764, fig. 8b), which follows the
// Pulse Techniques EQP-1R drawing. R2 fits to 0, so the output is node 4.
//
// Two voicings, every value fitted to black-box renders (Tools/PultecReference, 2026-11-29, 191 settings):
//   VINTAGE = Waves PuigTec EQP1A (Jack Joseph Puig's vintage units): magnitude median 0.07 / worst 0.40 dB rms.
//             Gentler high boost (sharp max +14.7 dB), more cut at the bottom, a +0.3 dB bump near 5 kHz,
//             no low-end roll-off; a dirtier tube (H2 -58.5 / H3 -62.8 dBc at -18 dBFS RMS, saturating), the
//             same at every frequency (2026-11-30 clean re-measure: the earlier low-end "iron" was a probe artifact).
//   MODERN  = IK T-RackS EQP-1A: median 0.07 / worst 0.18 dB rms; the closer of the two to Sound On Sound's
//             bench plots of the 2019 Pulse Techniques reissue (high boost / atten maxima). Low-end roll-off
//             (-1.8 dB at 20 Hz), clean tube (H2 -68.3 / H3 -82.1 dBc at -18 dBFS RMS).
// Both pot-law sets come out audio taper on the low Boost / Atten and near linear on the high dials, as on
// the EQP-1R drawing.
//
// The network runs as a nodal (trapezoidal) solve at the rate prepare() gets, which the slot keeps at
// >= 176.4 kHz: the bilinear map cramps the top octave by up to 1.4 dB at 96 kHz but < 0.5 dB there.
// The LC branch is prewarped in both centre and slope (bandwidth), the atten capacitor at 0.75 x its
// selected frequency.
class PultecModule
{
public:
    static constexpr std::array<int, 4> lowFreqHz { 20, 30, 60, 100 };
    static constexpr std::array<int, 7> highFreqKHz { 3, 4, 5, 8, 10, 12, 16 };
    static constexpr std::array<int, 3> attenSelKHz { 5, 10, 20 };
    enum Voice { vintage = 0, modern = 1 };

    struct Settings
    {
        int voice = vintage;
        int lowFreq = 1;          // index into lowFreqHz
        float lowBoost = 0.0f;    // 0..10, as on the panel
        float lowAtten = 0.0f;
        int highFreq = 5;         // index into highFreqKHz
        float highBoost = 0.0f;
        float bandwidth = 10.0f;  // 0 = sharp .. 10 = broad
        int attenSel = 1;         // index into attenSelKHz
        float highAtten = 0.0f;

        // Bitwise: any change at all rebuilds (4-byte members, no padding).
        bool operator== (const Settings& o) const noexcept { return std::memcmp (this, &o, sizeof (Settings)) == 0; }
    };

    void prepare (double rate)
    {
        fs = rate;
        tubeTableFor (vintage); tubeTableFor (modern); // built once, off the audio thread
        outputGain.reset (fs, 0.02);
        built = false;
        builtVoice = -1;
        reset();
    }

    void reset()
    {
        for (auto& c : channels) c = {};
        hp2.reset(); hp1.reset(); topLift.reset(); bell.reset();
        outputGain.setCurrentAndTargetValue (outputGain.getTargetValue());
    }

    void setParameters (const Settings& s, float outputDb)
    {
        if (! built || ! (s == settings))
        {
            settings = s;
            build();
        }
        outputGain.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-15.0f, 15.0f, outputDb)));
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int numChannels = juce::jmin (2, buffer.getNumChannels());
        const int n = buffer.getNumSamples();
        for (int i = 0; i < n; ++i)
        {
            const auto g = outputGain.getNextValue();
            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto* x = buffer.getWritePointer (ch);
                auto& st = channels[(size_t) ch];
                auto y = solve (st, (double) x[i]) * flatScale;
                y = tubeTableFor (settings.voice).process (y);
                y = bell.process (topLift.process (hp1.process (hp2.process (y, ch), ch), ch), ch);
                x[i] = (float) (y * g);
            }
        }
    }

    // The analog response (dB) of these settings, network + the unit's own filters, 0 dB flat at 1 kHz.
    // Shared with the card's screen and the validation.
    static double responseDb (const Settings& s, double hz)
    {
        const auto& v = voicingFor (s.voice);
        const std::complex<double> j (0.0, 1.0);
        const auto sv = j * juce::MathConstants<double>::twoPi * hz;
        const auto e = elementsFor (s);
        const auto par = [] (std::complex<double> a, std::complex<double> b) { return a * b / (a + b); };
        const auto zlc = 1.0 / (sv * e.c1) + sv * e.l1 + e.rq;
        const auto za = e.ra1 + par (e.ra2, zlc);
        const auto zhc = e.rh1 + par (e.rh2, v.r1 + 1.0 / (sv * e.chf));
        const auto zb = par (e.rlc, 1.0 / (sv * e.cc));
        const auto z5 = par (e.rlb, 1.0 / (sv * e.cb));
        const auto zs = zb + r3;
        const auto zp = par (zhc, zs);
        const auto v5 = z5 / (za + zp + z5), v2 = (zp + z5) / (za + zp + z5);
        const auto h = (v5 + (v2 - v5) * r3 / zs) * flatScaleFor (v);
        const auto& c = v.chassis;
        const auto tp = juce::MathConstants<double>::twoPi;
        const auto w0 = tp * c.hpHz, w1 = tp * c.hp1Hz, wl = tp * c.liftHz, wb = tp * c.bellHz;
        const auto unit = sv * sv / (sv * sv + sv * w0 / c.hpQ + w0 * w0) * sv / (sv + w1)
                        * (sv / wl * c.liftGain + 1.0) / (sv / wl + 1.0)
                        * (sv * sv + sv * wb / c.bellQ * c.bellGain + wb * wb) / (sv * sv + sv * wb / c.bellQ + wb * wb);
        return 20.0 * std::log10 (std::abs (h * unit) + 1.0e-12);
    }

    // The voicing's static tube curve (also used by the validation).
    static double tube (double x, int voice) noexcept { return tube (x, voicingFor (voice).tube); }

private:
    using Law = std::array<double, 11>; // pot fraction at knob 0, 1, .. 10
    struct Chassis { double hpHz, hpQ, hp1Hz, liftHz, liftGain, bellHz, bellQ, bellGain; };
    // x + a2 x^2 / (1 + (x/k2)^2)^s2 + a3 x^3 / (1 + (x/k3)^2)^s3 + a5 x^5, straight beyond +-knee.
    struct Tube { double a2, k2, s2, a3, k3, s3, a5, knee; };
    struct Voicing
    {
        double rHB, rQ, rOff, rHC, r1, rLC, rLB;
        std::array<double, 7> c1, l1;
        std::array<double, 3> chf;
        std::array<double, 4> cc, cb; // low atten / low boost capacitors
        Law lowBoost, lowAtten, highBoost, highAtten, bandwidth;
        Chassis chassis;
        Tube tube;
    };

    // Per channel: the nodal model's physical state (capacitor voltages, inductor current).
    struct State { double vc1 = 0, vl1 = 0, ilc = 0, vchf = 0, ihf = 0, vcc = 0, icc = 0, vcb = 0, icb = 0; };

    // ---- fitted constants (Tools/PultecReference: pultec_fit.py, tube_fit.py) ----
    static constexpr double r3 = 10000.0, eps = 1.0e-3;

    static const Voicing& voicingFor (int voice) noexcept
    {
        // Waves PuigTec EQP1A (aufx,P1AM,ksWV).
        static constexpr Voicing vintageVoicing {
            2972.18, 854.01, 359.663, 275.016, 47.5791, 81452.1, 3143.67,
            { 5.13455e-08, 5.04793e-08, 2.69367e-08, 2.13492e-08, 2.13372e-08, 1.43442e-08, 5.24261e-09 },
            { 0.047837, 0.0267037, 0.0331386, 0.0172156, 0.0111438, 0.0114139, 0.0187532 },
            { 7.97927e-07, 3.95977e-07, 1.9139e-07 },
            { 8.9333e-08, 5.52469e-08, 2.21648e-08, 1.19239e-08 },
            { 6.19072e-06, 3.08547e-06, 1.60424e-06, 9.37944e-07 },
            { 0.0, 0.00041, 0.00738, 0.01630, 0.03805, 0.09348, 0.17335, 0.34718, 0.58091, 0.78961, 1.0 },
            { 0.0, 0.00213, 0.00247, 0.00822, 0.02102, 0.05659, 0.12845, 0.23643, 0.44811, 0.69139, 1.0 },
            { 0.0, 0.10232, 0.16517, 0.29023, 0.37958, 0.47902, 0.59530, 0.68423, 0.79404, 0.87811, 1.0 },
            { 0.0, 0.00001, 0.20061, 0.26385, 0.35392, 0.46639, 0.57649, 0.68920, 0.79870, 0.88383, 1.0 },
            { 0.0, 0.05352, 0.19663, 0.27752, 0.36452, 0.50864, 0.56387, 0.68519, 0.77468, 0.87405, 1.0 },
            { 1.0, 1.0, 0.5, 40000.0, 1.005, 4873.27, 0.456365, 1.03385 },
            { 0.0142572, 0.383897, 0.234429, -0.984397, 0.0389407, 0.632666, 0.0, 8.0 } };
        // IK T-RackS EQP-1A (aufx,Tr09,Ikmm). Tube: IK keeps expanding above +-1.5 (+6 dBFS RMS in -> +12 dB out); not here.
        static constexpr Voicing modernVoicing {
            5781.02, 1280.6, 29.2352, 526.397, 44.3885, 79061.8, 6174.72,
            { 2.56665e-08, 2.563e-08, 1.70219e-08, 1.70348e-08, 1.15128e-08, 1.16478e-08, 5.6417e-09 },
            { 0.10333, 0.0600314, 0.0605489, 0.0312443, 0.0318056, 0.0146754, 0.0158377 },
            { 3.5095e-07, 1.69166e-07, 8.71592e-08 },
            { 1.14839e-07, 5.43676e-08, 2.5663e-08, 1.74868e-08 },
            { 3.74186e-06, 1.69684e-06, 7.92264e-07, 5.54988e-07 },
            { 0.0, 0.00007, 0.00255, 0.01596, 0.04474, 0.09547, 0.17646, 0.29561, 0.46036, 0.70091, 1.0 },
            { 0.0, 0.0, 0.00305, 0.01838, 0.05134, 0.10831, 0.19660, 0.32392, 0.49496, 0.72509, 1.0 },
            { 0.0, 0.11145, 0.20733, 0.30622, 0.40245, 0.50416, 0.60032, 0.70203, 0.80118, 0.90072, 1.0 },
            { 0.0, 0.09081, 0.19511, 0.29464, 0.39476, 0.49570, 0.59475, 0.69434, 0.79570, 0.89845, 1.0 },
            { 0.0, 0.09704, 0.19758, 0.29742, 0.39496, 0.49228, 0.59375, 0.69282, 0.79370, 0.89187, 1.0 },
            { 9.22095, 1.35189, 20.4628, 22477.2, 1.06227, 5000.0, 0.7, 1.0 },
            { 0.0043369, 1.0e9, 0.0, 0.00978561, 1.0e9, 0.0, 0.00143498, 1.5 } };
        return voice == vintage ? vintageVoicing : modernVoicing;
    }

    static double tube (double x, const Tube& t) noexcept
    {
        const auto xc = juce::jlimit (-t.knee, t.knee, x);
        const auto x2 = xc * xc;
        const auto q2 = x2 / (t.k2 * t.k2), q3 = x2 / (t.k3 * t.k3);
        const auto w2 = t.s2 <= 0.0 ? 1.0 : std::pow (1.0 + q2, -t.s2);
        const auto w3 = t.s3 <= 0.0 ? 1.0 : std::pow (1.0 + q3, -t.s3);
        const auto y = xc + t.a2 * x2 * w2 + t.a3 * x2 * xc * w3 + t.a5 * x2 * x2 * xc;
        // d/dx of a x^n (1 + x^2/k^2)^-s = a x^(n-1) w (n - 2 s q / (1 + q))
        const auto slope = 1.0 + t.a2 * xc * w2 * (2.0 - 2.0 * t.s2 * q2 / (1.0 + q2))
                         + t.a3 * x2 * w3 * (3.0 - 2.0 * t.s3 * q3 / (1.0 + q3)) + 5.0 * t.a5 * x2 * x2;
        return y + slope * (x - xc);
    }

    // The tube curve as a table (the analog curve costs two pow() per sample): 8192 steps over +-knee,
    // linear in between, straight beyond with the curve's own end slopes.
    struct TubeTable
    {
        static constexpr int size = 8192;
        std::array<float, size + 1> g {}; // curve - x
        double knee = 1.0, scale = 1.0;
        explicit TubeTable (const Tube& t) : knee (t.knee), scale (size / (2.0 * t.knee))
        {
            for (int i = 0; i <= size; ++i)
            {
                const auto x = -knee + i / scale;
                g[(size_t) i] = (float) (tube (x, t) - x);
            }
        }
        double process (double x) const noexcept
        {
            const auto pos = (juce::jlimit (-knee, knee, x) + knee) * scale;
            const auto i = juce::jmin (size - 1, (int) pos);
            const auto f = pos - i;
            const auto gi = (double) g[(size_t) i] + f * ((double) g[(size_t) i + 1] - (double) g[(size_t) i]);
            const auto end = x > knee ? (double) (g[size] - g[size - 1]) * scale * (x - knee)
                           : x < -knee ? (double) (g[1] - g[0]) * scale * (x + knee) : 0.0;
            return x + gi + end;
        }
    };

    static const TubeTable& tubeTableFor (int voice) noexcept
    {
        static const TubeTable vintageTable { voicingFor (vintage).tube }, modernTable { voicingFor (modern).tube };
        return voice == vintage ? vintageTable : modernTable;
    }

    static double law (const Law& t, float knob) noexcept
    {
        const auto k = juce::jlimit (0.0, 10.0, (double) knob);
        const auto i = juce::jmin (9, (int) k);
        return t[(size_t) i] + (k - i) * (t[(size_t) i + 1] - t[(size_t) i]);
    }

    struct Elements { double ra1, ra2, rq, rh1, rh2, rlc, rlb, c1, l1, chf, cc, cb; };

    static Elements elementsFor (const Settings& s) noexcept
    {
        const auto& v = voicingFor (s.voice);
        const auto hb = law (v.highBoost, s.highBoost), ha = law (v.highAtten, s.highAtten);
        const auto kh = (size_t) juce::jlimit (0, 6, s.highFreq), ka = (size_t) juce::jlimit (0, 2, s.attenSel);
        const auto kl = (size_t) juce::jlimit (0, 3, s.lowFreq);
        return { (1.0 - hb) * v.rHB + eps, hb * v.rHB + eps, law (v.bandwidth, s.bandwidth) * v.rQ + v.rOff,
                 (1.0 - ha) * v.rHC + eps, ha * v.rHC + eps,
                 law (v.lowAtten, s.lowAtten) * v.rLC + eps, law (v.lowBoost, s.lowBoost) * v.rLB + eps,
                 v.c1[kh], v.l1[kh], v.chf[ka], v.cc[kl], v.cb[kl] };
    }

    // 1 / the flat network's (resistive) gain: all pots at 0 short the reactive branches.
    static double flatScaleFor (const Voicing& v) noexcept
    {
        const auto rp = (v.rHC + eps) * (eps + r3) / (v.rHC + eps + eps + r3); // node 2 -> 5 (atten leg || series path)
        const auto v5 = eps / (v.rHB + eps + eps + rp + eps);                  // eps: the boost pot at 0 (node 5 -> ground)
        const auto v2 = (rp + eps) / (v.rHB + eps + eps + rp + eps);
        return 1.0 / (v5 + (v2 - v5) * r3 / (eps + r3));
    }

    // Trapezoidal nodal model. Nodes 0..4 = n1, n2, n3, n4 (out), n5. Reactive branches are Thevenin
    // sources (R, E) rebuilt every sample from the physical state (capacitor voltage, inductor current).

    void build()
    {
        built = true;
        const auto& v = voicingFor (settings.voice);
        if (builtVoice != settings.voice)
        {
            // The unit around the network follows the voicing.
            builtVoice = settings.voice;
            const auto& c = v.chassis;
            hp2.setHighPass (fs, c.hpHz, c.hpQ);
            hp1.setFirstOrder (fs, c.hp1Hz, 0.0, 1.0);             // s / (s + w)
            topLift.setFirstOrder (fs, c.liftHz, 1.0, c.liftGain); // (g s / w + 1) / (s / w + 1)
            bell.setBell (fs, c.bellHz, c.bellQ, c.bellGain);
            flatScale = flatScaleFor (v);
        }
        const auto e = elementsFor (settings);
        const auto twoFs = 2.0 * fs;
        // LC: resonate where the analog branch does, with its reactance slope (bandwidth) there.
        const auto fLc = 1.0 / (juce::MathConstants<double>::twoPi * std::sqrt (e.l1 * e.c1));
        const auto x0 = juce::jmin (1.45, juce::MathConstants<double>::pi * fLc / fs);
        const auto wa = twoFs * std::tan (x0);
        const auto l1 = e.l1 * std::cos (x0) * std::cos (x0);
        const auto c1 = 1.0 / (wa * wa * l1);
        const auto xw = juce::jmin (1.45, juce::MathConstants<double>::pi * 0.75 * attenSelKHz[(size_t) juce::jlimit (0, 2, settings.attenSel)] * 1000.0 / fs);
        const auto chf = e.chf * xw / std::tan (xw);

        rc1 = 1.0 / (twoFs * c1); rl1 = twoFs * l1; rchf = 1.0 / (twoFs * chf);
        rcc = 1.0 / (twoFs * e.cc); rcb = 1.0 / (twoFs * e.cb);
        ga1 = 1.0 / e.ra1;
        glc = 1.0 / (rc1 + rl1 + e.rq);
        ghc = 1.0 / (v.r1 + rchf);
        gcc = 1.0 / rcc; gcb = 1.0 / rcb;

        const auto ga2 = 1.0 / e.ra2, gh1 = 1.0 / e.rh1, gh2 = 1.0 / e.rh2, glr = 1.0 / e.rlc, g3 = 1.0 / r3, gbr = 1.0 / e.rlb;
        double m[5][5] {};
        const auto link = [&m] (int a, int b, double g) { m[a][a] += g; m[b][b] += g; m[a][b] -= g; m[b][a] -= g; };
        m[0][0] += ga1;                      // in -> n1
        link (0, 1, ga2 + glc);              // boost pot lower half || LC branch
        link (1, 2, gh1);                    // atten pot, upper part
        link (2, 4, gh2 + ghc);              // atten pot lower part || R1 + C
        link (1, 3, glr + gcc);              // low atten pot || its capacitor
        link (3, 4, g3);                     // R3
        m[4][4] += gbr + gcb;                // low boost pot || its capacitor, to ground

        // Gauss-Jordan inverse (the matrix is symmetric positive definite).
        double inv[5][5] {};
        for (int r = 0; r < 5; ++r) inv[r][r] = 1.0;
        for (int p = 0; p < 5; ++p)
        {
            const auto d = 1.0 / m[p][p];
            for (int c = 0; c < 5; ++c) { m[p][c] *= d; inv[p][c] *= d; }
            for (int r = 0; r < 5; ++r)
            {
                if (r == p) continue;
                const auto f = m[r][p];
                for (int c = 0; c < 5; ++c) { m[r][c] -= f * m[p][c]; inv[r][c] -= f * inv[p][c]; }
            }
        }
        for (int r = 0; r < 5; ++r)
            for (int c = 0; c < 5; ++c)
                gInv[(size_t) (r * 5 + c)] = inv[r][c];
    }

    double solve (State& st, double vin) noexcept
    {
        // Thevenin voltages from last sample's state (current direction: first node -> second).
        const auto elc = (st.vc1 + rc1 * st.ilc) - (rl1 * st.ilc + st.vl1);
        const auto ehf = st.vchf + rchf * st.ihf;
        const auto ecc = st.vcc + rcc * st.icc;
        const auto ecb = st.vcb + rcb * st.icb;
        const std::array<double, 5> rhs { ga1 * vin + glc * elc, -glc * elc + gcc * ecc, ghc * ehf, -gcc * ecc, -ghc * ehf + gcb * ecb };
        std::array<double, 5> v {};
        for (size_t r = 0; r < 5; ++r)
            v[r] = gInv[r * 5] * rhs[0] + gInv[r * 5 + 1] * rhs[1] + gInv[r * 5 + 2] * rhs[2] + gInv[r * 5 + 3] * rhs[3] + gInv[r * 5 + 4] * rhs[4];

        // Capacitor: v = Rc i + (v_prev + Rc i_prev). Inductor: v = Rl i - (Rl i_prev + v_prev).
        const auto ec1 = st.vc1 + rc1 * st.ilc, el1 = -(rl1 * st.ilc + st.vl1);
        const auto ilc = glc * (v[0] - v[1] - elc);
        st.vc1 = rc1 * ilc + ec1; st.vl1 = rl1 * ilc + el1; st.ilc = ilc;
        st.ihf = ghc * (v[2] - v[4] - ehf); st.vchf = rchf * st.ihf + ehf;
        st.icc = gcc * (v[1] - v[3] - ecc); st.vcc = rcc * st.icc + ecc;
        st.icb = gcb * (v[4] - ecb);        st.vcb = rcb * st.icb + ecb;
        return v[3];
    }

    struct OnePoleSection
    {
        double b0 = 1, b1 = 0, a1 = 0;
        std::array<double, 2> z {};
        // (gs s / w + gd) / (s / w + 1), bilinear with the corner prewarped.
        void setFirstOrder (double rate, double hz, double gd, double gs)
        {
            const auto k = 1.0 / std::tan (juce::MathConstants<double>::pi * juce::jmin (hz, 0.45 * rate) / rate);
            const auto a0 = 1.0 + k;
            b0 = (gd + gs * k) / a0; b1 = (gd - gs * k) / a0; a1 = (1.0 - k) / a0;
        }
        void reset() { z = {}; }
        double process (double x, int ch) noexcept
        {
            const auto y = b0 * x + z[(size_t) ch];
            z[(size_t) ch] = b1 * x - a1 * y;
            return y;
        }
    };

    struct BiquadSection
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        std::array<std::array<double, 2>, 2> z {};
        // Analog prototypes in s / w, bilinear with w prewarped: n2 s^2 + n1 s + n0 over s^2 + s / q + 1.
        void set (double rate, double hz, double q, double n2, double n1, double n0)
        {
            const auto k = std::tan (juce::MathConstants<double>::pi * juce::jmin (hz, 0.45 * rate) / rate);
            const auto a0 = 1.0 + k / q + k * k;
            b0 = (n2 + n1 * k + n0 * k * k) / a0; b1 = 2.0 * (n0 * k * k - n2) / a0; b2 = (n2 - n1 * k + n0 * k * k) / a0;
            a1 = 2.0 * (k * k - 1.0) / a0; a2 = (1.0 - k / q + k * k) / a0;
        }
        void setHighPass (double rate, double hz, double q) { set (rate, hz, q, 1.0, 0.0, 0.0); }
        void setBell (double rate, double hz, double q, double g) { set (rate, hz, q, 1.0, g / q, 1.0); }
        void reset() { z = {}; }
        double process (double x, int ch) noexcept
        {
            auto& s = z[(size_t) ch];
            const auto y = b0 * x + s[0];
            s[0] = b1 * x - a1 * y + s[1];
            s[1] = b2 * x - a2 * y;
            return y;
        }
    };

    double fs = 192000.0;
    Settings settings;
    bool built = false;
    int builtVoice = -1;
    std::array<double, 25> gInv {};
    double rc1 = 0, rl1 = 0, rchf = 0, rcc = 0, rcb = 0, ga1 = 0, glc = 0, ghc = 0, gcc = 0, gcb = 0;
    double flatScale = 1.0;
    std::array<State, 2> channels {};
    BiquadSection hp2, bell;
    OnePoleSection hp1, topLift;
    juce::SmoothedValue<double> outputGain { 1.0 };
};
