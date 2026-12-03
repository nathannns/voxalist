#include <JuceHeader.h>
#include <iostream>
#include <cmath>
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    int failures = 0;

    void check (bool cond, const juce::String& message)
    {
        if (! cond)
        {
            std::cerr << "[FAIL] " << message << "\n";
            ++failures;
        }
        else
        {
            std::cout << "[PASS] " << message << "\n";
        }
    }

    float measureSineGainDb (std::function<void (juce::AudioBuffer<float>&)> runFn,
                             double sr, float freqHz, float amp)
    {
        const int settleBlocks = 14;
        const int measureBlocks = 12;
        const int blockSize = 256;
        juce::AudioBuffer<float> buf (2, blockSize);
        double phase = 0.0;
        const double inc = juce::MathConstants<double>::twoPi * (double) freqHz / sr;

        double inSq = 0.0, outSq = 0.0;
        for (int b = 0; b < settleBlocks + measureBlocks; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = amp * (float) std::sin (phase);
                phase += inc;
                buf.setSample (0, i, s);
                buf.setSample (1, i, s);
                if (b >= settleBlocks)
                {
                    inSq += (double) s * (double) s;
                }
            }
            runFn (buf);
            if (b >= settleBlocks)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double y = buf.getSample (0, i);
                    outSq += y * y;
                }
            }
        }
        return 10.0f * std::log10 ((float) ((outSq + 1.0e-20) / (inSq + 1.0e-20)));
    }

    // Steady-state DFT over a whole number of cycles of every input tone, after `settleSec`.
    // Returns the amplitude at each frequency in `probeHz` (channel 0).
    std::vector<double> toneAmplitudes (std::function<void (juce::AudioBuffer<float>&)> runFn, double sr,
                                        const std::vector<std::pair<double, float>>& tones,
                                        const std::vector<double>& probeHz, double settleSec = 1.0)
    {
        const int blockSize = 256;
        const auto settle = (long) (settleSec * sr);
        const auto window = (size_t) sr; // 1 s: integer cycles for every whole-Hz tone
        juce::AudioBuffer<float> buf (2, blockSize);
        std::vector<double> y;
        y.reserve (window);
        long n = 0;
        while (y.size() < window)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                double s = 0.0;
                for (const auto& t : tones)
                {
                    s += t.second * std::sin (juce::MathConstants<double>::twoPi * t.first * (double) (n + i) / sr);
                }
                buf.setSample (0, i, (float) s);
                buf.setSample (1, i, (float) s);
            }
            runFn (buf);
            for (int i = 0; i < blockSize && y.size() < window; ++i)
            {
                if (n + i >= settle)
                {
                    y.push_back (buf.getSample (0, i));
                }
            }
            n += blockSize;
        }
        std::vector<double> out;
        for (const auto f : probeHz)
        {
            double re = 0.0, im = 0.0;
            for (size_t i = 0; i < y.size(); ++i)
            {
                const auto a = juce::MathConstants<double>::twoPi * f * (double) i / sr;
                re += y[i] * std::cos (a);
                im += y[i] * std::sin (a);
            }
            out.push_back (2.0 * std::hypot (re, im) / (double) y.size());
        }
        return out;
    }

    struct ToneStats { double gainDb, thdPct, h2Dbc, h3Dbc; };

    ToneStats sineStats (std::function<void (juce::AudioBuffer<float>&)> runFn, double sr, double freqHz, float amp)
    {
        std::vector<double> probe;
        for (int k = 1; k * freqHz < 0.5 * sr; ++k)
        {
            probe.push_back (k * freqHz);
        }
        const auto a = toneAmplitudes (runFn, sr, { { freqHz, amp } }, probe);
        double harm = 0.0;
        for (size_t k = 1; k < a.size(); ++k)
        {
            harm += a[k] * a[k];
        }
        const auto dbc = [&] (size_t k) { return k < a.size() ? 20.0 * std::log10 (a[k] / a[0] + 1.0e-12) : -240.0; };
        return { 20.0 * std::log10 (a[0] / amp), 100.0 * std::sqrt (harm) / a[0], dbc (1), dbc (2) };
    }

    // 0 dBFS sine peak = +22 dBu (VoxalistSignalLevel contract).
    float peakForDbu (double dBu) { return (float) std::pow (10.0, (dBu - 22.0) / 20.0); }

    // One processor running a single module in slot 1 (ceiling off), with plain-value overrides.
    void loadSingleSlot (VoxalistAudioProcessor& proc, VoxalistRack::ModuleType type,
                         std::initializer_list<std::pair<const char*, float>> overrides)
    {
        for (int s = 0; s < VoxalistRack::numSlots; ++s) proc.clearSlot (s);
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterCeiling", 0.0f);
        proc.setSlotModuleType (0, type);
        for (const auto& kv : overrides)
        {
            VoxalistPresets::setPlainValue (proc.getApvts(), VoxalistRack::slotParamId (0, kv.first), kv.second);
        }
        proc.reset();
    }
}

#if VOXALIST_ALLOCATION_SPY
extern "C"
{
    void allocationSpyArm (int on);
    long allocationSpyCalls (void);
    void allocationSpyReset (void);
}
#endif

int main()
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    // 1. EQ (Pro-Q 2 / Renaissance Graphical Parametric EQ) curve vs DSP accuracy.
    {
        VisualEQModule veq;
        juce::dsp::ProcessSpec spec { 48000.0, 256, 2 };
        veq.prepare (spec);

        VisualEQModule::Parameters p;
        p.hpfHz = 20.0f;
        p.freq[3] = 2800.0f;
        p.gainDb[3] = 6.5f;
        p.q[3] = 1.8f;
        veq.setParameters (p);

        const float measuredCentre = measureSineGainDb ([&] (auto& b) { veq.process (b); }, 48000.0, 2800.0f, 0.1f);
        const float displayCurveDb = (float) TptSvf::magnitudeDb (TptSvf::Mode::bell, 48000.0, 2800.0, CurveEq::designQ (false, 1.8), 6.5, 2800.0);
        check (std::abs (measuredCentre - 6.5f) < 0.08f && std::abs (measuredCentre - displayCurveDb) < 0.05f,
               "EQ TPT bell matches UI curve & +6.5 dB target (" + juce::String (measuredCentre, 3) + " dB)");

        // Internal Q fitted to Pro-Q 2's measured bells / shelves at these knob values (Tools/EqReference).
        const bool proQ = std::abs (CurveEq::designQ (false, 1.0) - 0.70711) < 1.0e-4 && std::abs (CurveEq::designQ (false, 10.0) - 7.0711) < 1.0e-3
                       && std::abs (CurveEq::designQ (true, 0.25) - 0.369) < 1.0e-3 && std::abs (CurveEq::designQ (true, 2.0) - 0.979) < 1.0e-3
                       && std::abs (CurveEq::designQ (true, 10.0) - 2.086) < 2.0e-3 && std::abs (CurveEq::designQ (true, 40.0) - 4.0) < 1.0e-3;
        check (proQ, "EQ Q knob follows Pro-Q 2's measured bell and shelf Q");
    }

    // 1b. EQ at 1x keeps the analog shape up to 20 kHz (matched designs, no cramping).
    {
        VisualEQModule veq;
        veq.prepare ({ 48000.0, 256, 2 });
        VisualEQModule::Parameters p;
        p.hpfHz = 20.0f;
        p.freq[3] = 11000.0f; p.gainDb[3] = 6.0f; p.q[3] = 1.41421f;
        p.shelf[4] = false; p.freq[4] = 16000.0f; p.gainDb[4] = -6.0f; p.q[4] = 2.82843f;
        p.lpfHz = 12000.0f;
        veq.setParameters (p);
        float worst = 0.0f;
        for (float hz : { 3000.0f, 8000.0f, 11000.0f, 14000.0f, 16000.0f, 19000.0f })
        {
            const auto analog = TptSvf::magnitudeDb (TptSvf::Mode::bell, 1.0e9, 11000.0, CurveEq::designQ (false, 1.41421), 6.0, hz)
                              + TptSvf::magnitudeDb (TptSvf::Mode::bell, 1.0e9, 16000.0, CurveEq::designQ (false, 2.82843), -6.0, hz)
                              + TptSvf::magnitudeDb (TptSvf::Mode::lowPass, 1.0e9, 12000.0, 0.70710678, 0.0, hz);
            veq.reset();
            worst = juce::jmax (worst, std::abs (measureSineGainDb ([&] (auto& b) { veq.process (b); }, 48000.0, hz, 0.1f) - (float) analog));
        }
        check (worst < 0.35f, "EQ at 48 kHz 1x tracks the analog bells + low-pass to 19 kHz (worst " + juce::String (worst, 2) + " dB)");
    }

    // 3a. De-Esser Shelf vs Bell (Renaissance DeEsser's bell, Q 0.75 at the High-Pass frequency): a loud 6 kHz "s" with
    //     quiet probes at 1.5 and 18 kHz. Shelf cuts the air as deep as the "s"; Bell cuts the "s" and leaves 18 kHz and
    //     1.5 kHz mostly alone.
    {
        const auto gains = [] (DeEsserModule::Shape shape)
        {
            DeEsserModule ds;
            ds.prepare ({ 48000.0, 256, 2 });
            ds.setParameters (-40.0f, 12.0f, false, shape, 6000.0f, 14000.0f, false);
            ds.reset();
            const int n = 48000;
            juce::AudioBuffer<float> b (2, n);
            for (int i = 0; i < n; ++i)
            {
                const double t = i / 48000.0;
                const auto x = (float) (0.14 * std::sin (2.0 * juce::MathConstants<double>::pi * 6000.0 * t)
                                        + 0.002 * std::sin (2.0 * juce::MathConstants<double>::pi * 1500.0 * t)
                                        + 0.002 * std::sin (2.0 * juce::MathConstants<double>::pi * 18000.0 * t));
                b.setSample (0, i, x); b.setSample (1, i, x);
            }
            juce::AudioBuffer<float> in (b);
            for (int s0 = 0; s0 < n; s0 += 256) { juce::AudioBuffer<float> c (b.getArrayOfWritePointers(), 2, s0, juce::jmin (256, n - s0)); ds.process (c); }
            const auto at = [&] (double hz)
            {
                std::complex<double> o, x;
                for (int i = n / 2; i < n; ++i)
                {
                    const auto e = std::polar (1.0, -2.0 * juce::MathConstants<double>::pi * hz * i / 48000.0);
                    o += (double) b.getSample (0, i) * e; x += (double) in.getSample (0, i) * e;
                }
                return 20.0 * std::log10 (std::abs (o) / std::abs (x));
            };
            return std::array<double, 3> { at (1500.0), at (6000.0), at (18000.0) };
        };
        const auto shelf = gains (DeEsserModule::Shape::shelf), bell = gains (DeEsserModule::Shape::bell);
        check (bell[1] < -6.0 && bell[2] > 0.4 * bell[1] && bell[0] > 0.4 * bell[1] && shelf[2] < 0.9 * shelf[1],
               "De-Esser Bell cuts the \"s\" " + juce::String (bell[1], 1) + " dB, 18 kHz " + juce::String (bell[2], 1) + " / 1.5 kHz "
               + juce::String (bell[0], 1) + " dB; Shelf cuts 18 kHz " + juce::String (shelf[2], 1) + " dB (\"s\" " + juce::String (shelf[1], 1) + ")");
    }

    // 3. De-Esser follows FabFilter Pro-DS (Tools/CompReference, ds_fit): Threshold -36, Range 12, a 9.1 kHz "s" tone at
    //    -24 dBFS: Single Vocal cuts it 7.1 dB alone and 0.3 dB under a vowel as loud; Allround keeps cutting under a vowel
    //    12 dB louder (7.2 dB); a belted 300 Hz vowel is untouched.
    {
        const auto cut = [] (bool singleVocal, double vowelDb, double sHz = 9100.0, double sDb = -24.0)
        {
            DeEsserModule ds;
            ds.prepare ({ 48000.0, 256, 2 });
            ds.setParameters (-36.0f, 12.0f, singleVocal, DeEsserModule::Shape::wide, 7500.0f, 14000.0f, false);
            ds.reset();
            const auto sAmp = (float) (std::sqrt (2.0) * std::pow (10.0, sDb / 20.0));
            std::vector<std::pair<double, float>> tones { { sHz, sAmp } };
            if (vowelDb > -100.0) // comp_probe.ds_vowel: 151 Hz sawtooth, 29 harmonics, RMS = sqrt 2 x level
            {
                double raw = 0.0;
                for (int k = 1; k < 30; ++k) raw += 0.5 / (k * k);
                for (int k = 1; k < 30; ++k)
                    tones.push_back ({ 151.0 * k, (float) (std::sqrt (2.0) * std::pow (10.0, vowelDb / 20.0) / std::sqrt (raw) / k) });
            }
            return 20.0 * std::log10 (toneAmplitudes ([&] (auto& b) { ds.process (b); }, 48000.0, tones, { sHz }, 1.0)[0] / sAmp);
        };
        const auto alone = cut (true, -200.0), masked = cut (true, -24.0), allround = cut (false, -12.0);
        const auto belt = cut (true, -200.0, 300.0, -6.0);
        check (std::abs (alone + 7.08) < 1.0 && masked > -1.3 && std::abs (allround + 7.18) < 1.0 && std::abs (belt) < 0.15,
               "De-Esser follows Pro-DS: \"s\" cut " + juce::String (-alone, 2) + " dB alone (Pro-DS 7.08), " + juce::String (-masked, 2)
               + " dB under a vowel (0.29), Allround " + juce::String (-allround, 2) + " dB (7.18); belted 300 Hz vowel "
               + juce::String (belt, 3) + " dB");
    }

    // 3b. Rider follows Waves Vocal Rider's static law (Target -21, Range -12..+12, Slow): -30 dBFS rides +6.85 dB,
    //     -21 -0.64, -15 -4.25; -60 dBFS (no voice) parks at Idle (0 dB).
    {
        const auto ride = [] (float levelDb)
        {
            VocalRiderModule vr;
            vr.prepare ({ 48000.0, 256, 2 });
            vr.setParameters (-21.0f, 0.0f, -12.0f, 12.0f, 0.0f, false);
            vr.reset();
            const auto amp = (float) (std::sqrt (2.0) * std::pow (10.0, levelDb / 20.0));
            return 20.0 * std::log10 (toneAmplitudes ([&] (auto& b) { vr.process (b); }, 48000.0, { { 1000.0, amp } }, { 1000.0 }, 5.0)[0] / amp);
        };
        const auto under = ride (-30.0f), at = ride (-21.0f), over = ride (-15.0f), noise = ride (-60.0f);
        check (std::abs (under - 6.85) < 0.3 && std::abs (at + 0.64) < 0.3 && std::abs (over + 4.25) < 0.3 && std::abs (noise) < 0.05,
               "Rider vs Vocal Rider (Target -21, Range +-12): -30 dBFS " + juce::String (under, 2) + " dB (6.85), -21 " + juce::String (at, 2)
               + " (-0.64), -15 " + juce::String (over, 2) + " (-4.25); -60 dBFS parks at " + juce::String (noise, 3) + " dB");
    }

    // 4. Verify every compressor produces real gain reduction.
    {
        using MT = VoxalistRack::ModuleType;
        static constexpr std::array<MT, 8> compTypes {{ MT::platComp, MT::classic160, MT::busVca, MT::blackFet, MT::opto2A, MT::opto3A, MT::dynamix, MT::renVox }};

        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        juce::MidiBuffer midi;

        bool allCompressorsActive = true;
        for (const auto ct : compTypes)
        {
            for (int s = 0; s < VoxalistRack::numSlots; ++s) proc.clearSlot (s);
            proc.setSlotModuleType (0, ct);
            // Reset makeup/output trims to 0 dB unity (or 32.0 dial on the LA-2A) so we measure pure GR.
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_platMakeup", 0.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_c160Out", 0.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_busMakeup", 0.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_optoGain", 32.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_optoPeak", 55.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_o3Gain", 4.08f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_o3Peak", 5.5f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_dynHigh", -24.0f); // MV2: +24 makeup into ~18 dB of compression here
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_dynOut", -12.0f);  // so the net is a cut
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_rvGain", -12.0f); // cancels rvComp -12's +12 dB auto-makeup

            const float netDb = measureSineGainDb ([&] (auto& b) { proc.processBlock (b, midi); }, 48000.0, 1000.0f, 0.50f);
            const float grMeter = proc.getRackEngine().getSlotMeterDb (0);
            if (netDb >= -1.5f || grMeter <= 1.5f)
            {
                std::cerr << "Compressor " << VoxalistRack::displayNameFor (ct)
                          << " netDb=" << netDb << " grMeter=" << grMeter << "\n";
                allCompressorsActive = false;
            }
        }
        check (allCompressorsActive, "All 8 compressors (Plat, VCA 160, Bus Comp, FET 76, Opto 2A, Opto 3A, Dynamix, Rebirth) compress cleanly");

        // Dynamix follows Waves MV2 (measured, Tools/CompReference, mv2_fit): 1 kHz steady gain (dB) at
        // Low 24 (-40 / -8 dBFS: +21.1 / +5.2), High -24 (-40 / 0 dBFS: +22.3 / -2.9), both (-24 dBFS: +20.7); finite 48-192 kHz.
        {
            const auto dxGain = [&] (float low, float high, double rmsDb, double sr = 48000.0)
            {
                DynamixModule dx;
                dx.prepare ({ sr, 256, 2 });
                dx.setParameters (low, high, 0.0f);
                dx.reset();
                const auto amp = (float) (std::sqrt (2.0) * std::pow (10.0, rmsDb / 20.0));
                return 20.0 * std::log10 (toneAmplitudes ([&] (auto& b) { dx.process (b); }, sr, { { 1000.0, amp } }, { 1000.0 }, 1.5)[0] / amp);
            };
            const double low40 = dxGain (24.0f, 0.0f, -40.0), low8 = dxGain (24.0f, 0.0f, -8.0);
            const double high40 = dxGain (0.0f, -24.0f, -40.0), high0 = dxGain (0.0f, -24.0f, 0.0), both24 = dxGain (24.0f, -24.0f, -24.0);
            bool finite = true;
            for (double sr : { 96000.0, 192000.0 })
                finite = finite && std::isfinite (dxGain (48.0f, -48.0f, -20.0, sr));
            check (std::abs (low40 - 21.1) < 0.7 && std::abs (low8 - 5.2) < 0.7 && std::abs (high40 - 22.3) < 0.7
                       && std::abs (high0 + 2.9) < 0.7 && std::abs (both24 - 20.7) < 0.7 && finite,
                   "Dynamix follows MV2: Low 24 +" + juce::String (low40, 1) + " / +" + juce::String (low8, 1) + " dB (MV2 21.1 / 5.2), High -24 +"
                   + juce::String (high40, 1) + " / " + juce::String (high0, 1) + " dB (22.3 / -2.9), both +" + juce::String (both24, 1) + " dB (20.7)");
        }

        // Gate, Pro-G semantics: Threshold = the side chain's peak, per-style hysteresis,
        // Range floor, 48 dB/oct side-chain HPF.
        {
            // Gain (dB) over the last 100 ms of `seconds` of a 900 Hz (or `hz`) sine whose peak
            // follows peakDb(t); returns {gain at t1, gain at end}.
            const auto runGate = [] (NoiseGateModule::Settings gs, std::function<float (double)> peakDb, double seconds, double hz = 900.0)
            {
                NoiseGateModule g;
                g.prepare ({ 48000.0, 256, 2 });
                g.setParameters (gs);
                const int n = (int) (48000.0 * seconds);
                juce::AudioBuffer<float> b (2, 256);
                double inSq = 0.0, outSq = 0.0;
                for (int s0 = 0; s0 < n; s0 += 256)
                {
                    for (int i = 0; i < 256; ++i)
                    {
                        const double t = (s0 + i) / 48000.0;
                        const float x = (float) (std::pow (10.0, peakDb (t) / 20.0) * std::sin (juce::MathConstants<double>::twoPi * hz * t));
                        b.setSample (0, i, x); b.setSample (1, i, x);
                        if (s0 + i >= n - 4800) inSq += (double) x * x;
                    }
                    g.process (b);
                    for (int i = 0; i < 256; ++i)
                        if (s0 + i >= n - 4800) outSq += (double) b.getSample (0, i) * b.getSample (0, i);
                }
                return 10.0f * std::log10 ((float) ((outSq + 1.0e-30) / (inSq + 1.0e-30)));
            };
            NoiseGateModule::Settings gs;
            gs.style = NoiseGateModule::vocal; gs.thresholdDb = -40.0f; gs.ratio = 100.0f; gs.rangeDb = 40.0f;
            gs.attackMs = 0.1f; gs.holdMs = 0.0f; gs.releaseMs = 50.0f; gs.scHpfHz = 20.0f;
            auto flat = gs; // Classic: no Vocal HF weighting to read the sine's switch-on click
            flat.style = NoiseGateModule::classic;
            const float above = runGate (flat, [] (double) { return -39.5f; }, 1.0);
            const float below = runGate (flat, [] (double) { return -40.5f; }, 1.0);
            const float hyst = NoiseGateModule::voicing (NoiseGateModule::vocal).hysteresisDb;
            const float held = runGate (gs, [hyst] (double t) { return t < 0.5 ? -30.0f : -38.5f - hyst; }, 1.5); // 1.5 dB inside the hysteresis
            const float shut = runGate (gs, [hyst] (double t) { return t < 0.5 ? -30.0f : -41.5f - hyst; }, 1.5); // 1.5 dB past it: closes
            check (std::abs (above) < 0.1f && below < -39.0f && std::abs (held) < 0.1f && shut < -39.0f,
                   "Gate opens at the sine's peak (" + juce::String (above, 2) + " / " + juce::String (below, 1)
                   + " dB at +/-0.5 dB) and holds open within its " + juce::String (hyst, 1) + " dB hysteresis (" + juce::String (held, 2) + " / " + juce::String (shut, 1) + " dB)");

            gs.scHpfHz = 120.0f;
            const float rumble = runGate (gs, [] (double t) { return t < 0.3 ? -10.0f : -30.0f; }, 1.5, 55.0);
            check (rumble < -39.0f, "Gate side-chain HPF ignores 55 Hz rumble 10 dB over threshold (" + juce::String (rumble, 1) + " dB)");

            gs.scHpfHz = 20.0f; gs.ratio = 2.0f; gs.kneeDb = 0.0f; gs.style = NoiseGateModule::clean;
            const float expand = runGate (gs, [] (double t) { return t < 0.3 ? -20.0f : -57.0f; }, 2.5);
            check (std::abs (expand - (-12.6f)) < 0.3f, "Gate 2:1 expander 17 dB under threshold reduces 12.6 dB as Pro-G (" + juce::String (expand, 2) + " dB)");

            // Vocal style: HF in the side chain slows the opening (a breath fades in), a voiced onset
            // follows Attack. Gain 15-25 ms after a 5 ms fade-in (Pro-G: 1 kHz 0.0 dB, 8 kHz -30 dBFS -16.4 dB).
            const auto onsetGain = [] (double hz, float peakDb)
            {
                NoiseGateModule g;
                g.prepare ({ 48000.0, 256, 2 });
                NoiseGateModule::Settings v;
                v.style = NoiseGateModule::vocal; v.thresholdDb = -40.0f; v.ratio = 100.0f; v.rangeDb = 80.0f;
                v.attackMs = 0.1f; v.holdMs = 0.0f; v.releaseMs = 150.0f; v.scHpfHz = 20.0f;
                g.setParameters (v);
                const int on = 24000, n = on + 1440;
                double inSq = 0.0, outSq = 0.0;
                juce::AudioBuffer<float> b (2, 256);
                for (int s0 = 0; s0 < n; s0 += 256)
                {
                    const int len = juce::jmin (256, n - s0);
                    b.setSize (2, len, false, false, true);
                    for (int i = 0; i < len; ++i)
                    {
                        const int k = s0 + i - on;
                        const double fade = k < 0 ? 0.0 : k >= 240 ? 1.0 : 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * k / 240.0);
                        const auto x = (float) (fade * std::pow (10.0, peakDb / 20.0) * std::sin (juce::MathConstants<double>::twoPi * hz * (s0 + i) / 48000.0));
                        b.setSample (0, i, x); b.setSample (1, i, x);
                        if (k >= 720) inSq += (double) x * x;
                    }
                    g.process (b);
                    for (int i = 0; i < len; ++i)
                        if (s0 + i - on >= 720) outSq += (double) b.getSample (0, i) * b.getSample (0, i);
                }
                return 10.0f * std::log10 ((float) ((outSq + 1.0e-30) / (inSq + 1.0e-30)));
            };
            const float voiced = onsetGain (1000.0, -20.0f), breathy = onsetGain (8000.0, -30.0f);
            check (voiced > -0.5f && breathy < -8.0f && breathy > -30.0f,
                   "Gate Vocal style opens a voiced onset at once (" + juce::String (voiced, 2) + " dB) and an HF onset gently ("
                   + juce::String (breathy, 1) + " dB 20 ms in; Pro-G -16.4)");
        }
    }

    // 5. Multi-instance chain duplication + Editor construction + 44.1-192 kHz preset soak.
    {
        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);

        std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
        check (editor != nullptr && editor->getWidth() > 1100, "Vertical Rack Editor constructs cleanly");

        // Stress-test switching every slot through every module type
        // and opening/closing the expanded EQ view while live attachments are active.
        // Every effect has its own faceplate, and its text ink reads at >= 4.5:1 (WCAG AA).
        {
            std::vector<juce::uint32> seenFaces;
            float worstInk = 99.0f;
            for (int m = 1; m < (int) VoxalistRack::ModuleType::count; ++m)
            {
                const auto face = VoxalistColours::stripStyleFor (static_cast<VoxalistRack::ModuleType> (m)).face;
                if (std::find (seenFaces.begin(), seenFaces.end(), face.getARGB()) == seenFaces.end())
                    seenFaces.push_back (face.getARGB());
                worstInk = juce::jmin (worstInk, VoxalistColours::contrastRatio (face, VoxalistColours::inkOn (face)));
            }
            check (seenFaces.size() == (size_t) VoxalistRack::ModuleType::count - 1 && worstInk >= 4.5f,
                   "All " + juce::String ((int) VoxalistRack::ModuleType::count - 1) + " effect modules have distinct faceplates, text ink >= 4.5:1 (worst "
                       + juce::String (worstInk, 2) + ":1)");
        }

        if (auto* vmrEd = dynamic_cast<VoxalistAudioProcessorEditor*> (editor.get()))
        {
            proc.setSlotModuleType (0, VoxalistRack::ModuleType::visualEq);
            proc.setSlotModuleType (1, VoxalistRack::ModuleType::blackFet);
            vmrEd->refreshAllRackCards (true);

            // The cards live inside the rack's scroll view, in slot order.
            std::vector<RackModuleCard*> cards;
            std::function<void (juce::Component&)> findCards = [&] (juce::Component& parent)
            {
                for (auto* child : parent.getChildren())
                {
                    if (auto* card = dynamic_cast<RackModuleCard*> (child))
                        cards.push_back (card);
                    else
                        findCards (*child);
                }
            };
            findCards (*vmrEd);

            // Verify EQ is 2x the width of a standard 1x compressor card.
            const int eqW = cards.size() > 1 ? cards[0]->getWidth() : 0;
            const int compW = cards.size() > 1 ? cards[1]->getWidth() : 0;
            check (eqW > 250 && std::abs (eqW - 2 * compW) <= 2,
                   "EQ rack cards are 2x wider than standard 1x cards (" + juce::String (eqW) + "px vs " + juce::String (compW) + "px)");

            // Verify enlarged studio rotary knob diameter (>= 48px, up from old 33px cap) & right-side vertical I/O section.
            auto& masterIo = vmrEd->getMasterIoSection();
            const auto inMeterB  = masterIo.getInMeterBounds();
            const auto outMeterB = masterIo.getOutMeterBounds();
            const auto inKnobB   = masterIo.getInputKnob().getBounds();
            const auto outKnobB  = masterIo.getOutputKnob().getBounds();

            const float inKnobDiam = VoxalistLookAndFeel::computeRotaryDiameter (
                (float) inKnobB.getWidth(), (float) (inKnobB.getHeight() - masterIo.getInputKnob().getTextBoxHeight()));
            const float outKnobDiam = VoxalistLookAndFeel::computeRotaryDiameter (
                (float) outKnobB.getWidth(), (float) (outKnobB.getHeight() - masterIo.getOutputKnob().getTextBoxHeight()));

            float cardKnobDiam = 0.0f;
            int maxCardRight = 0;
            for (auto* card : cards)
            {
                if (card->isVisible())
                {
                    maxCardRight = juce::jmax (maxCardRight, vmrEd->getLocalArea (card, card->getLocalBounds()).getRight());
                    if (! card->getKnobs().empty())
                    {
                        const auto& s = card->getKnobs().front()->getSlider();
                        cardKnobDiam = VoxalistLookAndFeel::computeRotaryDiameter (
                            (float) s.getWidth(), (float) (s.getHeight() - s.getTextBoxHeight()));
                    }
                }
            }

            check (cardKnobDiam >= 48.0f && inKnobDiam >= 50.0f && outKnobDiam >= 50.0f,
                   "Rack & Master I/O rotary knobs render at full studio diameter (card="
                   + juce::String (cardKnobDiam, 1) + "px, I/O=" + juce::String (inKnobDiam, 1) + "px)");

            check (masterIo.getX() > maxCardRight
                   && inMeterB.getHeight() > 220 && outMeterB.getHeight() > 220
                   && outMeterB.getX() > inMeterB.getRight()
                   && inKnobB.getY() > inMeterB.getBottom()
                   && outKnobB.getY() > outMeterB.getBottom()
                   && std::abs (inKnobB.getCentreX() - inMeterB.getCentreX()) <= 1
                   && std::abs (outKnobB.getCentreX() - outMeterB.getCentreX()) <= 1,
                   "Right-side Master I/O section places vertical IN & OUT meters with INPUT & OUTPUT knobs aligned below each meter");

            // Drag the card body (header strip above the effect name) with real mouse events:
            // moves EQ & shifts 2x width.
            if (cards.size() == VoxalistRack::numSlots)
            {
                // EQ controls keep fixed places whichever node (L, 1-5, R) is selected.
                const juce::StringArray tabNames { "L", "1", "2", "3", "4", "5", "R" };
                std::vector<juce::Rectangle<int>> first;
                bool fixed = true;
                for (const auto& name : tabNames)
                {
                    for (int c = 0; c < cards[0]->getNumChildComponents(); ++c)
                        if (auto* tab = dynamic_cast<juce::Button*> (cards[0]->getChildComponent (c));
                            tab != nullptr && tab->getButtonText() == name && tab->onClick)
                            tab->onClick();
                    std::vector<juce::Rectangle<int>> now;
                    for (int c = 0; c < cards[0]->getNumChildComponents(); ++c)
                    {
                        auto* child = cards[0]->getChildComponent (c);
                        auto* button = dynamic_cast<juce::Button*> (child);
                        if (dynamic_cast<juce::Slider*> (child) != nullptr
                            || (button != nullptr && ! tabNames.contains (button->getButtonText())))
                            now.push_back (child->getBounds());
                    }
                    if (first.empty()) first = now; else fixed = fixed && now == first;
                }
                check (fixed && first.size() >= 5, "EQ knobs and switch keep fixed places across all 7 band tabs ("
                                                       + juce::String ((int) first.size()) + " controls)");

                auto& card = *cards[0];
                const juce::Point<int> downLocal { 20, 6 };
                const auto downScreen = card.localPointToGlobal (downLocal);
                const int targetScreenX = cards[2]->localPointToGlobal (juce::Point<int> { cards[2]->getWidth() + 40, 10 }).x;
                const auto now = juce::Time::getCurrentTime();
                const auto mouseAt = [&] (int screenX)
                {
                    // Positions are card-relative at the moment of the event (the card follows the mouse).
                    const auto downPos = card.getLocalPoint (nullptr, downScreen).toFloat();
                    const auto pos = card.getLocalPoint (nullptr, juce::Point<int> { screenX, downScreen.y }).toFloat();
                    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos,
                                             juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                             &card, &card, now, downPos, now, 1, screenX != downScreen.x);
                };
                card.mouseDown (mouseAt (downScreen.x));
                card.mouseDrag (mouseAt (downScreen.x + (targetScreenX - downScreen.x) / 2));
                card.mouseDrag (mouseAt (targetScreenX));
                card.mouseUp (mouseAt (targetScreenX));
                check (proc.getSlotType (2) == VoxalistRack::ModuleType::visualEq
                       && std::abs (cards[2]->getWidth() - 2 * cards[0]->getWidth()) <= 2,
                       "Dragging a card body moves EQ to Slot 3 & shifts 2x width");

                // "+" between cards: inserting shifts the chain right, removing closes the gap,
                // and the rack takes 15 effects (the view then scrolls).
                using MT = VoxalistRack::ModuleType;
                for (int s = 0; s < VoxalistRack::numSlots; ++s) proc.clearSlot (s);
                proc.setSlotModuleType (0, MT::visualEq);
                proc.setSlotModuleType (2, MT::blackFet); // a gap at slot 2
                bool chainOk = proc.insertSlot (1, MT::deEsser)
                            && proc.getSlotType (0) == MT::visualEq && proc.getSlotType (1) == MT::deEsser
                            && proc.getSlotType (2) == MT::blackFet;
                proc.removeSlot (1);
                chainOk = chainOk && proc.getSlotType (1) == MT::blackFet && proc.getSlotType (2) == MT::empty;
                int added = 0;
                while (added < 99 && proc.insertSlot (0, MT::saturation))
                    ++added;
                chainOk = chainOk && added == VoxalistRack::numSlots - 2
                       && proc.getSlotType (VoxalistRack::numSlots - 1) == MT::blackFet;
                vmrEd->refreshAllRackCards (true);
                int visible = 0, contentW = 0;
                for (auto* card : cards)
                {
                    visible += card->isVisible() ? 1 : 0;
                    contentW = juce::jmax (contentW, card->getRight());
                }
                check (chainOk && visible == VoxalistRack::numSlots && contentW > vmrEd->getWidth(),
                       "Insert shifts the chain, remove closes the gap, " + juce::String (VoxalistRack::numSlots)
                           + " effects fit and the rack scrolls (" + juce::String (added) + " inserted, "
                           + juce::String (visible) + " cards, " + juce::String (contentW) + " px)");
            }

            for (int s = 0; s < VoxalistRack::numSlots; ++s)
            {
                for (int m = 0; m < (int) VoxalistRack::ModuleType::count; ++m)
                {
                    proc.setSlotModuleType (s, static_cast<VoxalistRack::ModuleType> (m));
                    vmrEd->refreshAllRackCards (true);
                }
                proc.setSlotModuleType (s, VoxalistRack::ModuleType::visualEq);
                vmrEd->refreshAllRackCards (true);
                vmrEd->openExpanded (s);
                vmrEd->closeExpanded();
                proc.setSlotModuleType (s, VoxalistRack::ModuleType::noiseGate);
                vmrEd->refreshAllRackCards (true);
                vmrEd->openExpanded (s); // the gate's full-controls panel
                proc.setSlotModuleType (s, VoxalistRack::ModuleType::dynamicEq); // a type change closes it
                vmrEd->refreshAllRackCards (true);
            }

            // Verify Master I/O section tracks Input vs Output level differences accurately.
            for (int s = 0; s < VoxalistRack::numSlots; ++s) proc.clearSlot (s);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterInGain", -2.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterOutGain", 4.5f);
            juce::MidiBuffer ioMidi;
            juce::AudioBuffer<float> ioBuf (2, 256);
            for (int b = 0; b < 140; ++b)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const float sVal = 0.25f * std::sin (0.12f * (float) (b * 256 + i));
                    ioBuf.setSample (0, i, sVal);
                    ioBuf.setSample (1, i, sVal);
                }
                proc.processBlock (ioBuf, ioMidi);
                if (b % 4 == 0) vmrEd->getMasterIoSection().tickMeters();
            }
            const float measuredDiff = vmrEd->getMasterIoSection().getDisplayedDiffDb();
            check (std::abs (measuredDiff - 4.5f) < 0.25f,
                   "Master I/O section tracks +4.5 dB Output-vs-Input level difference (" + juce::String (measuredDiff, 2) + " dB)");

            // Auto Gain: listens (silence doesn't count), then sets Output so output = input.
            auto& io = vmrEd->getMasterIoSection();
            io.startAutoGain();
            bool listenedThroughSilence = true;
            for (int b = 0; b < 520; ++b)
            {
                const bool silent = b < 80;
                for (int i = 0; i < 256; ++i)
                {
                    const float sVal = silent ? 0.0f : 0.25f * std::sin (0.12f * (float) (b * 256 + i));
                    ioBuf.setSample (0, i, sVal);
                    ioBuf.setSample (1, i, sVal);
                }
                proc.processBlock (ioBuf, ioMidi);
                if (b % 4 == 0) io.tickMeters();
                if (b == 79) listenedThroughSilence = io.getAutoGainState() == MasterIoSection::AutoGain::listening;
            }
            const float outAfter = proc.getApvts().getRawParameterValue ("masterOutGain")->load();
            check (listenedThroughSilence && io.getAutoGainState() == MasterIoSection::AutoGain::done && std::abs (outAfter) < 0.3f,
                   "Auto Gain waits through silence, then sets Output so output = input (Output 4.5 -> " + juce::String (outAfter, 2) + " dB)");
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterInGain", 0.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterOutGain", 0.0f);
        }
        check (true, "Switching through every module + expanded EQ is crash-free");

        for (int s = 0; s < VoxalistRack::numSlots; ++s) proc.clearSlot (s);
        proc.setSlotModuleType (0, VoxalistRack::ModuleType::blackFet);

        juce::MidiBuffer midi;
        const float oneFetDb = measureSineGainDb ([&] (auto& b) { proc.processBlock (b, midi); }, 48000.0, 1000.0f, 0.55f);
        proc.setSlotModuleType (1, VoxalistRack::ModuleType::blackFet);
        const float twoFetDb = measureSineGainDb ([&] (auto& b) { proc.processBlock (b, midi); }, 48000.0, 1000.0f, 0.55f);
        check (twoFetDb < oneFetDb - 2.0f,
               "Multi-instance chain runs two FET 76 compressors cumulatively (1x: "
               + juce::String (oneFetDb, 2) + " dB, 2x: " + juce::String (twoFetDb, 2) + " dB)");

        // EQ band 3 (the 1 kHz bell added between the old bands 2 and 3), plugin parameter -> DSP.
        for (int s = 0; s < VoxalistRack::numSlots; ++s) proc.clearSlot (s);
        proc.setSlotModuleType (0, VoxalistRack::ModuleType::visualEq);
        VoxalistPresets::setPlainValue (proc.getApvts(), VoxalistRack::slotParamId (0, "veqHpf"), 20.0f);
        VoxalistPresets::setPlainValue (proc.getApvts(), VoxalistRack::slotParamId (0, "veqB3G"), 6.0f);
        const float band3Db = measureSineGainDb ([&] (auto& b) { proc.processBlock (b, midi); }, 48000.0, 1000.0f, 0.1f);
        check (std::abs (band3Db - 6.0f) < 0.3f,
               "EQ band 3 (1 kHz bell) boosts +6 dB through the rack (" + juce::String (band3Db, 2) + " dB)");

        // Session reload reads switches back exactly (pluginval VST3 "state restoration"): a host
        // leaves Enabled at a raw 0.89, the saved state says ON, the restore must report 1.
        {
            auto* enabled = proc.getApvts().getParameter (VoxalistRack::slotParamId (0, "on"));
            enabled->setValue (1.0f);
            juce::MemoryBlock saved;
            proc.getStateInformation (saved);
            enabled->setValue (0.89f);
            proc.setStateInformation (saved.getData(), (int) saved.getSize());
            check (enabled->getValue() == 1.0f,
                   "Session reload restores switches exactly (Enabled reads " + juce::String (enabled->getValue(), 3) + ")");
        }

        bool allFinite = true;
        for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            proc.prepareToPlay (sr, 512);
            for (int p = 0; p < proc.getNumPrograms(); ++p)
            {
                proc.setCurrentProgram (p);
                juce::AudioBuffer<float> buf (2, 512);
                for (int block = 0; block < 4; ++block)
                {
                    for (int i = 0; i < 512; ++i)
                    {
                        const float v = 0.42f * std::sin (0.11f * (float) i) + 0.14f * std::sin (1.3f * (float) i);
                        buf.setSample (0, i, v);
                        buf.setSample (1, i, v);
                    }
                    proc.processBlock (buf, midi);
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        for (int i = 0; i < 512; ++i)
                        {
                            const float y = buf.getSample (ch, i);
                            if (! std::isfinite (y) || std::abs (y) > 4.0f)
                            {
                                allFinite = false;
                            }
                        }
                    }
                }
            }
        }
        check (allFinite, "All presets finite & bounded across 44.1-192 kHz");
    }

    using MT = VoxalistRack::ModuleType;
    juce::MidiBuffer noMidi;

    // 6. Compressor colour vs published hardware specs (compression off, 1 kHz, default 2x OS).
    {
        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        const auto run = [&] (auto& b) { proc.processBlock (b, noMidi); };
        const auto thdAt = [&] (MT t, std::initializer_list<std::pair<const char*, float>> o, double dBu)
        {
            loadSingleSlot (proc, t, o);
            return sineStats (run, 48000.0, 1000.0, peakForDbu (dBu)).thdPct;
        };

        const auto c160 = thdAt (MT::classic160, { { "c160Ratio", 1.0f }, { "c160Out", 0.0f } }, 16.0);
        const auto c160Max = thdAt (MT::classic160, { { "c160Ratio", 1.0f }, { "c160Out", 0.0f } }, 24.0);
        check (c160 < 0.2 && c160Max > 0.7 && c160Max < 1.4,
               "VCA 160: " + juce::String (c160, 3) + "% THD at +16 dBu (dbx 160A spec < 0.2%), "
               + juce::String (c160Max, 2) + "% at its +24 dBu rated max");

        // VCA 160 follows Waves dbx-160 (Tools/CompReference): H2 -69.5 dBc at -18 dBFS without reduction;
        // its 36 ms RMS detector ripples 100 Hz into H3 -47.5 dBc at -6 dBFS, ~4.4 dB of reduction (3.83:1).
        loadSingleSlot (proc, MT::classic160, { { "c160Thresh", -12.3f }, { "c160Ratio", 3.83f }, { "c160Out", 0.0f }, { "c160OverEasy", 0.0f } });
        const auto dbxQuiet = sineStats (run, 48000.0, 1000.0, (float) (std::sqrt (2.0) * std::pow (10.0, -18.0 / 20.0)));
        const auto dbxRipple = sineStats (run, 48000.0, 100.0, (float) (std::sqrt (2.0) * std::pow (10.0, -6.0 / 20.0)));
        check (std::abs (dbxQuiet.h2Dbc + 69.5) < 1.5 && std::abs (dbxRipple.h3Dbc + 47.5) < 2.0,
               "VCA 160 follows dbx-160: H2 " + juce::String (dbxQuiet.h2Dbc, 1) + " dBc at -18 dBFS (dbx -69.5); 100 Hz H3 "
               + juce::String (dbxRipple.h3Dbc, 1) + " dBc compressing (dbx -47.5)");

        const auto bus = thdAt (MT::busVca, { { "busThresh", 4.0f }, { "busMakeup", 0.0f } }, 16.0);
        check (bus < 0.01, "Bus Comp clean at +16 dBu (" + juce::String (bus, 4) + "% THD; SSL spec 0.004% at 0 dBu)");

        // Comp follows FabFilter Pro-C 2 Clean (Tools/CompReference): Threshold -20, hard knee, attack 0, release 50 ms,
        // 1 kHz at -8 dBFS cuts 9.63 dB at 4:1 and 11.71 dB at 10:1.
        const auto procGain = [&] (float ratio)
        {
            loadSingleSlot (proc, MT::platComp, { { "platThresh", -20.0f }, { "platRatio", ratio }, { "platKnee", 0.0f }, { "platAtk", 0.0f },
                                                  { "platRel", 50.0f }, { "platAuto", 0.0f }, { "platMakeup", 0.0f } });
            return sineStats (run, 48000.0, 1000.0, (float) (std::sqrt (2.0) * std::pow (10.0, -8.0 / 20.0))).gainDb;
        };
        const auto proc4 = procGain (4.0f), proc10 = procGain (10.0f);
        check (std::abs (proc4 + 9.63) < 0.6 && std::abs (proc10 + 11.71) < 0.6,
               "Comp follows Pro-C 2 Clean: -8 dBFS cuts " + juce::String (-proc4, 2) + " dB at 4:1 / " + juce::String (-proc10, 2)
               + " dB at 10:1 (Pro-C 9.63 / 11.71)");

        // Bus Comp follows Waves SSLComp (Tools/CompReference), Thresh 0 = -24.33, attack 0.1 ms, release 0.1 s:
        // 1 kHz at -12 dBFS cuts 12.04 dB at 4:1 and 11.89 dB at 2:1 (its soft 2:1 curve).
        const auto sslGain = [&] (float ratioIdx)
        {
            loadSingleSlot (proc, MT::busVca, { { "busThresh", -24.33f }, { "busRatio", ratioIdx }, { "busAtk", 0.0f }, { "busRel", 0.0f }, { "busMakeup", 0.0f } });
            return sineStats (run, 48000.0, 1000.0, (float) (std::sqrt (2.0) * std::pow (10.0, -12.0 / 20.0))).gainDb;
        };
        const auto ssl4 = sslGain (1.0f), ssl2 = sslGain (0.0f);
        check (std::abs (ssl4 + 12.04) < 0.7 && std::abs (ssl2 + 11.89) < 0.7,
               "Bus Comp follows SSLComp: -12 dBFS cuts " + juce::String (-ssl4, 2) + " dB at 4:1 / " + juce::String (-ssl2, 2)
               + " dB at 2:1 (SSLComp 12.04 / 11.89)");

        // FET 76 follows Waves CLA-76 per revision (Tools/CompReference): Input +10 (= CLA Input -20), 4:1,
        // 1 kHz at -20 dBFS RMS -> CLA Blacky -10.7 dB, Bluey -15.1 dB; Bluey's top end -2.5 dB at 15 kHz.
        {
            const auto fetGain = [&] (float rev, double hz, float rmsDb) // gain change, without the Input's +10 dB
            {
                loadSingleSlot (proc, MT::blackFet, { { "fetIn", 10.0f }, { "fetRatio", 0.0f }, { "fetRev", rev } });
                return measureSineGainDb (run, 48000.0, (float) hz, (float) (std::sqrt (2.0) * std::pow (10.0, rmsDb / 20.0))) - 10.0f;
            };
            // Quiet first: the slot keeps its module (and its slow release) across loads.
            const auto blueTop15k = fetGain (0.0f, 15000.0, -60.0f);
            const auto blueTop = blueTop15k - fetGain (0.0f, 1000.0, -60.0f);
            const auto black = fetGain (1.0f, 1000.0, -20.0f), blue = fetGain (0.0f, 1000.0, -20.0f);
            check (std::abs (black + 10.7f) < 1.0f && std::abs (blue + 15.1f) < 1.0f && std::abs (blueTop + 2.47f) < 0.5f,
                   "FET 76 follows CLA-76: 4:1 at -20 dBFS cuts " + juce::String (black, 1) + " dB Black / " + juce::String (blue, 1)
                   + " dB Blue (CLA -10.7 / -15.1); Blue at 15 kHz " + juce::String (blueTop, 2) + " dB (CLA -2.47)");
        }

        // Opto 2A's harmonics follow its output like Waves CLA-2A's (measured, Tools/CompReference):
        // Peak Reduction 0, Gain 40, 1 kHz at -24 dBFS RMS -> H2 -54.4, H3 -60.9 dBc.
        loadSingleSlot (proc, MT::opto2A, { { "optoPeak", 0.0f }, { "optoGain", 40.0f } });
        const auto la2a = sineStats (run, 48000.0, 1000.0, (float) (std::sqrt (2.0) * std::pow (10.0, -24.0 / 20.0)));
        check (std::abs (la2a.h2Dbc + 54.4) < 2.0 && std::abs (la2a.h3Dbc + 60.9) < 2.0,
               "Opto 2A harmonics follow CLA-2A: H2 " + juce::String (la2a.h2Dbc, 1) + " / H3 " + juce::String (la2a.h3Dbc, 1)
               + " dBc at Gain 40, -24 dBFS (CLA-2A -54.4 / -60.9)");

        // Opto 3A follows Waves CLA-3A (measured, Tools/CompReference): Peak Reduction 5 at unity Gain,
        // 1 kHz at -12 dBFS RMS cuts 7.6 dB; its iron: Peak Reduction 0, Gain 5.5, 100 Hz at -24 dBFS -> H3 -67.1 dBc.
        loadSingleSlot (proc, MT::opto3A, { { "o3Peak", 5.0f }, { "o3Gain", 4.08f } });
        const auto la3aGr = sineStats (run, 48000.0, 1000.0, (float) (std::sqrt (2.0) * std::pow (10.0, -12.0 / 20.0))).gainDb;
        loadSingleSlot (proc, MT::opto3A, { { "o3Peak", 0.0f }, { "o3Gain", 5.5f } });
        const auto la3aIron = sineStats (run, 48000.0, 100.0, (float) (std::sqrt (2.0) * std::pow (10.0, -24.0 / 20.0)));
        // Under heavy reduction the cell's ripple on bass grows with it (Peak Reduction 7, 100 Hz at -12 dBFS: H3 -39.7 dBc).
        loadSingleSlot (proc, MT::opto3A, { { "o3Peak", 7.0f }, { "o3Gain", 5.5f } });
        const auto la3aHeavy = sineStats (run, 48000.0, 100.0, (float) (std::sqrt (2.0) * std::pow (10.0, -12.0 / 20.0)));
        check (std::abs (la3aGr + 7.63) < 1.0 && std::abs (la3aIron.h3Dbc + 67.1) < 3.0 && std::abs (la3aHeavy.h3Dbc + 39.7) < 3.0,
               "Opto 3A follows CLA-3A: Peak Reduction 5 cuts " + juce::String (la3aGr, 2) + " dB at -12 dBFS (CLA -7.63); 100 Hz H3 "
               + juce::String (la3aIron.h3Dbc, 1) + " dBc at Gain 5.5, -24 dBFS (CLA -67.1), " + juce::String (la3aHeavy.h3Dbc, 1)
               + " dBc squashed at Peak Reduction 7 (CLA -39.7)");

        // Rebirth follows Waves RVox (measured sample by sample, Tools/CompReference rvox_fit): Comp -18, Gain 0 lifts
        // -52 dBFS by +17.7 dB, -18 dBFS by +10.9 dB and holds 0 dBFS RMS to -2.8 dB (its 0.99 ceiling on the peak); Gate -40
        // is 1 dB per dB below it on the peak (-48 dBFS RMS = -45 dBFS peak -> -5.08 dB) and open above (-0.09 dB).
        {
            const auto rvGainAt = [&] (float gateDb, float compDb, double rmsDb)
            {
                loadSingleSlot (proc, MT::renVox, { { "rvGate", gateDb }, { "rvComp", compDb }, { "rvGain", 0.0f } });
                return sineStats (run, 48000.0, 1000.0, (float) (std::sqrt (2.0) * std::pow (10.0, rmsDb / 20.0))).gainDb;
            };
            // Gate checks (Comp 0) first: the slot keeps its module (and Comp's slow ARC release) across loads.
            const auto rvGateOpen  = rvGainAt (-40.0f, 0.0f, -40.0);
            const auto rvGateUnder = rvGainAt (-40.0f, 0.0f, -48.0);
            const auto rvQuiet = rvGainAt (-80.0f, -18.0f, -52.0);
            const auto rvMid   = rvGainAt (-80.0f, -18.0f, -18.0);
            const auto rvHot   = rvGainAt (-80.0f, -18.0f, 0.0);
            check (std::abs (rvQuiet - 17.70) < 0.05 && std::abs (rvMid - 10.92) < 0.05 && std::abs (rvHot + 2.80) < 0.1
                       && std::abs (rvGateOpen + 0.09) < 0.05 && std::abs (rvGateUnder + 5.08) < 0.05,
                   "Rebirth follows RVox: Comp -18 -> +" + juce::String (rvQuiet, 2) + " / +" + juce::String (rvMid, 2)
                   + " / " + juce::String (rvHot, 2) + " dB at -52 / -18 / 0 dBFS (RVox +17.70 / +10.92 / -2.80); Gate -40: "
                   + juce::String (rvGateOpen, 2) + " / " + juce::String (rvGateUnder, 2) + " dB (RVox -0.09 / -5.08)");
        }


        loadSingleSlot (proc, MT::blackFet, { { "fetRel", 1.0f }, { "fetIn", 10.0f }, { "fetOut", 17.8f } });
        const auto fet = sineStats (run, 48000.0, 1000.0, 0.1778f);
        const auto fetOutDbu = 22.0 + 20.0 * std::log10 (0.1778) + fet.gainDb;
        check (fet.thdPct <= 0.5 && std::abs (fetOutDbu - 22.0) < 1.0,
               "FET 76 under ~13 dB GR at +" + juce::String (fetOutDbu, 1) + " dBu out: "
               + juce::String (fet.thdPct, 3) + "% THD (1176LN spec <= 0.5% at +22 dBm)");
    }

    // 7. Saturation vs Soundtoys Decapitator (Tools/SatReference; Tube = T, Iron = N, Tape = A, Drive 0/50/100 =
    //    Decapitator 0/2.5/5): unity small-signal gain at 1 kHz, the style's measured response at 10.9 kHz, THD of a
    //    nominal -18 dBFS 1 kHz sine within 25 % of Decapitator's (Iron at Drive 50 within a factor of 2: Decapitator's
    //    N harmonics swing 20 dB within 1.5 dB of level there, which no static curve follows; it runs 0.55x), Tube's
    //    dip after an attack, Iron's dip and recovery after an onset, and Tube's and Tape's tops dropping with level.
    {
        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        const auto run = [&] (auto& b) { proc.processBlock (b, noMidi); };
        const auto nominal = 0.1778f; // -18 dBFS RMS sine (+4 dBu)
        constexpr double decThd[3][3] = { { 0.928, 2.619, 9.422 }, { 0.558, 2.636, 10.639 }, { 2.322, 4.855, 9.619 } };
        constexpr double decHf[3] = { 1.61, -1.54, 0.37 }; // 10.9 kHz re 1 kHz, small signal
        bool unity = true, hf = true, calibrated = true;
        juce::String report, smallReport;
        for (int type = 0; type < 3; ++type)
        {
            for (int k = 0; k < 3; ++k)
            {
                const auto drive = 50.0f * (float) k;
                loadSingleSlot (proc, MT::saturation, { { "satType", (float) type }, { "satDrive", drive }, { "satMix", 100.0f }, { "satSibSafe", 0.0f } });
                const auto g1k = sineStats (run, 48000.0, 1000.0, 0.001f).gainDb;
                proc.reset();
                const auto g11k = sineStats (run, 48000.0, 10922.0, 0.001f).gainDb;
                proc.reset();
                unity = unity && std::abs (g1k) < 0.05;
                hf = hf && std::abs (g11k - g1k - decHf[type]) < 0.3;
                smallReport << " " << juce::String (g1k, 3) << "/" << juce::String (g11k - g1k, 2);
                const auto thd = sineStats (run, 48000.0, 1000.0, nominal).thdPct;
                const auto band = type == 1 && k == 1 ? 1.5 : 1.25; // Iron 50: N's H2 builds up on held tones (README Open)
                calibrated = calibrated && thd > decThd[type][k] / band && thd < band * decThd[type][k];
                report << " " << juce::String (thd, 2) << "/" << juce::String (decThd[type][k], 2);
            }
        }
        check (unity && hf, "Saturation small signal: unity at 1 kHz, Decapitator's 10.9 kHz response (T +1.6, N -1.5, A +0.4 dB) across Drive 0/50/100 (1 kHz dB / 10.9 kHz re 1 kHz:" + smallReport + ")");
        check (calibrated, "Saturation THD on a nominal vocal within 25 % of Decapitator T/N/A at Drive 0/2.5/5, Iron 2.5 within 1.5x (ours/Decapitator %:" + report + ")");

        // A 1 kHz burst after 0.5 s of silence: fundamental (dB) over [fromMs, toMs) after the onset.
        const auto burstWindows = [&] (int type, float drive, double levelDb, std::initializer_list<std::pair<double, double>> windows)
        {
            loadSingleSlot (proc, MT::saturation, { { "satType", (float) type }, { "satDrive", drive }, { "satMix", 100.0f }, { "satSibSafe", 0.0f } });
            std::vector<float> out;
            juce::AudioBuffer<float> b (2, 256);
            const auto amp = (float) (std::sqrt (2.0) * std::pow (10.0, levelDb / 20.0));
            for (int n = 0; n < 48000; n += 256)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const auto t = n + i - 24000;
                    const auto v = t >= 0 ? amp * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * t / 48000.0) : 0.0f;
                    b.setSample (0, i, v); b.setSample (1, i, v);
                }
                run (b);
                for (int i = 0; i < 256; ++i) out.push_back (b.getSample (0, i));
            }
            std::vector<double> db;
            for (auto [fromMs, toMs] : windows)
            {
                double re = 0.0, im = 0.0;
                const auto a = 24000 + (int) (fromMs * 48.0), e = 24000 + (int) (toMs * 48.0);
                for (int i = a; i < e; ++i)
                {
                    const auto w = juce::MathConstants<double>::twoPi * 1000.0 * (i - 24000) / 48000.0;
                    re += out[(size_t) i] * std::cos (w); im += out[(size_t) i] * std::sin (w);
                }
                db.push_back (20.0 * std::log10 (2.0 * std::hypot (re, im) / (e - a) + 1.0e-12));
            }
            return db;
        };
        const auto tubeBurst = burstWindows (0, 100.0f, -9.0, { { 20.0, 30.0 }, { 150.0, 250.0 } });
        const auto dip = tubeBurst[1] - tubeBurst[0];
        check (dip > 2.5 && dip < 6.0, "Saturation Tube dips after an attack like Decapitator T (Drive 100, -9 dBFS burst: 20-30 ms sits "
               + juce::String (dip, 1) + " dB under 150-250 ms; Decapitator 3.9)");
        const auto ironBurst = burstWindows (1, 100.0f, -12.0, { { 50.0, 70.0 }, { 300.0, 500.0 } });
        const auto ironDip = ironBurst[1] - ironBurst[0];
        check (ironDip > 4.0 && ironDip < 9.5, "Saturation Iron dips and recovers after an onset like Decapitator N (Drive 100, -12 dBFS burst: "
               "50-70 ms sits " + juce::String (ironDip, 1) + " dB under 300-500 ms; Decapitator 7.1)");
        // ... and on a held loud note moves its operating point away again (steady 1-2 s): H2 builds back up.
        loadSingleSlot (proc, MT::saturation, { { "satType", 1.0f }, { "satDrive", 100.0f }, { "satMix", 100.0f }, { "satSibSafe", 0.0f } });
        const auto ironHeld = sineStats (run, 48000.0, 1000.0, (float) (std::sqrt (2.0) * std::pow (10.0, -12.0 / 20.0)));
        check (std::abs (ironHeld.h2Dbc + 16.7) < 3.0, "Saturation Iron's held note builds H2 back up like Decapitator N (Drive 100, -12 dBFS, "
               "steady H2 " + juce::String (ironHeld.h2Dbc, 1) + " dBc; Decapitator -16.7, without the held-note bias -23.5)");

        // The top moves with level: 10.9 kHz re 1 kHz at a level minus the same at small signal. Tube follows the
        // instantaneous level from about -33 dBFS up (flat at -36), Tape its envelope from about -16 dBFS up.
        const auto topShift = [&] (int type, float drive, float amp)
        {
            loadSingleSlot (proc, MT::saturation, { { "satType", (float) type }, { "satDrive", drive }, { "satMix", 100.0f }, { "satSibSafe", 0.0f } });
            double g[2][2] {};
            for (int lvl = 0; lvl < 2; ++lvl)
                for (int f = 0; f < 2; ++f)
                {
                    g[lvl][f] = sineStats (run, 48000.0, f == 0 ? 1000.0 : 10922.0, lvl == 0 ? 0.001f : amp).gainDb;
                    proc.reset();
                }
            return (g[1][1] - g[1][0]) - (g[0][1] - g[0][0]);
        };
        const auto tubeTop = topShift (0, 0.0f, nominal), tubeTopHot = topShift (0, 100.0f, nominal), tubeTopQuiet = topShift (0, 0.0f, 0.02241f);
        check (std::abs (tubeTop + 0.54) < 0.2 && std::abs (tubeTopHot + 1.51) < 0.5 && std::abs (tubeTopQuiet) < 0.1,
               "Saturation Tube's top drops with level like Decapitator T (10.9 kHz re 1 kHz vs small signal: Drive 0 -18 dBFS "
               + juce::String (tubeTop, 2) + ", Drive 100 -18 dBFS " + juce::String (tubeTopHot, 2) + ", Drive 0 -36 dBFS "
               + juce::String (tubeTopQuiet, 2) + " dB; Decapitator -0.54 / -1.51 / 0.00)");
        const auto tapeTop = topShift (2, 0.0f, 0.7088f), tapeTopHot = topShift (2, 100.0f, nominal);
        check (std::abs (tapeTop + 0.56) < 0.2 && std::abs (tapeTopHot + 0.80) < 0.3,
               "Saturation Tape's top drops with level like Decapitator A (10.9 kHz re 1 kHz vs small signal: Drive 0 -6 dBFS "
               + juce::String (tapeTop, 2) + ", Drive 100 -18 dBFS " + juce::String (tapeTopHot, 2) + " dB; Decapitator -0.56 / -0.80)");

        double imd[2][2] {};
        for (int t = 0; t < 2; ++t)
        {
            for (int k = 0; k < 2; ++k)
            {
                loadSingleSlot (proc, MT::saturation, { { "satType", t == 0 ? 0.0f : 2.0f }, { "satDrive", 75.0f },
                                                        { "satMix", 100.0f }, { "satSibSafe", k == 0 ? 0.0f : 100.0f } });
                // 7 kHz + 8.3 kHz "ss": every product of order 2..7 that lands under the sibilance (1.3 .. 5.7 kHz), summed:
                // Decapitator's styles (and so the curves) have level-dependent nulls, so one product alone can sit in one.
                const auto a = toneAmplitudes (run, 48000.0, { { 7000.0, 0.063f }, { 8300.0, 0.063f } },
                                               { 7000.0, 1300.0, 2600.0, 3100.0, 3900.0, 4400.0, 5700.0 });
                double products = 0.0;
                for (size_t i = 1; i < a.size(); ++i) products += a[i] * a[i];
                imd[t][k] = 10.0 * std::log10 (products / (a[0] * a[0]));
            }
        }
        check (imd[0][0] - imd[0][1] > 5.0 && imd[1][0] - imd[1][1] > 5.0,
               "Saturation Sib Safe cuts sibilance IMD: Tube " + juce::String (imd[0][0], 1) + " -> " + juce::String (imd[0][1], 1)
               + " dBc, Tape " + juce::String (imd[1][0], 1) + " -> " + juce::String (imd[1][1], 1) + " dBc");
    }

    // 7b. Saturation Tape in a 1x rack (inside its own 2x): a loud 7.3 kHz "s" at Drive 50 folds almost
    //     nothing back (its 5th, 7th, 9th and 11th harmonics land at 11.5, 3.1, 17.7 and 15.7 kHz).
    {
        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterOversampling", 0.0f); // rack at 1x: Saturation runs its own 2x
        loadSingleSlot (proc, MT::saturation, { { "satType", 2.0f }, { "satDrive", 50.0f }, { "satMix", 100.0f } });
        const auto a = toneAmplitudes ([&] (auto& b) { proc.processBlock (b, noMidi); }, 48000.0, { { 7300.0, 0.5f } },
                                       { 7300.0, 11500.0, 3100.0, 17700.0, 15700.0 });
        double folded = 0.0;
        for (size_t i = 1; i < a.size(); ++i) folded += a[i] * a[i];
        const auto dbc = 10.0 * std::log10 (folded / (a[0] * a[0]) + 1.0e-30);
        check (dbc < -75.0, "Saturation Tape in a 1x rack, Drive 50, -6 dBFS 7.3 kHz: folded harmonics " + juce::String (dbc, 1) + " dBc");
    }

    // 7b2. EQ 1A (EQP-1A, Tools/PultecReference; VINTAGE fitted to Waves PuigTec, MODERN to IK T-RackS EQP-1A):
    //      in the rack at 44.1 / 48 kHz 1x (its own 4x) and 48 kHz 2x (its own 2x) each voicing tracks its analog
    //      curve to 20 kHz, lands on its reference's measured points, adds its tube's harmonics, and EQ 1A
    //      stays sample-aligned with the dry path at every rate.
    {
        struct Point { std::vector<std::pair<const char*, float>> set; double hz, ikDb; };
        // Reference grid values minus the reference's own level at 1 kHz flat (EQ 1A is 0 dB there):
        // MODERN (eqpVoice 1) = IK (+0.13 dB flat), VINTAGE (eqpVoice 0) = PuigTec (+1.15 dB flat).
        const std::vector<Point> ik {
            { { { "eqpVoice", 0.0f }, { "eqpLf", 2.0f }, { "eqpLb", 10.0f } }, 59.4, 13.82 },
            { { { "eqpVoice", 0.0f }, { "eqpLf", 2.0f }, { "eqpLb", 10.0f } }, 195.6, 6.73 },
            { { { "eqpVoice", 0.0f }, { "eqpLf", 2.0f }, { "eqpLa", 10.0f } }, 98.3, -15.66 },
            { { { "eqpVoice", 0.0f }, { "eqpLf", 2.0f }, { "eqpLb", 10.0f }, { "eqpLa", 10.0f } }, 407.3, -4.16 },
            { { { "eqpVoice", 0.0f }, { "eqpHf", 3.0f }, { "eqpHb", 10.0f }, { "eqpBw", 5.0f } }, 8022.6, 11.37 },
            { { { "eqpVoice", 0.0f }, { "eqpHf", 3.0f }, { "eqpHb", 10.0f }, { "eqpBw", 0.0f } }, 8022.6, 14.95 },
            { { { "eqpVoice", 0.0f }, { "eqpHf", 6.0f }, { "eqpHb", 10.0f }, { "eqpBw", 10.0f } }, 15959.7, 9.09 },
            { { { "eqpVoice", 0.0f }, { "eqpAs", 1.0f }, { "eqpHa", 10.0f } }, 10089.8, -13.24 },
            { { { "eqpVoice", 0.0f }, { "eqpAs", 1.0f }, { "eqpHa", 10.0f } }, 3062.8, -6.95 },
            { { { "eqpVoice", 1.0f }, { "eqpLf", 2.0f }, { "eqpLb", 10.0f } }, 60.0, 13.57 },          { { { "eqpVoice", 1.0f }, { "eqpLf", 2.0f }, { "eqpLb", 10.0f } }, 200.0, 7.27 },
            { { { "eqpVoice", 1.0f }, { "eqpLf", 2.0f }, { "eqpLa", 10.0f } }, 100.0, -14.93 },        { { { "eqpVoice", 1.0f }, { "eqpLf", 2.0f }, { "eqpLb", 10.0f }, { "eqpLa", 10.0f } }, 400.0, -2.83 },
            { { { "eqpVoice", 1.0f }, { "eqpHf", 3.0f }, { "eqpHb", 10.0f }, { "eqpBw", 5.0f } }, 8000.0, 14.77 },
            { { { "eqpVoice", 1.0f }, { "eqpHf", 3.0f }, { "eqpHb", 10.0f }, { "eqpBw", 0.0f } }, 8000.0, 19.57 },
            { { { "eqpVoice", 1.0f }, { "eqpHf", 6.0f }, { "eqpHb", 10.0f }, { "eqpBw", 10.0f } }, 16000.0, 12.27 },
            { { { "eqpVoice", 1.0f }, { "eqpAs", 1.0f }, { "eqpHa", 10.0f } }, 10000.0, -13.83 },      { { { "eqpVoice", 1.0f }, { "eqpAs", 1.0f }, { "eqpHa", 10.0f } }, 3000.0, -5.53 } };
        double worstCurve = 0.0, worstIk = 0.0;
        for (const auto& [sr, os] : { std::pair { 44100.0, 0.0f }, std::pair { 48000.0, 0.0f }, std::pair { 48000.0, 1.0f } })
        {
            VoxalistAudioProcessor proc;
            proc.prepareToPlay (sr, 256);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterOversampling", os);
            const auto run = [&] (auto& b) { proc.processBlock (b, noMidi); };
            for (const auto& p : ik)
            {
                loadSingleSlot (proc, MT::pultec, {});
                for (const auto& kv : p.set) VoxalistPresets::setPlainValue (proc.getApvts(), VoxalistRack::slotParamId (0, kv.first), kv.second);
                proc.reset();
                PultecModule::Settings s;
                const auto v = [&] (const char* id, float d) { for (const auto& kv : p.set) if (juce::String (kv.first) == id) return kv.second; return d; };
                s.voice = (int) v ("eqpVoice", 0.0f);
                s.lowFreq = (int) v ("eqpLf", 1.0f); s.lowBoost = v ("eqpLb", 0.0f); s.lowAtten = v ("eqpLa", 0.0f);
                s.highFreq = (int) v ("eqpHf", 5.0f); s.highBoost = v ("eqpHb", 0.0f); s.bandwidth = v ("eqpBw", 10.0f);
                s.attenSel = (int) v ("eqpAs", 1.0f); s.highAtten = v ("eqpHa", 0.0f);
                // Whole-Hz tones, a whole-second DFT: exact through EQ 1A's large low-end phase shifts.
                for (double hz : { std::round (p.hz), std::round (20000.0 * sr / 48000.0 * 0.9) })
                {
                    const auto db = 20.0 * std::log10 (toneAmplitudes (run, sr, { { hz, 0.05f } }, { hz }, 0.25)[0] / 0.05);
                    worstCurve = juce::jmax (worstCurve, std::abs (db - PultecModule::responseDb (s, hz)));
                    if (hz == std::round (p.hz)) worstIk = juce::jmax (worstIk, std::abs (db - p.ikDb));
                }
            }
        }
        check (worstCurve < 0.5 && worstIk < 0.5, "EQ 1A VINTAGE / MODERN in 44.1 / 48 kHz racks (1x, 2x) track their analog curves to 18 kHz (worst "
               + juce::String (worstCurve, 2) + " dB) and PuigTec's / IK's measured points (worst " + juce::String (worstIk, 2) + " dB)");

        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterOversampling", 0.0f);
        const auto nominal = (float) (std::sqrt (2.0) * std::pow (10.0, -18.0 / 20.0));
        const auto runEq = [&] (auto& b) { proc.processBlock (b, noMidi); };
        loadSingleSlot (proc, MT::pultec, { { "eqpVoice", 1.0f } });
        const auto tube = sineStats (runEq, 48000.0, 1000.0, nominal);
        check (std::abs (tube.h2Dbc + 68.3) < 1.5 && std::abs (tube.h3Dbc + 82.1) < 2.0 && std::abs (tube.gainDb) < 0.05,
               "EQ 1A MODERN tube: H2 " + juce::String (tube.h2Dbc, 1) + " / H3 " + juce::String (tube.h3Dbc, 1)
               + " dBc at -18 dBFS RMS (IK -68.3 / -82.1, the same 63 Hz-5 kHz), flat gain " + juce::String (tube.gainDb, 3) + " dB");
        loadSingleSlot (proc, MT::pultec, { { "eqpVoice", 0.0f } });
        const auto vMid = sineStats (runEq, 48000.0, 1013.0, nominal), vLow = sineStats (runEq, 48000.0, 117.0, nominal);
        const auto vQuiet = sineStats (runEq, 48000.0, 63.0, nominal * 0.25f); // -30 dBFS: H2 falls 1 dB per dB, low end included
        check (std::abs (vMid.h2Dbc + 58.5) < 1.5 && std::abs (vMid.h3Dbc + 62.8) < 2.0 && std::abs (vLow.h2Dbc + 58.5) < 1.5
               && std::abs (vQuiet.h2Dbc + 69.8) < 1.5 && std::abs (vMid.gainDb) < 0.1,
               "EQ 1A VINTAGE tube, the same at every frequency: 1 kHz H2 " + juce::String (vMid.h2Dbc, 1) + " / H3 " + juce::String (vMid.h3Dbc, 1)
               + " dBc (PuigTec -58.5 / -62.8), 117 Hz H2 " + juce::String (vLow.h2Dbc, 1) + " (-58.5) at -18 dBFS RMS; 63 Hz H2 at -30 dBFS "
               + juce::String (vQuiet.h2Dbc, 1) + " (-69.8)");

        double worstResidual = -200.0;
        for (const auto& [sr, os] : { std::pair { 48000.0, 0.0f }, std::pair { 48000.0, 1.0f }, std::pair { 96000.0, 0.0f }, std::pair { 44100.0, 2.0f } })
        {
            VoxalistAudioProcessor eq, ref;
            eq.prepareToPlay (sr, 256); ref.prepareToPlay (sr, 256);
            for (auto* p : { &eq, &ref }) VoxalistPresets::setPlainValue (p->getApvts(), "masterOversampling", os);
            loadSingleSlot (eq, MT::pultec, { { "eqpVoice", 1.0f } });
            loadSingleSlot (ref, MT::empty, {});
            juce::AudioBuffer<float> a (2, 256), b (2, 256);
            for (int blk = 0; blk < 20; ++blk) { a.clear(); b.clear(); eq.processBlock (a, noMidi); ref.processBlock (b, noMidi); }
            const int extra = eq.getLatencySamples() - ref.getLatencySamples();
            std::vector<float> ya, yb;
            for (int blk = 0; blk < 200; ++blk)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const auto x = 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 6000.0 * (blk * 256 + i) / sr);
                    a.setSample (0, i, x); a.setSample (1, i, x);
                }
                b.makeCopyOf (a);
                eq.processBlock (a, noMidi); ref.processBlock (b, noMidi);
                for (int i = 0; i < 256; ++i) { ya.push_back (a.getSample (0, i)); yb.push_back (b.getSample (0, i)); }
            }
            double e = 0.0, r = 0.0;
            for (size_t k = 20000; k + (size_t) juce::jmax (0, extra) < ya.size(); ++k)
            {
                const auto d = (double) ya[k + (size_t) juce::jmax (0, extra)] - yb[k];
                e += d * d; r += (double) yb[k] * yb[k];
            }
            worstResidual = juce::jmax (worstResidual, 10.0 * std::log10 (e / r + 1.0e-30) + (extra < 0 ? 200.0 : 0.0));
        }
        // ~-34 dB is the unit's own top lift (0.9 degrees at 6 kHz, IK measures +1); one sample off reads ~-2 dB.
        check (worstResidual < -30.0, "EQ 1A flat stays sample-aligned with the dry path (48k 1x/2x, 96k 1x, 44.1k 4x): residual "
               + juce::String (worstResidual, 1) + " dB at 6 kHz");
    }

    // 7b3. EQ 1A in every slot through host rate / block / rack oversampling changes, incl. the low host rates where
    //      a 2x / 4x rack puts the slot below 88.2 kHz (its own oversamplers are sized for 1x / 2x slot blocks only).
    {
        VoxalistAudioProcessor proc;
        for (int sl = 0; sl < VoxalistRack::numSlots; ++sl) proc.setSlotModuleType (sl, MT::pultec);
        bool finite = true;
        for (int os : { 0, 1, 2 })
            for (const auto& [sr, bs] : { std::pair { 11025.0, 4096 }, std::pair { 22050.0, 64 }, std::pair { 44100.0, 512 },
                                          std::pair { 8000.0, 8192 }, std::pair { 96000.0, 137 }, std::pair { 192000.0, 4096 } })
            {
                VoxalistPresets::setPlainValue (proc.getApvts(), "masterOversampling", (float) os);
                proc.prepareToPlay (sr, bs);
                juce::AudioBuffer<float> b (2, bs);
                for (int k = 0; k < 6; ++k)
                {
                    for (int i = 0; i < bs; ++i) { b.setSample (0, i, 0.3f * (float) std::sin (0.05 * i)); b.setSample (1, i, b.getSample (0, i)); }
                    proc.processBlock (b, noMidi);
                    for (int i = 0; i < bs; ++i) finite = finite && std::isfinite (b.getSample (0, i)) && std::abs (b.getSample (0, i)) < 8.0f;
                }
            }
        check (finite, "EQ 1A in every slot survives 8-192 kHz hosts, 64-8192 blocks, rack 1x/2x/4x (finite, bounded)");
    }

    // 7b4. EQ 73 (Neve 1073, Tools/N73Reference; BTQ fitted to Waves Scheps 73, VNTG to IK T-RackS EQ-73): in 44.1 / 48 kHz
    //      racks (1x, 2x) each voicing tracks its analog curve and lands on its reference's measured points; BTQ's PreAmp
    //      switch and Drive and VNTG's Line / Mic add their reference's harmonics at its gain; BTQ's linear path stays
    //      sample-aligned; every slot survives rate / block / rack changes.
    {
        struct Point { std::vector<std::pair<const char*, float>> set; double hz, schepsDb; };
        // Scheps 73 (PreAmp 0 L, Low 110 Hz and High on at 0 dB unless set), its responses at these frequencies.
        const std::vector<Point> scheps {
            { { { "n73Lf", 1.0f }, { "n73Lg", 15.0f } }, 30.0, 15.62 },   { { { "n73Lf", 3.0f }, { "n73Lg", -15.0f } }, 100.0, -14.50 },
            { { { "n73Lf", 4.0f }, { "n73Lg", 9.0f } }, 200.0, 7.87 },    { { { "n73Mf", 0.0f }, { "n73Mg", 15.0f } }, 360.0, 14.31 },
            { { { "n73Mf", 2.0f }, { "n73Mg", -15.0f } }, 1600.0, -14.81 }, { { { "n73Mf", 4.0f }, { "n73Mg", 9.0f } }, 4800.0, 9.06 },
            { { { "n73Mf", 6.0f }, { "n73Mg", 15.0f } }, 10000.0, 14.98 }, { { { "n73Hg", 15.0f } }, 16000.0, 14.31 },
            { { { "n73Hg", -15.0f } }, 12000.0, -13.50 },                 { { { "n73Hpf", 2.0f } }, 60.0, -5.15 },
            { { { "n73Hpf", 4.0f } }, 300.0, -2.97 },                      { {}, 400.0, -0.68 },
            { { { "n73Lf", 0.0f } }, 400.0, 0.22 } };
        double worstCurve = 0.0, worstScheps = 0.0;
        for (const auto& [sr, os] : { std::pair { 44100.0, 0.0f }, std::pair { 48000.0, 0.0f }, std::pair { 48000.0, 1.0f } })
        {
            VoxalistAudioProcessor proc;
            proc.prepareToPlay (sr, 256);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterOversampling", os);
            const auto run = [&] (auto& b) { proc.processBlock (b, noMidi); };
            for (const auto& p : scheps)
            {
                loadSingleSlot (proc, MT::neve73, { { "n73Voice", 1.0f } });
                for (const auto& kv : p.set) VoxalistPresets::setPlainValue (proc.getApvts(), VoxalistRack::slotParamId (0, kv.first), kv.second);
                proc.reset();
                const auto v = [&] (const char* id, float d) { for (const auto& kv : p.set) if (juce::String (kv.first) == id) return kv.second; return d; };
                Neve73Module::Settings s;
                s.voice = Neve73Module::btq;
                s.hpf = (int) v ("n73Hpf", 0.0f); s.lowFreq = (int) v ("n73Lf", 3.0f); s.lowGain = v ("n73Lg", 0.0f);
                s.midFreq = (int) v ("n73Mf", 2.0f); s.midGain = v ("n73Mg", 0.0f); s.highGain = v ("n73Hg", 0.0f);
                for (double hz : { p.hz, std::round (20000.0 * sr / 48000.0 * 0.9) })
                {
                    const auto db = 20.0 * std::log10 (toneAmplitudes (run, sr, { { hz, 0.05f } }, { hz }, 0.25)[0] / 0.05);
                    worstCurve = juce::jmax (worstCurve, std::abs (db - Neve73Module::responseDb (s, hz)));
                    if (hz == p.hz) worstScheps = juce::jmax (worstScheps, std::abs (db - p.schepsDb));
                }
            }
        }
        check (worstCurve < 0.25 && worstScheps < 0.25, "EQ 73 BTQ in 44.1 / 48 kHz racks (1x, 2x) tracks its analog curve to 18 kHz (worst "
               + juce::String (worstCurve, 2) + " dB) and Scheps 73's measured points (worst " + juce::String (worstScheps, 2) + " dB)");

        // VNTG: IK EQ-73 at -30 dBFS (Line, Input / Output 0), its whole response at these frequencies (preamp low end and
        // the EQ-in response included; Low off unless set, as IK starts).
        const std::vector<Point> ik {
            { { { "n73Lf", 1.0f }, { "n73Lg", 15.0f } }, 30.0, 16.60 },    { { { "n73Lf", 3.0f }, { "n73Lg", -15.0f } }, 100.0, -14.66 },
            { { { "n73Lf", 4.0f }, { "n73Lg", 9.0f } }, 200.0, 7.21 },     { { { "n73Mf", 0.0f }, { "n73Mg", 15.0f } }, 360.0, 16.80 },
            { { { "n73Mf", 2.0f }, { "n73Mg", -15.0f } }, 1600.0, -15.53 }, { { { "n73Mf", 4.0f }, { "n73Mg", 9.0f } }, 4800.0, 7.90 },
            { { { "n73Mf", 5.0f }, { "n73Mg", 15.0f } }, 7200.0, 16.61 },  { { { "n73Hg", 15.0f } }, 16000.0, 15.23 },
            { { { "n73Hg", -15.0f } }, 12000.0, -15.66 },                 { { { "n73Hpf", 2.0f } }, 60.0, -2.42 },
            { { { "n73Hpf", 4.0f } }, 300.0, -1.04 },                      { {}, 400.0, 0.36 },
            { { { "n73Lf", 3.0f } }, 400.0, 0.32 },
            // IK's +-16 ends, and Low x High together (the interaction bells)
            { { { "n73Mf", 0.0f }, { "n73Mg", 16.0f } }, 360.0, 19.61 },   { { { "n73Lf", 2.0f }, { "n73Lg", -16.0f } }, 60.0, -17.14 },
            { { { "n73Hg", 16.0f } }, 16000.0, 17.17 },
            { { { "n73Lf", 3.0f }, { "n73Lg", 15.0f }, { "n73Hg", 15.0f } }, 700.0, -0.48 },
            { { { "n73Lf", 4.0f }, { "n73Lg", 15.0f }, { "n73Hg", -15.0f } }, 1500.0, -2.41 },
            { { { "n73Lf", 1.0f }, { "n73Lg", -15.0f }, { "n73Hg", 15.0f } }, 1000.0, 1.93 } };
        worstCurve = 0.0; double worstIk = 0.0;
        for (const auto& [sr, os] : { std::pair { 44100.0, 0.0f }, std::pair { 48000.0, 0.0f }, std::pair { 48000.0, 1.0f } })
        {
            VoxalistAudioProcessor proc;
            proc.prepareToPlay (sr, 256);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterOversampling", os);
            const auto run = [&] (auto& b) { proc.processBlock (b, noMidi); };
            for (const auto& p : ik)
            {
                loadSingleSlot (proc, MT::neve73, { { "n73Voice", 0.0f }, { "n73Lf", 0.0f } });
                for (const auto& kv : p.set) VoxalistPresets::setPlainValue (proc.getApvts(), VoxalistRack::slotParamId (0, kv.first), kv.second);
                proc.reset();
                const auto v = [&] (const char* id, float d) { for (const auto& kv : p.set) if (juce::String (kv.first) == id) return kv.second; return d; };
                Neve73Module::Settings s;
                s.voice = Neve73Module::vntg;
                s.hpf = (int) v ("n73Hpf", 0.0f); s.lowFreq = (int) v ("n73Lf", 0.0f); s.lowGain = v ("n73Lg", 0.0f);
                s.midFreq = (int) v ("n73Mf", 2.0f); s.midGain = v ("n73Mg", 0.0f); s.highGain = v ("n73Hg", 0.0f);
                for (double hz : { p.hz, std::round (20000.0 * sr / 48000.0 * 0.9) })
                {
                    const auto db = 20.0 * std::log10 (toneAmplitudes (run, sr, { { hz, 0.05f } }, { hz }, 0.25)[0] / 0.05);
                    worstCurve = juce::jmax (worstCurve, std::abs (db - Neve73Module::linearDb (s, hz)));
                    if (hz == p.hz) worstIk = juce::jmax (worstIk, std::abs (db - p.schepsDb));
                }
            }
        }
        // 0.3: on the steep skirt of a +15 dB 7.2 kHz bell at 18 kHz the TPT warp reads ~0.28 dB (BTQ's reads 0.23).
        check (worstCurve < 0.3 && worstIk < 0.3, "EQ 73 VNTG in 44.1 / 48 kHz racks (1x, 2x) tracks its analog curve to 18 kHz (worst "
               + juce::String (worstCurve, 2) + " dB) and IK EQ-73's measured points (worst " + juce::String (worstIk, 2) + " dB)");

        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterOversampling", 0.0f);
        const auto run = [&] (auto& b) { proc.processBlock (b, noMidi); };
        const auto level = [] (double dbfsRms) { return (float) (std::sqrt (2.0) * std::pow (10.0, dbfsRms / 20.0)); };
        struct Harm { float pre, drive; double dbfsRms, gainDb, h2, h3; };
        // Scheps 73 (EQ out) at 1 kHz: PreAmp steps 0 L, -20 L, -20 M, -50 M, -80 M (index 2, 6, 7, 13, 19); Drive -20 M / -35 M.
        const std::vector<Harm> refs { { 2, 0, -18, 0.00, -96.2, -112.2 }, { 6, 0, -18, 0.02, -66.6, -78.2 }, { 7, 0, -18, 0.00, -46.4, -100.1 },
                                       { 13, 0, -18, 0.09, -32.2, -67.7 }, { 19, 0, -18, 0.82, -30.8, -48.8 }, { 19, 0, -6, 0.91, -30.6, -58.9 },
                                       { 7, 1, -30, 1.96, -21.2, -30.8 }, { 7, 1, -6, -4.15, -17.5, -11.5 }, { 10, 1, -18, 7.90, -17.1, -11.1 } };
        double worstGain = 0.0, worstH = 0.0;
        for (const auto& r : refs)
        {
            loadSingleSlot (proc, MT::neve73, { { "n73Voice", 1.0f }, { "n73Eq", 0.0f }, { "n73Pre", r.pre }, { "n73Drive", r.drive } });
            const auto st = sineStats (run, 48000.0, 1000.0, level (r.dbfsRms));
            worstGain = juce::jmax (worstGain, std::abs (st.gainDb - r.gainDb));
            worstH = juce::jmax (worstH, juce::jmax (std::abs (st.h2Dbc - r.h2), r.h3 > -100.0 ? std::abs (st.h3Dbc - r.h3) : 0.0));
        }
        check (worstGain < 0.1 && worstH < 1.5, "EQ 73 BTQ PreAmp steps and Drive at 1 kHz: gain within " + juce::String (worstGain, 3)
               + " dB, H2 / H3 within " + juce::String (worstH, 2) + " dB of Scheps 73");

        // VNTG Line / Mic (EQ out, Output -8 dB so the clip stays under the ceiling) against IK EQ-73 at 1 kHz.
        struct IkHarm { float mic; double dbfsRms, gainDb, h2, h3; };
        const std::vector<IkHarm> ikRefs { { 0, -18, -0.02, -62.1, -200.0 }, { 0, -3, -0.32, -30.2, -31.5 }, { 0, 0, -1.34, -18.5, -22.3 },
                                           { 0, 4, -3.78, -16.5, -15.8 }, { 1, -18, 2.89, -50.1, -47.5 }, { 1, -12, 2.66, -46.2, -39.1 },
                                           { 1, -6, 2.13, -41.5, -31.9 } };
        double worstIkGain = 0.0, worstIkH = 0.0;
        for (const auto& r : ikRefs)
        {
            loadSingleSlot (proc, MT::neve73, { { "n73Voice", 0.0f }, { "n73Eq", 0.0f }, { "n73Mic", r.mic }, { "n73Out", -8.0f } });
            const auto st = sineStats (run, 48000.0, 1000.0, level (r.dbfsRms));
            worstIkGain = juce::jmax (worstIkGain, std::abs (st.gainDb + 8.0 - r.gainDb));
            worstIkH = juce::jmax (worstIkH, juce::jmax (std::abs (st.h2Dbc - r.h2), r.h3 > -100.0 ? std::abs (st.h3Dbc - r.h3) : 0.0));
        }
        check (worstIkGain < 0.3 && worstIkH < 4.0, "EQ 73 VNTG Line / Mic at 1 kHz: gain within " + juce::String (worstIkGain, 2)
               + " dB, H2 / H3 within " + juce::String (worstIkH, 2) + " dB of IK EQ-73");

        // VNTG's level-independent even term (EQ out, Line, -30 dBFS) against IK EQ-73: H2 / H4 / H6 at 300 Hz and 1 kHz.
        struct IkEven { double hz, h2, h4, h6; };
        double worstEven = 0.0;
        for (const auto& r : { IkEven { 300.0, -67.8, -79.2, -83.1 }, IkEven { 1000.0, -62.2, -69.4, -73.0 } })
        {
            loadSingleSlot (proc, MT::neve73, { { "n73Voice", 0.0f }, { "n73Eq", 0.0f } });
            const auto a = toneAmplitudes (run, 48000.0, { { r.hz, level (-30.0) } }, { r.hz, 2.0 * r.hz, 4.0 * r.hz, 6.0 * r.hz });
            const auto dbc = [&] (size_t k) { return 20.0 * std::log10 (a[k] / a[0] + 1.0e-15); };
            worstEven = juce::jmax (worstEven, std::abs (dbc (1) - r.h2), std::abs (dbc (2) - r.h4), std::abs (dbc (3) - r.h6));
        }
        check (worstEven < 1.5, "EQ 73 VNTG even term (EQ out, -30 dBFS) at 300 Hz / 1 kHz: H2 / H4 / H6 within "
               + juce::String (worstEven, 2) + " dB of IK EQ-73");

        // PreAmp off, EQ out = Input / Output only: the slot's padded latency keeps it on the dry path's sample.
        double worstResidual = -300.0;
        for (const auto& [sr, os] : { std::pair { 48000.0, 0.0f }, std::pair { 48000.0, 1.0f }, std::pair { 96000.0, 0.0f }, std::pair { 44100.0, 2.0f } })
        {
            VoxalistAudioProcessor eq, ref;
            eq.prepareToPlay (sr, 256); ref.prepareToPlay (sr, 256);
            for (auto* p : { &eq, &ref }) VoxalistPresets::setPlainValue (p->getApvts(), "masterOversampling", os);
            loadSingleSlot (eq, MT::neve73, { { "n73Voice", 1.0f }, { "n73PreOn", 0.0f }, { "n73Eq", 0.0f } });
            loadSingleSlot (ref, MT::empty, {});
            juce::AudioBuffer<float> a (2, 256), b (2, 256);
            for (int blk = 0; blk < 20; ++blk) { a.clear(); b.clear(); eq.processBlock (a, noMidi); ref.processBlock (b, noMidi); }
            const int extra = eq.getLatencySamples() - ref.getLatencySamples();
            std::vector<float> ya, yb;
            for (int blk = 0; blk < 120; ++blk)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const auto x = 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 6000.0 * (blk * 256 + i) / sr);
                    a.setSample (0, i, x); a.setSample (1, i, x);
                }
                b.makeCopyOf (a);
                eq.processBlock (a, noMidi); ref.processBlock (b, noMidi);
                for (int i = 0; i < 256; ++i) { ya.push_back (a.getSample (0, i)); yb.push_back (b.getSample (0, i)); }
            }
            double e = 0.0, rr = 0.0;
            for (size_t k = 15000; k + (size_t) juce::jmax (0, extra) < ya.size(); ++k)
            {
                const auto d = (double) ya[k + (size_t) juce::jmax (0, extra)] - yb[k];
                e += d * d; rr += (double) yb[k] * yb[k];
            }
            worstResidual = juce::jmax (worstResidual, 10.0 * std::log10 (e / rr + 1.0e-30) + (extra < 0 ? 300.0 : 0.0));
        }
        // ~-59 dB is the oversampling filters' own ripple (0.01 dB); one sample off reads ~-2 dB.
        check (worstResidual < -50.0, "EQ 73 BTQ with PreAmp off + EQ out stays sample-aligned with the dry path (48k 1x/2x, 96k 1x, 44.1k 4x): residual "
               + juce::String (worstResidual, 1) + " dB at 6 kHz");

        VoxalistAudioProcessor all;
        for (int sl = 0; sl < VoxalistRack::numSlots; ++sl) all.setSlotModuleType (sl, MT::neve73);
        for (int sl = 0; sl < 2; ++sl) VoxalistPresets::setPlainValue (all.getApvts(), VoxalistRack::slotParamId (sl, "n73Voice"), 1.0f);
        VoxalistPresets::setPlainValue (all.getApvts(), VoxalistRack::slotParamId (2, "n73Mic"), 1.0f);  // VNTG Mic, Input +20
        VoxalistPresets::setPlainValue (all.getApvts(), VoxalistRack::slotParamId (2, "n73In"), 20.0f);
        VoxalistPresets::setPlainValue (all.getApvts(), VoxalistRack::slotParamId (3, "n73Hg"), 15.0f);
        VoxalistPresets::setPlainValue (all.getApvts(), VoxalistRack::slotParamId (0, "n73Drive"), 1.0f);
        VoxalistPresets::setPlainValue (all.getApvts(), VoxalistRack::slotParamId (0, "n73Pre"), 19.0f);
        VoxalistPresets::setPlainValue (all.getApvts(), VoxalistRack::slotParamId (1, "n73Lg"), 15.0f);
        VoxalistPresets::setPlainValue (all.getApvts(), VoxalistRack::slotParamId (1, "n73Hpf"), 4.0f);
        bool finite = true;
        for (int os : { 0, 1, 2 })
            for (const auto& [sr, bs] : { std::pair { 11025.0, 4096 }, std::pair { 44100.0, 512 }, std::pair { 8000.0, 8192 },
                                          std::pair { 96000.0, 137 }, std::pair { 192000.0, 4096 } })
            {
                VoxalistPresets::setPlainValue (all.getApvts(), "masterOversampling", (float) os);
                all.prepareToPlay (sr, bs);
                juce::AudioBuffer<float> b (2, bs);
                for (int k = 0; k < 6; ++k)
                {
                    for (int i = 0; i < bs; ++i) { b.setSample (0, i, 0.3f * (float) std::sin (0.05 * i)); b.setSample (1, i, b.getSample (0, i)); }
                    all.processBlock (b, noMidi);
                    for (int i = 0; i < bs; ++i) finite = finite && std::isfinite (b.getSample (0, i)) && std::abs (b.getSample (0, i)) < 8.0f;
                }
            }
        check (finite, "EQ 73 in every slot (BTQ on Drive -80 M, VNTG Mic at +20 dB) survives 8-192 kHz hosts, 64-8192 blocks, rack 1x/2x/4x (finite, bounded)");
    }

    // 7c. MUTE silences the whole output (ACTIVE on and off) and lets it back when released.
    {
        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        loadSingleSlot (proc, MT::saturation, { { "satDrive", 50.0f } });
        const auto level = [&]
        {
            return toneAmplitudes ([&] (auto& b) { proc.processBlock (b, noMidi); }, 48000.0, { { 1000.0, 0.25f } }, { 1000.0 }, 0.5)[0];
        };
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterMute", 1.0f);
        const auto mutedOn = level();
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterPower", 0.0f);
        const auto mutedOff = level();
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterMute", 0.0f);
        const auto back = level();
        check (mutedOn < 1.0e-6 && mutedOff < 1.0e-6 && std::abs (20.0 * std::log10 (back / 0.25)) < 0.1,
               "MUTE: output " + juce::String (20.0 * std::log10 (mutedOn + 1.0e-12), 1) + " dBFS (ACTIVE on), "
               + juce::String (20.0 * std::log10 (mutedOff + 1.0e-12), 1) + " (off); unmuted dry " + juce::String (20.0 * std::log10 (back / 0.25), 2) + " dB");
    }

    // 8. Tone air band tracks the analog 1st-order shelf (incl. 20/40 kHz corners above Nyquist).
    {
        double worst = 0.0;
        for (double sr : { 44100.0, 48000.0 })
        {
            for (int corner = 0; corner < 3; ++corner)
            {
                for (float airDb : { 6.0f, 12.0f })
                {
                    ToneShaperModule ts;
                    ts.prepare ({ sr, 256, 2 });
                    ts.setParameters (0.0f, 0.0f, 0.0f, airDb, corner, 0.0f);
                    ts.reset();
                    const double fc = corner == 0 ? 10000.0 : (corner == 1 ? 20000.0 : 40000.0);
                    const double g = std::pow (10.0, airDb / 20.0);
                    for (double f : { 1000.0, 5000.0, 10000.0, 15000.0, 18000.0 })
                    {
                        const auto r = (f / fc) * (f / fc);
                        const auto analogDb = 10.0 * std::log10 ((1.0 + g * g * r) / (1.0 + r));
                        const auto measured = measureSineGainDb ([&] (auto& b) { ts.process (b); }, sr, (float) f, 0.1f);
                        worst = juce::jmax (worst, std::abs ((double) measured - analogDb));
                    }
                }
            }
        }
        check (worst < 0.25, "Air band matches the analog shelf within 0.25 dB to 18 kHz at 44.1/48 kHz, 10/20/40 kHz (worst "
                             + juce::String (worst, 3) + " dB)");
    }

    // 9. Compressor rack extras: SC HPF keeps an 80 Hz plosive from ducking the voice; Mix 0 = dry.
    {
        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        const auto run = [&] (auto& b) { proc.processBlock (b, noMidi); };
        bool immune = true;
        juce::String report;
        for (const auto m : { MT::platComp, MT::classic160, MT::busVca, MT::blackFet, MT::opto2A, MT::opto3A, MT::dynamix, MT::renVox })
        {
            double level[3];
            for (int k = 0; k < 3; ++k)
            {
                loadSingleSlot (proc, m, { { "compScHpf", k == 1 ? 160.0f : 20.0f } });
                std::vector<std::pair<double, float>> tones { { 1000.0, 0.1f } };
                if (k < 2) tones.push_back ({ 80.0, 0.5f });
                level[k] = 20.0 * std::log10 (toneAmplitudes (run, 48000.0, tones, { 1000.0 }, 1.5)[0] / 0.1);
            }
            const auto extraOff = level[2] - level[0], extraHpf = level[2] - level[1];
            immune = immune && extraHpf < 0.5 * extraOff;
            report << " " << juce::String (extraOff, 1) << "->" << juce::String (extraHpf, 1);
        }
        check (immune, "SC HPF 160 Hz at least halves the ducking an 80 Hz plosive causes on every compressor (dB:" + report + ")");

        VoxalistAudioProcessor dryRef;
        dryRef.prepareToPlay (48000.0, 256);
        loadSingleSlot (dryRef, MT::empty, {});
        loadSingleSlot (proc, MT::blackFet, { { "compMix", 0.0f }, { "fetIn", 12.0f } });
        double worstDiff = 0.0;
        juce::AudioBuffer<float> a (2, 256), b (2, 256);
        for (int blk = 0; blk < 200; ++blk)
        {
            for (int i = 0; i < 256; ++i)
            {
                const float s = 0.4f * std::sin (0.07f * (float) (blk * 256 + i));
                a.setSample (0, i, s); a.setSample (1, i, s);
            }
            b.makeCopyOf (a);
            proc.processBlock (a, noMidi);
            dryRef.processBlock (b, noMidi);
            if (blk > 20)
                for (int i = 0; i < 256; ++i)
                    worstDiff = juce::jmax (worstDiff, (double) std::abs (a.getSample (0, i) - b.getSample (0, i)));
        }
        check (worstDiff < 1.0e-6, "Compressor Mix 0% is exactly the dry signal (max diff " + juce::String (worstDiff, 9) + ")");
    }

    // 9b. Gate Lookahead: +10 ms reported latency, the onset passes at full gain, and ACTIVE off
    //     stays exactly the dry signal on the new latency.
    {
        const auto onsetDb = [&] (bool lookahead, int& latency, double& activeOffDiff)
        {
            VoxalistAudioProcessor proc;
            proc.prepareToPlay (48000.0, 256);
            loadSingleSlot (proc, MT::noiseGate, { { "gateStyle", 0.0f }, { "gateThresh", -40.0f }, { "gateRatio", 100.0f },
                                                   { "gateRange", 60.0f }, { "gateAttack", 2.0f }, { "gateHold", 0.0f },
                                                   { "gateLaOn", lookahead ? 1.0f : 0.0f }, { "gateLookahead", 10.0f } });
            juce::AudioBuffer<float> b (2, 256);
            for (int blk = 0; blk < 20; ++blk) { b.clear(); proc.processBlock (b, noMidi); } // latency switch under the fade
            latency = proc.getLatencySamples();
            std::vector<float> in, out;
            for (int blk = 0; blk < 40; ++blk)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const int k = blk * 256 + i;
                    const float x = k >= 4096 ? 0.3f * (float) std::sin (0.13 * k) : 0.0f; // step onset at 4096
                    b.setSample (0, i, x); b.setSample (1, i, x);
                    in.push_back (x);
                }
                proc.processBlock (b, noMidi);
                for (int i = 0; i < 256; ++i) out.push_back (b.getSample (0, i));
            }
            double pi = 0.0, po = 0.0;
            for (int k = 4096; k < 4096 + 48; ++k) { pi += (double) in[(size_t) k] * in[(size_t) k]; po += (double) out[(size_t) (k + latency)] * out[(size_t) (k + latency)]; }

            VoxalistAudioProcessor ref; // empty rack: the same oversampler path, no gate delay
            ref.prepareToPlay (48000.0, 256);
            loadSingleSlot (ref, MT::empty, {});
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterPower", 0.0f);
            for (int blk = 0; blk < 20; ++blk) { b.clear(); proc.processBlock (b, noMidi); b.clear(); ref.processBlock (b, noMidi); }
            const int extra = latency - ref.getLatencySamples();
            activeOffDiff = 0.0;
            std::vector<float> refOut, dryOut;
            juce::AudioBuffer<float> c (2, 256);
            for (int blk = 0; blk < 30; ++blk)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const float x = 0.3f * (float) std::sin (0.031 * (blk * 256 + i));
                    b.setSample (0, i, x); b.setSample (1, i, x);
                }
                c.makeCopyOf (b);
                proc.processBlock (b, noMidi);
                ref.processBlock (c, noMidi);
                for (int i = 0; i < 256; ++i) { dryOut.push_back (b.getSample (0, i)); refOut.push_back (c.getSample (0, i)); }
            }
            for (size_t k = 4000; k < dryOut.size(); ++k)
                activeOffDiff = juce::jmax (activeOffDiff, (double) std::abs (dryOut[k] - refOut[k - (size_t) extra]));
            return 10.0 * std::log10 ((po + 1.0e-30) / (pi + 1.0e-30));
        };
        int latOff = 0, latOn = 0;
        double diffOff = 0.0, diffOn = 0.0;
        const auto dbOff = onsetDb (false, latOff, diffOff), dbOn = onsetDb (true, latOn, diffOn);
        check (latOn - latOff == 480 && dbOn > -0.5 && dbOn > dbOff + 1.0 && diffOn < 1.0e-6,
               "Gate Lookahead adds exactly 10 ms latency (" + juce::String (latOn - latOff) + " samples), passes the onset's first ms at "
               + juce::String (dbOn, 2) + " dB (" + juce::String (dbOff, 2) + " without), ACTIVE off stays aligned (" + juce::String (diffOn, 9) + ")");
    }

    // 9b2. De-Esser Lookahead: exactly 10 ms of latency, and the "s" onset gets the reduction the
    //      rest of the "s" gets (without it the first ms pass while the detector catches up).
    {
        const auto onsetVsSteady = [&] (bool lookahead, int& latency)
        {
            VoxalistAudioProcessor proc;
            proc.prepareToPlay (48000.0, 256);
            loadSingleSlot (proc, MT::deEsser, { { "dsThresh", -44.0f }, { "dsRange", 8.0f }, { "dsMode", 1.0f },
                                                 { "dsLaOn", lookahead ? 1.0f : 0.0f } });
            juce::AudioBuffer<float> b (2, 256);
            for (int blk = 0; blk < 20; ++blk) { b.clear(); proc.processBlock (b, noMidi); } // latency switch under the fade
            latency = proc.getLatencySamples();
            juce::Random rng (3);
            TptSvf band;
            band.set (TptSvf::Mode::bandPass, 48000.0, 7000.0, 1.0);
            const int onset = 12288;
            std::vector<float> in, out;
            for (int blk = 0; blk < 80; ++blk)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const int n = blk * 256 + i;
                    const auto vowel = 0.18f * (float) std::sin (0.0288 * n) + 0.06f * (float) std::sin (0.0864 * n);
                    const auto ess = 0.35f * (float) band.process (rng.nextFloat() * 2.0f - 1.0f);
                    const auto x = n < onset ? vowel : 0.03f * vowel + ess;
                    b.setSample (0, i, x); b.setSample (1, i, x);
                    in.push_back (x);
                }
                proc.processBlock (b, noMidi);
                for (int i = 0; i < 256; ++i) out.push_back (b.getSample (0, i));
            }
            const auto gainDb = [&] (int from, int to)
            {
                double pi = 0.0, po = 0.0;
                for (int k = from; k < to; ++k) { pi += (double) in[(size_t) k] * in[(size_t) k]; po += (double) out[(size_t) (k + latency)] * out[(size_t) (k + latency)]; }
                return 10.0 * std::log10 ((po + 1.0e-30) / (pi + 1.0e-30));
            };
            const auto first = gainDb (onset, onset + 192), steady = gainDb (onset + 2400, onset + 7200); // first 4 ms vs 50-150 ms
            return first - steady; // dB the onset is louder than the treated "s"
        };
        int latOff = 0, latOn = 0;
        const auto leakOff = onsetVsSteady (false, latOff), leakOn = onsetVsSteady (true, latOn);
        check (latOn - latOff == 480 && leakOn < 1.0 && leakOn < leakOff - 3.0,
               "De-Esser Lookahead adds exactly 10 ms (" + juce::String (latOn - latOff) + " samples); the first 4 ms of an \"s\" sit "
               + juce::String (leakOn, 1) + " dB over the treated rest (" + juce::String (leakOff, 1) + " dB without)");
    }

    // 9c. Global Mix 0% = the empty rack exactly (dry on the same oversampling + Lookahead delay);
    //     EXT sidechain keys the Gate and the compressors.
    {
        const auto mixZeroDiff = [&] (bool lookaheadGate)
        {
            VoxalistAudioProcessor proc, ref;
            proc.prepareToPlay (48000.0, 256);
            ref.prepareToPlay (48000.0, 256);
            loadSingleSlot (proc, lookaheadGate ? MT::noiseGate : MT::busVca,
                            { { "gateLaOn", 1.0f }, { "gateThresh", -20.0f }, { "busThresh", -30.0f } });
            proc.setSlotModuleType (1, MT::blackFet);
            proc.setSlotModuleType (2, MT::saturation); // its own 2x adds 31 samples the dry must match
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterMix", 0.0f);
            loadSingleSlot (ref, MT::empty, {});
            juce::AudioBuffer<float> a (2, 256), b (2, 256);
            for (int blk = 0; blk < 60; ++blk) { a.clear(); b.clear(); proc.processBlock (a, noMidi); ref.processBlock (b, noMidi); } // Mix glide + latency fade
            const int extra = proc.getLatencySamples() - ref.getLatencySamples();
            std::vector<float> outA, outB;
            for (int blk = 0; blk < 60; ++blk)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const float x = 0.4f * (float) std::sin (0.021 * (blk * 256 + i)) * (float) std::sin (0.0007 * (blk * 256 + i));
                    a.setSample (0, i, x); a.setSample (1, i, x);
                }
                b.makeCopyOf (a);
                proc.processBlock (a, noMidi);
                ref.processBlock (b, noMidi);
                for (int i = 0; i < 256; ++i) { outA.push_back (a.getSample (0, i)); outB.push_back (b.getSample (0, i)); }
            }
            double worst = 0.0;
            for (size_t k = 2000; k < outA.size(); ++k)
                worst = juce::jmax (worst, (double) std::abs (outA[k] - outB[k - (size_t) extra]));
            return std::make_pair (worst, extra);
        };
        const auto [compDiff, compExtra] = mixZeroDiff (false);
        const auto [gateDiff, gateExtra] = mixZeroDiff (true);
        check (compDiff < 1.0e-6 && gateDiff < 1.0e-6 && compExtra == 31 && gateExtra == 480 + 31,
               "Global Mix 0% nulls against the empty rack, compressors, Saturation (+" + juce::String (compExtra)
               + " samples) and a Lookahead gate (max diff " + juce::String (compDiff, 9) + " / " + juce::String (gateDiff, 9) + ")");

        // EXT: quiet tone in, loud key only in the second half.
        const auto keyed = [&] (MT type, std::initializer_list<std::pair<const char*, float>> overrides, bool ext)
        {
            VoxalistAudioProcessor proc;
            auto layout = proc.getBusesLayout();
            layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
            const bool ok = proc.setBusesLayout (layout);
            proc.prepareToPlay (48000.0, 256);
            loadSingleSlot (proc, type, overrides);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterScSource", ext ? 1.0f : 0.0f);
            juce::AudioBuffer<float> io (4, 256);
            double first = 0.0, second = 0.0, inFirst = 0.0, inSecond = 0.0;
            for (int blk = 0; blk < 300; ++blk)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const int k = blk * 256 + i;
                    const float x = 0.01f * (float) std::sin (0.05 * k);                     // -40 dBFS peak
                    const float key = k >= 38400 ? 0.5f * (float) std::sin (0.031 * k) : 0.0f; // -6 dBFS
                    io.setSample (0, i, x); io.setSample (1, i, x); io.setSample (2, i, key); io.setSample (3, i, key);
                }
                proc.processBlock (io, noMidi);
                for (int i = 0; i < 256; ++i)
                {
                    const int k = blk * 256 + i;
                    const double x = 0.01 * std::sin (0.05 * k), y = io.getSample (0, i);
                    if (k > 19200 && k < 38400) { first += y * y; inFirst += x * x; }
                    if (k > 57600) { second += y * y; inSecond += x * x; }
                }
            }
            return std::make_tuple (ok, 10.0 * std::log10 (first / inFirst), 10.0 * std::log10 (second / inSecond));
        };
        const auto [gateOk, gateClosed, gateOpen] = keyed (MT::noiseGate, { { "gateThresh", -30.0f }, { "gateRange", 40.0f }, { "gateStyle", 0.0f } }, true);
        const auto [compOk, compQuiet, compDucked] = keyed (MT::busVca, { { "busThresh", -20.0f }, { "busRatio", 2.0f } }, true);
        const auto [intOk, intQuiet, intLoud] = keyed (MT::busVca, { { "busThresh", -20.0f }, { "busRatio", 2.0f } }, false);
        check (gateOk && compOk && intOk && gateClosed < -35.0 && std::abs (gateOpen) < 0.5
                   && std::abs (compQuiet - compDucked) > 6.0 && std::abs (intQuiet - intLoud) < 0.5,
               "EXT sidechain opens the gate only with the key (" + juce::String (gateClosed, 1) + " -> " + juce::String (gateOpen, 1)
               + " dB) and ducks Bus Comp by the key (" + juce::String (compQuiet - compDucked, 1) + " dB; INT ignores it: "
               + juce::String (intQuiet - intLoud, 2) + " dB)");

        // Rider's Music Sensitivity: loud music on the EXT key rides the vocal up (Vocal Rider: the music raises the
        // Target as a power sum); Off ignores the key.
        const auto [riderOk, riderQuiet, riderMusic] = keyed (MT::vocalRider, { { "vrTarget", -43.0f }, { "vrMusic", 0.0f } }, true);
        const auto [riderOffOk, riderOffQuiet, riderOffMusic] = keyed (MT::vocalRider, { { "vrTarget", -43.0f }, { "vrMusic", -13.0f } }, true);
        check (riderOk && riderOffOk && riderMusic - riderQuiet > 3.0 && std::abs (riderOffMusic - riderOffQuiet) < 0.5,
               "Rider Music Sensitivity rides the vocal up " + juce::String (riderMusic - riderQuiet, 1) + " dB under a loud key (Off: "
               + juce::String (riderOffMusic - riderOffQuiet, 2) + " dB)");
    }

    // 9c2. Dynamic EQ: a band moves only when its own band is loud, by up to Range; Range 0 = untouched.
    {
        const auto deqGainDb = [&] (float rangeDb, float hz, float amp)
        {
            DynamicEQModule deq;
            deq.prepare ({ 48000.0, 256, 2 });
            std::array<DynamicEQModule::Band, DynamicEQModule::numBands> bands {};
            bands[1] = { 3000.0f, 1.4f, -30.0f, rangeDb };
            deq.setParameters (bands);
            return measureSineGainDb ([&] (auto& b) { deq.process (b); }, 48000.0, hz, amp);
        };
        const float loudCut = deqGainDb (-6.0f, 3000.0f, 0.5f), quietCut = deqGainDb (-6.0f, 3000.0f, 0.003f);
        const float offBand = deqGainDb (-6.0f, 300.0f, 0.5f), loudLift = deqGainDb (6.0f, 3000.0f, 0.5f);
        const float off = deqGainDb (0.0f, 3000.0f, 0.5f);
        check (std::abs (loudCut + 6.0f) < 0.5f && std::abs (quietCut) < 0.05f && std::abs (offBand) < 0.5f
                   && std::abs (loudLift - 6.0f) < 0.5f && off == 0.0f,
               "Dynamic EQ: loud 3 kHz cut " + juce::String (loudCut, 2) + " dB (Range -6), quiet untouched ("
               + juce::String (quietCut, 3) + "), 300 Hz " + juce::String (offBand, 2) + " dB, lift " + juce::String (loudLift, 2)
               + " dB (Range +6), Range 0 exact (" + juce::String (off, 3) + ")");
    }

    // 9d2. Dynamic EQ follows Pro-Q 4's automatic dynamics (Tools/DynEqReference): 6 dB over Threshold
    //      (sine RMS) at Range -18 cuts 9 dB as Pro-Q does, and 100 ms after a note 12 dB over goes
    //      quiet a sustained one still holds most of its cut while a 20 ms burst has mostly let go
    //      (Pro-Q 4 at 1 kHz: -12.3 vs -5.4 dB).
    {
        const auto run = [&] (double burstSec, double readSec, double loudRmsDb)
        {
            DynamicEQModule deq;
            deq.prepare ({ 48000.0, 48, 2 });
            std::array<DynamicEQModule::Band, DynamicEQModule::numBands> bands {};
            bands[0] = { 1000.0f, 1.4f, -30.0f, -18.0f };
            deq.setParameters (bands);
            juce::AudioBuffer<float> b (2, 48);
            const int total = (int) ((0.5 + burstSec + readSec) * 48000.0);
            for (int n0 = 0; n0 < total; n0 += 48)
            {
                for (int i = 0; i < 48; ++i)
                {
                    const double t = (n0 + i) / 48000.0;
                    const auto rmsDb = t >= 0.5 && t < 0.5 + burstSec ? loudRmsDb : -50.0;
                    const auto v = (float) (std::sqrt (2.0) * std::pow (10.0, rmsDb / 20.0) * std::sin (juce::MathConstants<double>::twoPi * 1000.0 * t));
                    b.setSample (0, i, v); b.setSample (1, i, v);
                }
                deq.process (b);
            }
            return deq.getBandGainDb (0);
        };
        const auto held = run (1.0, 0.0, -24.0), shortAfter = run (0.02, 0.1, -18.0), longAfter = run (1.0, 0.1, -18.0);
        check (std::abs (held + 9.0f) < 0.3f && longAfter < shortAfter - 4.0f,
               "Dynamic EQ auto (Pro-Q 4 fit): 6 dB over cuts " + juce::String (held, 2) + " dB (Pro-Q -9.00); 100 ms after a 1 s note "
               + juce::String (longAfter, 1) + " dB vs after a 20 ms burst " + juce::String (shortAfter, 1) + " dB");
    }

    // 9d3. Peak detectors (2026-11-30): Pro-Q 4's dynamic band and CLA-76 read a wave's peak, so two tones in a
    //      band or a voice-like harmonic stack act on their summed peak. Dynamic EQ, 3 kHz + 3.9 kHz at -30 dBFS RMS
    //      each (Thr -30, Range -12, Q 1.4): Pro-Q 4 -7.85 dB (a power detector read -5.6). FET 76 at 4:1: a sine and
    //      a harmonic stack (150 Hz x 1..11, sine phases) of the same peak get the same gain (CLA-76 0.05 dB apart).
    {
        const auto tone = [] (std::initializer_list<double> hz, double t)
        {
            double v = 0.0;
            for (auto f : hz) v += std::sin (juce::MathConstants<double>::twoPi * f * t);
            return v;
        };
        const auto deqGain = [&] (bool pair)
        {
            DynamicEQModule deq;
            deq.prepare ({ 48000.0, 48, 2 });
            std::array<DynamicEQModule::Band, DynamicEQModule::numBands> bands {};
            bands[0] = { 3000.0f, 1.4f, -30.0f, -12.0f };
            deq.setParameters (bands);
            juce::AudioBuffer<float> b (2, 48);
            const auto a = std::sqrt (2.0) * std::pow (10.0, -30.0 / 20.0);
            for (int n0 = 0; n0 < 48000; n0 += 48)
            {
                for (int i = 0; i < 48; ++i)
                {
                    const double t = (n0 + i) / 48000.0;
                    const auto v = (float) (a * (pair ? tone ({ 3000.0, 3900.0 }, t) : tone ({ 3000.0 }, t)));
                    b.setSample (0, i, v); b.setSample (1, i, v);
                }
                deq.process (b);
            }
            return deq.getBandGainDb (0);
        };
        const auto fetGain = [&] (bool stack)
        {
            FetCompressorModule fet;
            fet.prepare ({ 48000.0, 480, 2 });
            fet.setParameters (10.0f, 0.0f, 4.0f, 4.0f, 0);
            fet.reset();
            std::vector<double> x (48000);
            double peak = 0.0;
            for (size_t n = 0; n < x.size(); ++n)
            {
                double v = 0.0;
                const double t = (double) n / 48000.0;
                if (stack) for (int k = 1; k <= 11; ++k) v += std::sin (juce::MathConstants<double>::twoPi * 150.0 * k * t);
                else v = std::sin (juce::MathConstants<double>::twoPi * 1000.0 * t);
                x[n] = v; peak = juce::jmax (peak, std::abs (v));
            }
            juce::AudioBuffer<float> b (2, 480);
            double pin = 0.0, pout = 0.0;
            for (int n0 = 0; n0 < 48000; n0 += 480)
            {
                for (int i = 0; i < 480; ++i) { const auto v = (float) (0.1 * x[(size_t) (n0 + i)] / peak); b.setSample (0, i, v); b.setSample (1, i, v); }
                fet.process (b);
                if (n0 >= 24000)
                    for (int i = 0; i < 480; ++i) { const auto xi = 0.1 * x[(size_t) (n0 + i)] / peak, yi = (double) b.getSample (0, i); pin += xi * xi; pout += yi * yi; }
            }
            return 10.0 * std::log10 (pout / pin);
        };
        const auto single = deqGain (false), pair = deqGain (true);
        const auto fetSine = fetGain (false), fetStack = fetGain (true);
        check (std::abs (single + 3.18f) < 0.2f && std::abs (pair + 7.85f) < 0.5f && std::abs (fetStack - fetSine) < 0.5,
               "Peak detectors: Dynamic EQ cuts a two-tone band " + juce::String (pair, 2) + " dB (Pro-Q 4 -7.85; one tone "
               + juce::String (single, 2) + " / -3.18); FET 76 sine vs harmonic stack of equal peak " + juce::String (fetSine, 2) + " / "
               + juce::String (fetStack, 2) + " dB (CLA-76 0.05 apart)");
    }

    // 9d. EQ band solo (headphones): a bell plays its own band, a low cut what it removes,
    //     and switching solo off returns to the EQ output exactly.
    {
        const auto soloGainDb = [&] (int node, float hz)
        {
            VisualEQModule eq;
            eq.prepare ({ 48000.0, 256, 2 });
            VisualEQModule::Parameters vp;
            vp.hpfHz = 120.0f;
            vp.gainDb = { 0.0f, 0.0f, 6.0f, 0.0f, 0.0f };
            eq.setParameters (vp);
            eq.setSoloNode (node);
            return measureSineGainDb ([&] (auto& b) { eq.process (b); }, 48000.0, hz, 0.1f);
        };
        const float bellIn = soloGainDb (3, 1000.0f), bellLow = soloGainDb (3, 100.0f), bellHigh = soloGainDb (3, 8000.0f);
        const float cutIn = soloGainDb (0, 40.0f), cutOut = soloGainDb (0, 1000.0f);

        VisualEQModule soloed, plain;
        soloed.prepare ({ 48000.0, 256, 2 });
        plain.prepare ({ 48000.0, 256, 2 });
        VisualEQModule::Parameters vp;
        vp.gainDb = { 2.0f, -3.0f, 4.0f, 1.0f, 2.0f };
        soloed.setParameters (vp);
        plain.setParameters (vp);
        juce::AudioBuffer<float> a (2, 256), b (2, 256);
        double offDiff = 0.0;
        for (int blk = 0; blk < 80; ++blk)
        {
            soloed.setSoloNode (blk < 30 ? 2 : -1);
            for (int i = 0; i < 256; ++i)
            {
                const float x = 0.2f * (float) (std::sin (0.07 * (blk * 256 + i)) + std::sin (0.9 * (blk * 256 + i)));
                a.setSample (0, i, x); a.setSample (1, i, x);
            }
            b.makeCopyOf (a);
            soloed.process (a);
            plain.process (b);
            if (blk > 40)
                for (int i = 0; i < 256; ++i)
                    offDiff = juce::jmax (offDiff, (double) std::abs (a.getSample (0, i) - b.getSample (0, i)));
        }
        check (std::abs (bellIn) < 0.5f && bellLow < -15.0f && bellHigh < -15.0f && cutIn > -3.0f && cutOut < -20.0f && offDiff < 1.0e-6,
               "EQ band solo: band 3 passes 1 kHz (" + juce::String (bellIn, 2) + " dB), rejects 100 Hz / 8 kHz ("
               + juce::String (bellLow, 1) + " / " + juce::String (bellHigh, 1) + " dB); low cut plays what it removes ("
               + juce::String (cutIn, 1) + " / " + juce::String (cutOut, 1) + " dB); solo off = EQ output (" + juce::String (offDiff, 9) + ")");
    }

    // 9e. Undo/Redo steps per gesture, A/B keeps two tones; neither touches session settings.
    {
        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        auto& apvts = proc.getApvts();
        auto& session = proc.getEditSession();
        const auto value = [&] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
        loadSingleSlot (proc, MT::visualEq, {});
        session.commit();
        VoxalistPresets::setPlainValue (apvts, "s1_veqB2G", -4.0f);  session.commit(); // gesture 1
        VoxalistPresets::setPlainValue (apvts, "s1_veqB2G", 6.0f);   session.commit(); // gesture 2
        VoxalistPresets::setPlainValue (apvts, "masterOversampling", 2.0f);
        session.undo();
        bool ok = std::abs (value ("s1_veqB2G") - (-4.0f)) < 0.05f && value ("masterOversampling") > 1.5f;
        session.undo();
        ok = ok && std::abs (value ("s1_veqB2G")) < 0.05f && ! session.canUndo();
        session.redo(); session.redo();
        ok = ok && std::abs (value ("s1_veqB2G") - 6.0f) < 0.05f && ! session.canRedo();

        session.selectSide (1);                                                       // B starts as a copy of A
        ok = ok && std::abs (value ("s1_veqB2G") - 6.0f) < 0.05f;
        VoxalistPresets::setPlainValue (apvts, "s1_veqB2G", -9.0f);
        session.selectSide (0);
        ok = ok && std::abs (value ("s1_veqB2G") - 6.0f) < 0.05f;
        session.selectSide (1);
        ok = ok && std::abs (value ("s1_veqB2G") - (-9.0f)) < 0.05f && value ("masterOversampling") > 1.5f;
        session.copyToOtherSide();                                                    // B -> A
        session.selectSide (0);
        ok = ok && std::abs (value ("s1_veqB2G") - (-9.0f)) < 0.05f;
        check (ok, "Undo/Redo step per gesture and A/B keep two tones without touching session settings");
    }

    // 10. ACTIVE off and host bypass are a latency-matched dry path; the ceiling is a hard guarantee.
    {
        const auto nullAgainstEmpty = [&] (bool hostBypass)
        {
            VoxalistAudioProcessor proc, ref;
            proc.prepareToPlay (48000.0, 256);
            ref.prepareToPlay (48000.0, 256);
            proc.setCurrentProgram (0);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterInGain", 6.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterOutGain", -3.0f);
            if (! hostBypass) VoxalistPresets::setPlainValue (proc.getApvts(), "masterPower", 0.0f);
            loadSingleSlot (ref, MT::empty, {});
            juce::AudioBuffer<float> a (2, 256), b (2, 256);
            std::vector<float> outA, outB;
            for (int blk = 0; blk < 100; ++blk)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const float s = 0.3f * std::sin (0.031f * (float) (blk * 256 + i));
                    a.setSample (0, i, s); a.setSample (1, i, s);
                }
                b.makeCopyOf (a);
                if (hostBypass) proc.processBlockBypassed (a, noMidi); else proc.processBlock (a, noMidi);
                ref.processBlock (b, noMidi);
                for (int i = 0; i < 256; ++i) { outA.push_back (a.getSample (0, i)); outB.push_back (b.getSample (0, i)); }
            }
            // The preset's own latency (Saturation's 2x filters) stays on the bypass path: compare aligned.
            const auto extra = (size_t) (proc.getLatencySamples() - ref.getLatencySamples());
            double worst = 0.0;
            for (size_t k = 21 * 256; k < outA.size(); ++k)
                worst = juce::jmax (worst, (double) std::abs (outA[k] - outB[k - extra]));
            return worst;
        };
        const auto offDiff = nullAgainstEmpty (false), hostDiff = nullAgainstEmpty (true);
        check (offDiff < 1.0e-6 && hostDiff < 1.0e-6,
               "ACTIVE off and host bypass pass the dry signal on the latency-matched path (max diff "
               + juce::String (offDiff, 9) + " / " + juce::String (hostDiff, 9) + ")");

        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        loadSingleSlot (proc, MT::empty, {});
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterCeiling", 1.0f);
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterOutGain", 12.0f);
        float peak = 0.0f;
        juce::AudioBuffer<float> buf (2, 256);
        for (int blk = 0; blk < 200; ++blk)
        {
            for (int i = 0; i < 256; ++i)
            {
                const auto n = (float) (blk * 256 + i);
                const float s = 0.5f * std::sin (0.9f * n) + 0.4f * std::sin (0.013f * n);
                buf.setSample (0, i, s); buf.setSample (1, i, s);
            }
            proc.processBlock (buf, noMidi);
            peak = juce::jmax (peak, buf.getMagnitude (0, 256));
        }
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterOutGain", 0.0f);
        proc.reset();
        const auto below = sineStats ([&] (auto& b) { proc.processBlock (b, noMidi); }, 48000.0, 1000.0, 0.85f);
        check (peak <= 0.98856f && std::abs (below.gainDb) < 0.01 && below.thdPct < 0.001,
               "Safety ceiling holds " + juce::String (peak, 5) + " (<= -0.1 dBFS) at +12 dB out, unity below it ("
               + juce::String (below.gainDb, 3) + " dB, " + juce::String (below.thdPct, 4) + "% THD at -1.4 dBFS)");
    }

    // 12. Preset bar (ported from Threadline): factory + user library, Save/Delete/Prev/Next,
    //     reserved factory names, session settings kept across loads, import/export, and
    //     the current preset surviving a session save/restore. Runs in a temp library.
    {
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getNonexistentChildFile ("VoxalistPresetTest", "");
        VoxalistAudioProcessor proc;
        auto& apvts = proc.getApvts();
        PresetManager presets (apvts, folder);
        const auto value = [&] (const char* id) { return apvts.getRawParameterValue (id)->load(); };

        presets.loadFactory (2);
        bool ok = presets.getCurrentPresetName() == "Rock Bite" && presets.getFactoryIndex() == 2
               && presets.getUserPresets().isEmpty();

        VoxalistPresets::setPlainValue (apvts, "s2_fetIn", 7.5f);
        VoxalistPresets::setPlainValue (apvts, "masterOversampling", 1.0f);
        ok = ok && presets.savePreset ("My Lead") && presets.isCurrentUserPreset()
                && ! presets.savePreset ("Pop Silk") && presets.generateUniqueName ("Pop Silk") == "Pop Silk 2";

        presets.loadFactory (0);
        VoxalistPresets::setPlainValue (apvts, "masterOversampling", 0.0f);
        ok = ok && presets.loadPreset (presets.getUserPresets().getFirst())
                && std::abs (value ("s2_fetIn") - 7.5f) < 0.01f && value ("masterOversampling") < 0.5f;

        presets.loadFactory (VoxalistPresets::menuOrder().back());
        ok = ok && presets.loadNext() && presets.getCurrentPresetName() == "My Lead"
                && presets.loadNext() && presets.getFactoryIndex() == 0
                && presets.loadPrevious() && presets.getCurrentPresetName() == "My Lead";

        const auto exported = folder.getSiblingFile ("VoxalistPresetTest.vxpreset");
        juce::String importedName;
        const auto bogus = folder.getSiblingFile ("VoxalistPresetTest.xml");
        bogus.replaceWithText ("<NOT_VOXALIST/>");
        ok = ok && presets.exportPresetTo (exported)
                && presets.importPresetFrom (exported, importedName) == PresetManager::ImportOutcome::success
                && importedName == "VoxalistPresetTest" && presets.getUserPresets().size() == 2
                && presets.importPresetFrom (bogus, importedName) == PresetManager::ImportOutcome::notAPreset;

        presets.deleteCurrentPreset();
        ok = ok && presets.getUserPresets().size() == 1 && presets.getCurrentPresetName() == "My Lead";
        presets.deleteCurrentPreset();
        ok = ok && presets.getUserPresets().isEmpty() && presets.getFactoryIndex() == 0;

        proc.setCurrentProgram (3);
        juce::MemoryBlock session;
        proc.getStateInformation (session);
        VoxalistAudioProcessor restored;
        restored.setStateInformation (session.getData(), (int) session.getSize());
        ok = ok && restored.getPresetManager().getCurrentPresetName() == "Velvet Air" && restored.getCurrentProgram() == 3;

        folder.deleteRecursively();
        exported.deleteFile();
        bogus.deleteFile();
        check (ok, "Preset library: factory + user Save/Load/Prev/Next/Delete, reserved factory names, "
                   "session settings kept, import/export, preset name survives session restore");

        // Every button in the editor, header included, must not take keyboard focus on a mouse click.
        std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
        int buttons = 0, grabbing = 0;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            if (auto* b = dynamic_cast<juce::Button*> (&c))
            {
                ++buttons;
                grabbing += b->getMouseClickGrabsKeyboardFocus() ? 1 : 0;
            }
            for (auto* child : c.getChildren()) walk (*child);
        };
        walk (*editor);
        check (buttons > 20 && grabbing == 0, "No editor button grabs keyboard focus on mouse click ("
                                              + juce::String (buttons) + " buttons, " + juce::String (grabbing) + " grabbing)");
    }

    // 10b. Mono tracks and automation. A rack in slot 1 only, 2x oversampling (the default).
    {
        const auto makeRack = [] (MT type, bool mono)
        {
            auto p = std::make_unique<VoxalistAudioProcessor>();
            if (mono)
            {
                juce::AudioProcessor::BusesLayout l;
                l.inputBuses.add (juce::AudioChannelSet::mono());
                l.outputBuses.add (juce::AudioChannelSet::mono());
                p->setBusesLayout (l);
            }
            for (int s = 0; s < VoxalistRack::numSlots; ++s)
                p->setSlotModuleType (s, s == 0 ? type : MT::empty);
            p->getApvts().getParameter ("masterCeiling")->setValueNotifyingHost (0.0f);
            p->prepareToPlay (48000.0, 256);
            return p;
        };
        // 120 Hz at -12 dBFS; returns the peak above 2 kHz (dBFS) over blocks [skip, blocks) while
        // `move` runs per block. Phase and the measuring high-pass carry across calls.
        struct Probe
        {
            double phase = 0.0;
            juce::dsp::IIR::Filter<float> hp1 { juce::dsp::IIR::Coefficients<float>::makeHighPass (48000.0, 2000.0f, 0.54f) };
            juce::dsp::IIR::Filter<float> hp2 { juce::dsp::IIR::Coefficients<float>::makeHighPass (48000.0, 2000.0f, 1.31f) };
        };
        const auto hfPeakDb = [] (VoxalistAudioProcessor& p, Probe& probe, int blocks, int skip, std::function<void (int)> move)
        {
            juce::AudioBuffer<float> buf (p.getTotalNumOutputChannels(), 256);
            juce::MidiBuffer midi;
            float peak = 0.0f;
            for (int b = 0; b < blocks; ++b)
            {
                if (move) move (b);
                for (int i = 0; i < 256; ++i)
                {
                    probe.phase += 120.0 / 48000.0;
                    const auto x = 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * probe.phase);
                    for (int c = 0; c < buf.getNumChannels(); ++c) buf.setSample (c, i, x);
                }
                p.processBlock (buf, midi);
                for (int i = 0; i < 256; ++i)
                {
                    const auto h = std::abs (probe.hp2.processSample (probe.hp1.processSample (buf.getSample (0, i))));
                    if (b >= skip) peak = juce::jmax (peak, h);
                }
            }
            return juce::Decibels::gainToDecibels (peak, -200.0f);
        };

        // Mono at 2x: the oversampler's spare channel must not reach stereo-linked detectors.
        float worstMono = 0.0f;
        for (auto t : { MT::classic160, MT::busVca, MT::dynamix, MT::renVox })
        {
            auto st = makeRack (t, false), mo = makeRack (t, true);
            const auto run = [] (VoxalistAudioProcessor& p)
            {
                return measureSineGainDb ([&p] (juce::AudioBuffer<float>& b)
                {
                    juce::AudioBuffer<float> io (p.getTotalNumOutputChannels(), b.getNumSamples());
                    for (int c = 0; c < io.getNumChannels(); ++c) io.copyFrom (c, 0, b, 0, 0, b.getNumSamples());
                    juce::MidiBuffer midi;
                    p.processBlock (io, midi);
                    for (int c = 0; c < b.getNumChannels(); ++c) b.copyFrom (c, 0, io, 0, 0, b.getNumSamples());
                }, 48000.0, 1000.0f, 0.5f);
            };
            worstMono = juce::jmax (worstMono, std::abs (run (*st) - run (*mo)));
        }
        check (worstMono < 0.01f, "160 / Bus Comp / Dynamix / Rebirth compress a mono track exactly like dual-mono stereo at 2x ("
                                      + juce::String (worstMono, 3) + " dB apart)");

        // Automation: Saturation Drive, Dynamic EQ band 2 frequency, EQ HPF, Dynamix Up and Ren Vox Comp swept 0 -> 1
        // over ~300 ms in host blocks (stepping parameters per block clicked before the knob glide).
        float worstClick = -200.0f;
        for (auto [type, id] : { std::pair<MT, const char*> { MT::saturation, "satDrive" }, { MT::dynamicEq, "deqB2F" },
                                 { MT::visualEq, "veqHpf" }, { MT::dynamix, "dynLow" }, { MT::renVox, "rvComp" } })
        {
            auto p = makeRack (type, false);
            auto* prm = p->getApvts().getParameter (VoxalistRack::slotParamId (0, id));
            prm->setValueNotifyingHost (0.0f);
            Probe probe;
            const auto before = hfPeakDb (*p, probe, 150, 75, nullptr);
            const auto moving = hfPeakDb (*p, probe, 80, 0, [prm] (int b) { prm->setValueNotifyingHost (juce::jmin (1.0f, (float) b / 56.0f)); });
            const auto after = hfPeakDb (*p, probe, 150, 75, nullptr);
            // A move only counts when it is louder than both settings at rest (steady distortion
            // at full Drive is not a click).
            if (moving > juce::jmax (before, after) + 6.0f)
                worstClick = juce::jmax (worstClick, moving);
        }
        check (worstClick < -60.0f, "Saturation Drive, Dynamic EQ frequency and EQ HPF automate without clicks (worst excess "
                                        + (worstClick <= -199.0f ? juce::String ("none") : juce::String (worstClick, 1) + " dBFS")
                                        + " above 2 kHz on a -12 dBFS 120 Hz tone)");
    }

#if VOXALIST_ALLOCATION_SPY
    // 11. The audio thread never touches the heap: module switching, every parameter automated,
    //     slot moves, oversampling switches and bypass, at 48 and 96 kHz.
    {
        allocationSpyReset();
        allocationSpyArm (1);
        auto control = juce::dsp::IIR::Coefficients<float>::makeLowPass (48000.0, 1000.0f);
        allocationSpyArm (0);
        const bool spyWorks = allocationSpyCalls() > 0 && control != nullptr;

        long heapCalls = 0;
        for (double sr : { 48000.0, 96000.0 })
        {
            VoxalistAudioProcessor proc;
            proc.prepareToPlay (sr, 256);
            juce::AudioBuffer<float> buf (2, 256);
            juce::Random rng (7);
            const auto blocks = [&] (int count, bool bypassed = false)
            {
                for (int b = 0; b < count; ++b)
                {
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (1); // let latency updates land
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < 256; ++i)
                            buf.setSample (ch, i, 0.3f * (rng.nextFloat() * 2.0f - 1.0f));
                    allocationSpyReset();
                    allocationSpyArm (1);
                    if (bypassed) proc.processBlockBypassed (buf, noMidi); else proc.processBlock (buf, noMidi);
                    allocationSpyArm (0);
                    heapCalls += allocationSpyCalls();
                }
            };
            blocks (100);
            for (int p = 0; p < proc.getNumPrograms(); ++p) { proc.setCurrentProgram (p); blocks (20); }
            for (int s = 0; s < VoxalistRack::numSlots; ++s)
                for (int m = 0; m < (int) MT::count; ++m) { proc.setSlotModuleType (s, (MT) m); blocks (3); }
            // Every slot now holds the last type (EQ 1A, its own 4x / 2x oversampler): switch the rack's rate under it.
            for (int os : { 1, 2, 0 }) { VoxalistPresets::setPlainValue (proc.getApvts(), "masterOversampling", (float) os); blocks (30); }
            proc.setCurrentProgram (0);
            for (int round = 0; round < 40; ++round)
            {
                for (auto* param : proc.getParameters())
                {
                    if (auto* ranged = dynamic_cast<juce::AudioParameterFloat*> (param))
                        ranged->setValueNotifyingHost (rng.nextFloat());
                }
                blocks (2);
            }
            proc.setCurrentProgram (1);
            for (int s = 0; s < 6; ++s) { proc.moveSlotInRack (s, 7 - s); blocks (4); }
            for (int os : { 0, 2, 1, 2, 0, 1 }) { VoxalistPresets::setPlainValue (proc.getApvts(), "masterOversampling", (float) os); blocks (30); }
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterPower", 0.0f); blocks (30);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterPower", 1.0f); blocks (30);
            blocks (30, true);
            blocks (30);
        }
        check (spyWorks && heapCalls == 0, "Audio thread makes zero heap calls across switching, automation, moves, OS changes, bypass ("
                                           + juce::String (heapCalls) + " calls)");
    }
#endif

    std::cout << (failures == 0 ? "\nALL VOXALIST VALIDATIONS PASSED.\n"
                                : ("\nFAILURES: " + std::to_string (failures) + "\n"));
    return failures == 0 ? 0 : 1;
}
