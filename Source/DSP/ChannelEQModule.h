#pragma once
#include <JuceHeader.h>
#include <array>
#include <cmath>
#include <limits>
#include "VoxalistSignalLevel.h"

// Ported from Threadline (Source/DSP/ChannelEQModule.h). The only change besides dropping
// setEnabled(): the line amp rails and transformer flux are stated in volts and converted
// with Voxalist's calibration (0 dBFS = +22 dBu) instead of Threadline's guitar one
// (0 dBFS = +12.25 dBu), so the 1073N distortion spec holds at vocal levels.
//
// "Redface" -- the Neve 1073 channel's EQ and line path. Sources: Rupert Neve
// & Co. drawing EH10023 and the 1073-fullpak card pack (archive.org): B182
// high-pass (D10019), B205 shelves (D10042), B211 presence (D10048), BA284
// EQ amplifiers, BA283 line amplifier.
//
// Presence is the B211 circuit itself. A 10K pot spans the EQ amplifier's
// input and output; its wiper drives a series LC through 2K7 into the
// amplifier's virtual earth, and 6K8 / 6K8 / 8K2 set unity gain. With an
// ideal amplifier that solves to
//
//   H = (1 + (R1/Ra) K) / (1 + (R2/Rb) K),  K = R3 G Rp / (Rp + 2K7 + RL + sL + 1/sC)
//
// where Ra/Rb are the pot halves, Rp = Ra || Rb, G = 1/6K8 + 1/6K8 + 1/8K2:
// a bandpass whose weights and bandwidth both follow the pot. C is printed on
// the sheet (100n/47n/22n on the tapped T1530; 12n2/4n7/2n42 on T1280); the
// coils' L and resistance are not, so they are fitted to T-RackS EQ-73 (a
// black-box sweep of the user's own copy, 2026-10-24): 2.07/1.05/0.50 H on
// T1530's taps and the same 0.205 H for all three T1280 positions, as one coil
// must be; 210-320 ohm. The ±18 dB curves land within 0.1-1.0 dB, and EQ-73's
// gain marks turn out to be a linear 10K pot: wiper = 0.5 - gain/32, so +9
// gives +7.3 dB and ±16 is already the end of travel. At 48k the top three
// positions' upper skirts read 1-2 dB low at 12-16 kHz (bilinear warp; within
// 0.3 dB at 96k).
//
// The shelves and the high-pass are fitted to EQ-73 instead: B205's wiring
// to the BA284 amplifier is not legible enough in the scans to solve, and a
// Baxandall reading of it missed by 4 dB rms. Low and High are a 2nd-order
// shelf whose corner, Q and gain follow the knob through a table (1.0-1.5 dB
// worst case at ±12/16 dB): the cut side is deeper and sharper than the boost
// (Low 35 Hz: +17.4 / -21.0 dB) and the dip just above a boosted shelf
// (-0.7 dB at 700 Hz on Low 60) comes with it. The high-pass is a resonant
// 2nd- plus a 1st-order section fitted where it matters (within 0.4 dB down
// to -20 dB) with B182's ~1.85 dB insertion loss; the C-L-C network itself
// (1.0/0.47/0.22/0.122 uF on a 10/7/3/1.3 H tapped coil) is on the sheet but
// EQ-73's stop band has a notch near 50 Hz that a plain T network does not.
//
// The line path follows EQ-73 with every band off: +1.7 dB at 20 Hz rising
// below, -1 dB at 18 kHz (a 19 Hz shelf and a 45 kHz roll-off, 0.4 dB).
class ChannelEQModule
{
public:
    static constexpr int numLowFreqs = 4;
    static constexpr int numMidFreqs = 6;
    static constexpr int numHpfFreqs = 4;

    static const std::array<float, numLowFreqs>& getLowFrequencies()
    {
        static const std::array<float, numLowFreqs> freqs { 35.0f, 60.0f, 110.0f, 220.0f };
        return freqs;
    }

    static const std::array<float, numMidFreqs>& getMidFrequencies()
    {
        static const std::array<float, numMidFreqs> freqs { 360.0f, 700.0f, 1600.0f, 3200.0f, 4800.0f, 7200.0f };
        return freqs;
    }

    static const std::array<float, numHpfFreqs>& getHpfFrequencies()
    {
        static const std::array<float, numHpfFreqs> freqs { 50.0f, 80.0f, 160.0f, 300.0f };
        return freqs;
    }

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        // The output transformer still blocks DC; its audible low end is the
        // fitted line response, so the blocker sits at 3 Hz.
        dcBlockCoeff = 1.0 - (2.0 * kPi * 3.0) / sampleRate;
        // Flux integrator, scaled so its amplitude equals the voltage's at
        // 20Hz; leaks at 2Hz so DC can't accumulate.
        fluxScale = 2.0 * kPi * 20.0 / sampleRate;
        fluxLeak = 1.0 - 2.0 * kPi * 2.0 / sampleRate;
        // Flipping Low/Mid/HPF Freq moves a band outright, so each gets its
        // own crossfade between the old and new setting rather than snapping;
        // the HPF switch fades its whole section in and out.
        for (auto* v : { &hpfFreqBlend, &lowFreqBlend, &midFreqBlend, &hpfBlend })
            v->reset (sampleRate, freqSwitchCrossfadeSeconds);
        using Design = juce::dsp::IIR::ArrayCoefficients<double>;
        const auto lineShelf = Design::makeLowShelf (sampleRate, 19.0, 0.45, juce::Decibels::decibelsToGain (3.22));
        const auto lineTop = firstOrderLowPass (44650.0);
        for (auto& ch : channelState)
        {
            ch.lineShelf.setCoefficients (lineShelf);
            ch.lineTop.setCoefficients (lineTop);
        }
        reset();
        updateAllCoefficients (false, false, false);
    }

    void reset()
    {
        for (auto& ch : channelState)
        {
            ch.couplingIn = ch.couplingOut = ch.dcBlockPreviousIn = ch.dcBlockPreviousOut = ch.flux = 0.0;
            for (auto* sections : { &ch.hpfSecondOrder, &ch.hpfFirstOrder, &ch.lowShelf, &ch.midForward, &ch.midFeedback })
                for (auto& section : *sections)
                    section.reset();
            ch.highShelf.reset();
            ch.lineShelf.reset();
            ch.lineTop.reset();
        }
        // The active slots stay put: they hold the current settings' coefficients, and
        // setParameters() only recomputes on a change. (Threadline's version moved them back
        // to slot 0 here, which can hold prepare()'s placeholder -16/-18 dB coefficients, so
        // every reset played a wrong EQ until a knob moved.)
        for (auto* v : { &hpfFreqBlend, &lowFreqBlend, &midFreqBlend })
            v->setCurrentAndTargetValue (1.0f);
        hpfBlend.setCurrentAndTargetValue (hpfEnabled ? 1.0f : 0.0f);
    }

    void setParameters (float preampGainDb, int lowFreqIndex, float lowGainDb, int midFreqIndex, float midGainDb,
                        float highGainDb, int hpfFreqIndex, bool hpfOn)
    {
        preampGain = juce::Decibels::decibelsToGain (juce::jlimit (-20.0f, 20.0f, preampGainDb));
        lowFreqIndex = juce::jlimit (0, numLowFreqs - 1, lowFreqIndex);
        midFreqIndex = juce::jlimit (0, numMidFreqs - 1, midFreqIndex);
        hpfFreqIndex = juce::jlimit (0, numHpfFreqs - 1, hpfFreqIndex);

        const auto lowFreqChanged = lowFreqIndex != cachedLowFreqIndex;
        const auto midFreqChanged = midFreqIndex != cachedMidFreqIndex;
        const auto hpfFreqChanged = hpfFreqIndex != cachedHpfFreqIndex;
        const auto changed = lowFreqChanged
                           || std::abs (lowGainDb - cachedLowGainDb) > 0.01f
                           || midFreqChanged
                           || std::abs (midGainDb - cachedMidGainDb) > 0.01f
                           || std::abs (highGainDb - cachedHighGainDb) > 0.01f
                           || hpfFreqChanged;
        hpfEnabled = hpfOn;
        hpfBlend.setTargetValue (hpfOn ? 1.0f : 0.0f);
        if (! changed)
            return;

        cachedLowFreqIndex = lowFreqIndex; cachedLowGainDb = lowGainDb;
        cachedMidFreqIndex = midFreqIndex; cachedMidGainDb = midGainDb;
        cachedHighGainDb = highGainDb;
        cachedHpfFreqIndex = hpfFreqIndex;
        updateAllCoefficients (lowFreqChanged, midFreqChanged, hpfFreqChanged);
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const auto numChannels = juce::jmin (buffer.getNumChannels(), 2);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            // Each blend advances exactly once per sample, shared by both
            // channels, so L/R stay in step.
            const auto hpfFreqMix = (double) hpfFreqBlend.getNextValue();
            const auto lowMix = (double) lowFreqBlend.getNextValue();
            const auto midMix = (double) midFreqBlend.getNextValue();
            const auto hpfMix = (double) hpfBlend.getNextValue();

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto* samples = buffer.getWritePointer (ch);
                auto& state = channelState[(size_t) ch];

                // Line trim, HPF (B182), EQ (B205/B211 around BA284), then the
                // BA283 line amp and output transformer, in the module's order.
                // EQ-73's flat response is small-signal, so it follows the
                // transformer and leaves the Neve-spec distortion as it was.
                auto y = (double) samples[i] * preampGain;
                if (hpfMix > 0.0)
                {
                    const auto active = applyHpf (state, hpfActiveSlot, y);
                    const auto filtered = hpfFreqMix >= 1.0
                        ? active
                        : applyHpf (state, 1 - hpfActiveSlot, y) * (1.0 - hpfFreqMix) + active * hpfFreqMix;
                    y += (filtered - y) * hpfMix;
                }
                const auto lowActive = state.lowShelf[(size_t) lowActiveSlot].process (y);
                y = lowMix >= 1.0 ? lowActive
                                  : state.lowShelf[(size_t) (1 - lowActiveSlot)].process (y) * (1.0 - lowMix) + lowActive * lowMix;
                const auto midActive = applyPresence (state, midActiveSlot, y);
                y = midMix >= 1.0 ? midActive
                                  : applyPresence (state, 1 - midActiveSlot, y) * (1.0 - midMix) + midActive * midMix;
                y = state.highShelf.process (y);
                y = classAStage (y, state);
                samples[i] = (float) state.lineTop.process (state.lineShelf.process (y));
            }
        }
    }

private:
    static constexpr double kPi = 3.14159265358979323846;

    // Transposed direct form II in double, with the two things the
    // presence band's delay-free solve needs: b0 and the state that lands on
    // the next output.
    struct Section
    {
        void setCoefficients (const std::array<double, 6>& c) noexcept
        {
            b0 = c[0] / c[3]; b1 = c[1] / c[3]; b2 = c[2] / c[3];
            a1 = c[4] / c[3]; a2 = c[5] / c[3];
        }
        void reset() noexcept { s1 = s2 = 0.0; }
        double process (double x) noexcept
        {
            const auto y = b0 * x + s1;
            s1 = b1 * x - a1 * y + s2;
            s2 = b2 * x - a2 * y;
            return y;
        }
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, s1 = 0.0, s2 = 0.0;
    };

    // Low/High shelf corner, Q and gain (dB) at knob -16, -12, -8, -4, +4, +8,
    // +12, +16 dB, fitted to EQ-73 (see the class comment).
    struct ShelfPoint { double hz, q, gainDb; };
    using ShelfTable = std::array<ShelfPoint, 8>;
    static const std::array<ShelfTable, numLowFreqs>& lowShelfTables()
    {
        static const std::array<ShelfTable, numLowFreqs> tables {{
            {{ { 73.2, 0.629, -21.04 }, { 94.5, 0.712, -12.20 }, { 104.3, 0.757, -7.29 }, { 110.2, 0.789, -3.49 },
               { 122.4, 0.757, 3.09 }, { 122.0, 0.728, 6.62 }, { 119.6, 0.671, 10.93 }, { 108.4, 0.576, 17.39 } }},
            {{ { 131.4, 0.674, -19.30 }, { 154.8, 0.757, -11.64 }, { 165.8, 0.808, -6.95 }, { 172.2, 0.835, -3.29 },
               { 186.1, 0.837, 3.14 }, { 189.3, 0.809, 6.54 }, { 190.8, 0.753, 10.64 }, { 185.3, 0.654, 16.47 } }},
            {{ { 218.9, 0.682, -17.99 }, { 241.2, 0.773, -11.06 }, { 250.8, 0.822, -6.63 }, { 260.0, 0.849, -3.10 },
               { 260.0, 0.856, 3.17 }, { 271.4, 0.836, 6.49 }, { 281.3, 0.789, 10.43 }, { 287.3, 0.692, 15.91 } }},
            {{ { 359.4, 0.602, -16.98 }, { 374.2, 0.688, -10.61 }, { 383.9, 0.736, -6.34 }, { 404.7, 0.758, -2.93 },
               { 355.5, 0.785, 3.19 }, { 383.4, 0.759, 6.44 }, { 408.5, 0.718, 10.26 }, { 436.8, 0.631, 15.51 } }}
        }};
        return tables;
    }
    static const ShelfTable& highShelfTable()
    {
        static const ShelfTable table {{
            { 3556.0, 0.483, -19.60 }, { 2302.8, 0.569, -11.07 }, { 1912.0, 0.613, -6.44 }, { 1746.8, 0.636, -2.99 },
            { 1725.1, 0.617, 3.07 }, { 1860.0, 0.596, 6.46 }, { 2178.5, 0.558, 10.78 }, { 3047.0, 0.488, 17.71 }
        }};
        return table;
    }
    // Linear between the fitted knob positions; 0 dB is the unity shelf,
    // reached from the neighbouring point's corner and Q.
    static ShelfPoint shelfAt (const ShelfTable& table, double knobDb) noexcept
    {
        static constexpr std::array<double, 9> knob { -16.0, -12.0, -8.0, -4.0, 0.0, 4.0, 8.0, 12.0, 16.0 };
        const auto g = juce::jlimit (-16.0, 16.0, knobDb);
        const auto pointAt = [&table, g] (size_t i) -> ShelfPoint
        {
            if (i == 4)
            {
                const auto& near = table[g < 0.0 ? 3 : 4];
                return { near.hz, near.q, 0.0 };
            }
            return table[i < 4 ? i : i - 1];
        };
        size_t i = 1;
        while (i < knob.size() - 1 && g > knob[i])
            ++i;
        const auto t = (g - knob[i - 1]) / (knob[i] - knob[i - 1]);
        const auto a = pointAt (i - 1), b = pointAt (i);
        return { a.hz + (b.hz - a.hz) * t, a.q + (b.q - a.q) * t, a.gainDb + (b.gainDb - a.gainDb) * t };
    }

    // HPF per position: resonant 2nd-order corner + 1st-order section, and
    // the B182 network's insertion loss.
    struct HpfFit { double secondHz, secondQ, firstHz, gainDb; };
    static const std::array<HpfFit, numHpfFreqs>& hpfFits()
    {
        static const std::array<HpfFit, numHpfFreqs> fits {{
            { 39.0, 1.24, 29.0, -1.89 }, { 65.5, 1.77, 89.1, -1.85 },
            { 148.6, 1.78, 194.8, -1.84 }, { 308.3, 1.65, 346.0, -1.84 }
        }};
        return fits;
    }

    // B211: sheet capacitors, fitted coils (see the class comment).
    struct PresenceLeg { double henries, farads, coilOhms; };
    static const std::array<PresenceLeg, numMidFreqs>& presenceLegs()
    {
        static const std::array<PresenceLeg, numMidFreqs> legs {{
            { 2.0684, 100.0e-9, 210.0 }, { 1.0486, 47.0e-9, 231.0 }, { 0.4956, 22.0e-9, 306.0 },
            { 0.2068, 12.2e-9, 323.0 }, { 0.2034, 4.7e-9, 316.0 }, { 0.2052, 2.42e-9, 307.0 }
        }};
        return legs;
    }

    struct ChannelState
    {
        std::array<Section, 2> hpfSecondOrder, hpfFirstOrder, lowShelf, midForward, midFeedback;
        Section highShelf, lineShelf, lineTop;
        double couplingIn = 0.0, couplingOut = 0.0, dcBlockPreviousIn = 0.0, dcBlockPreviousOut = 0.0, flux = 0.0;
    };

    double applyHpf (ChannelState& state, int slot, double x) const noexcept
    {
        return state.hpfFirstOrder[(size_t) slot].process (state.hpfSecondOrder[(size_t) slot].process (x)) * hpfGain[(size_t) slot];
    }

    // y (1 + c BP(y)) = x (1 + b BP(x)), solved without a delay: the
    // feedback bandpass's output is b0 * y + its known state.
    double applyPresence (ChannelState& state, int slot, double x) const noexcept
    {
        auto& forward = state.midForward[(size_t) slot];
        auto& feedback = state.midFeedback[(size_t) slot];
        const auto b = boostWeight[(size_t) slot], c = cutWeight[(size_t) slot];
        const auto y = (x + b * forward.process (x) - c * feedback.s1) / (1.0 + c * feedback.b0);
        feedback.process (y);
        return y;
    }

    // Class-A line amp (the BA283AV's output stage, TR1-3 with a 2N3055 /
    // BDY61; EX10283) into the L01166 output transformer through its 80u,
    // calibrated to published figures rather than fitted by ear:
    //   * THD <= 0.07% from 50Hz to 10kHz at +20dBu (AMS Neve 1073N spec);
    //   * max output ~+26dBu; original Marinair iron reaches ~4% THD at
    //     20Hz above +26dBu (Gearspace 1073 measurements), with roughly
    //     equal 2nd and 3rd harmonics, 3rd slightly greater.
    // Host units: 1.0 = 13.79 V peak (VoxalistSignalLevel), so +20dBu = 0.794
    // and +26dBu = 1.585 peak.
    //   1. Line amp rail: a hard-kneed soft clip at +26dBu, slightly
    //      asymmetric (single +24V rail: saturation side a touch earlier).
    //   2. Transformer core: it distorts on FLUX (the integral of voltage),
    //      so distortion climbs as frequency falls. Flux is normalised to
    //      the voltage at 20Hz; high-order terms keep it well under the
    //      0.07% spec at +20dBu/50Hz (~0.015%) while reaching ~4% at
    //      20Hz/+26dBu together with the rail (core alone: 2nd 1.3%, 3rd 1.5%).
    // State is double: a float pole this close to 1 left a -90 dB roundoff
    // floor under the signal.
    double classAStage (double input, ChannelState& state) const noexcept
    {
        // The BA283's output capacitor: no DC reaches the transformer.
        const auto x = input - state.couplingIn + dcBlockCoeff * state.couplingOut;
        state.couplingIn = input;
        state.couplingOut = x;
        // 21.1 V / 22.9 V peak: +26 dBu less / more a touch (single +24 V rail).
        constexpr double railPositive = VoxalistSignalLevel::fromVolts (21.11f);
        constexpr double railNegative = VoxalistSignalLevel::fromVolts (22.90f);
        const auto rail = x >= 0.0 ? railPositive : railNegative;
        const auto clipped = x / std::pow (1.0 + std::pow (std::abs (x) / rail, 8.0), 0.125);

        state.flux = state.flux * fluxLeak + clipped * fluxScale;
        const auto u = state.flux / fullScaleFlux;
        const auto u2 = u * u;
        constexpr double evenCoefficient = 0.025, oddCoefficient = 0.049;
        const auto cored = clipped + fullScaleFlux * (evenCoefficient * u2 * u2 + oddCoefficient * u2 * u2 * u);

        // Output transformer primary: blocks DC (including the even term's
        // offset).
        const auto out = cored - state.dcBlockPreviousIn + dcBlockCoeff * state.dcBlockPreviousOut;
        state.dcBlockPreviousIn = cored;
        state.dcBlockPreviousOut = out;
        return out;
    }

    static constexpr double fullScaleFlux = VoxalistSignalLevel::fromVolts (21.91f); // +26dBu peak at 20Hz

    // First-order low-pass, bilinear and matched at min(18 kHz, 0.4 fs) so
    // its corner above Nyquist at 44.1/48k still reads right in band.
    std::array<double, 6> firstOrderLowPass (double cornerHz) const
    {
        const auto wc = 2.0 * kPi * cornerHz;
        const auto wm = 2.0 * kPi * juce::jmin (18000.0, sampleRate * 0.4);
        const auto c = wm / std::tan (wm / (2.0 * sampleRate));
        return { wc, wc, 0.0, c + wc, wc - c, 0.0 };
    }

    void updateAllCoefficients (bool lowFreqChanged, bool midFreqChanged, bool hpfFreqChanged)
    {
        using Design = juce::dsp::IIR::ArrayCoefficients<double>;
        const auto lowIdx = juce::jlimit (0, numLowFreqs - 1, cachedLowFreqIndex);
        const auto midIdx = juce::jlimit (0, numMidFreqs - 1, cachedMidFreqIndex);
        const auto hpfIdx = juce::jlimit (0, numHpfFreqs - 1, cachedHpfFreqIndex);
        // The gain caches start at numeric_limits::lowest() to force the
        // first real setParameters() through; clamp before using them so a
        // slot seeded from prepare()'s call stays finite.
        const auto lowGain = juce::jlimit (-16.0, 16.0, (double) cachedLowGainDb);
        const auto midGain = juce::jlimit (-18.0, 18.0, (double) cachedMidGainDb);
        const auto highGain = juce::jlimit (-16.0, 16.0, (double) cachedHighGainDb);

        const auto low = shelfAt (lowShelfTables()[(size_t) lowIdx], lowGain);
        const auto high = shelfAt (highShelfTable(), highGain);
        const auto lowCoeffs = Design::makeLowShelf (sampleRate, low.hz, low.q, juce::Decibels::decibelsToGain (low.gainDb));
        const auto highCoeffs = Design::makeHighShelf (sampleRate, juce::jmin (high.hz, sampleRate * 0.45), high.q,
                                                       juce::Decibels::decibelsToGain (high.gainDb));

        // B211 presence: wiper from the gain mark, then the circuit's weights,
        // centre and bandwidth (Q pre-warped as in MarkVEQModule).
        const auto& leg = presenceLegs()[(size_t) midIdx];
        const auto wiper = juce::jlimit (0.0, 1.0, 0.5 - midGain / 32.0);
        const auto series = wiper * (1.0 - wiper) * presencePotOhms + presenceLegOhms + leg.coilOhms;
        constexpr double r1 = 6.8e3, r2 = 6.8e3, r3 = 8.2e3;
        constexpr double conductance = 1.0 / r1 + 1.0 / r2 + 1.0 / r3;
        const auto boost = r1 * r3 * conductance * (1.0 - wiper) / series;
        const auto cut = r2 * r3 * conductance * wiper / series;
        const auto w0 = 1.0 / std::sqrt (leg.henries * leg.farads);
        const auto centreHz = w0 / (2.0 * kPi);
        const auto digitalW0 = 2.0 * kPi * centreHz / sampleRate;
        const auto bandpass = Design::makeBandPass (sampleRate, centreHz,
                                                    w0 * leg.henries / series * std::sin (digitalW0) / digitalW0);

        const auto& hpf = hpfFits()[(size_t) hpfIdx];
        const auto hpf2Coeffs = Design::makeHighPass (sampleRate, hpf.secondHz, hpf.secondQ);
        const auto firstOrder = Design::makeFirstOrderHighPass (sampleRate, hpf.firstHz);
        const std::array<double, 6> hpf1Coeffs { firstOrder[0], firstOrder[1], 0.0, firstOrder[2], firstOrder[3], 0.0 };

        // A frequency change flips the active slot: the outgoing slot keeps
        // its coefficients and history to render the old setting while the
        // blend crosses over; gain-only changes update the active slot.
        if (lowFreqChanged) lowActiveSlot = 1 - lowActiveSlot;
        if (midFreqChanged) midActiveSlot = 1 - midActiveSlot;
        if (hpfFreqChanged) hpfActiveSlot = 1 - hpfActiveSlot;

        boostWeight[(size_t) midActiveSlot] = boost;
        cutWeight[(size_t) midActiveSlot] = cut;
        hpfGain[(size_t) hpfActiveSlot] = juce::Decibels::decibelsToGain (hpf.gainDb);
        for (auto& ch : channelState)
        {
            if (lowFreqChanged) ch.lowShelf[(size_t) lowActiveSlot].reset();
            ch.lowShelf[(size_t) lowActiveSlot].setCoefficients (lowCoeffs);
            if (midFreqChanged)
            {
                ch.midForward[(size_t) midActiveSlot].reset();
                ch.midFeedback[(size_t) midActiveSlot].reset();
            }
            ch.midForward[(size_t) midActiveSlot].setCoefficients (bandpass);
            ch.midFeedback[(size_t) midActiveSlot].setCoefficients (bandpass);
            ch.highShelf.setCoefficients (highCoeffs);
            if (hpfFreqChanged)
            {
                ch.hpfSecondOrder[(size_t) hpfActiveSlot].reset();
                ch.hpfFirstOrder[(size_t) hpfActiveSlot].reset();
            }
            ch.hpfSecondOrder[(size_t) hpfActiveSlot].setCoefficients (hpf2Coeffs);
            ch.hpfFirstOrder[(size_t) hpfActiveSlot].setCoefficients (hpf1Coeffs);
        }

        if (lowFreqChanged) { lowFreqBlend.setCurrentAndTargetValue (0.0f); lowFreqBlend.setTargetValue (1.0f); }
        if (midFreqChanged) { midFreqBlend.setCurrentAndTargetValue (0.0f); midFreqBlend.setTargetValue (1.0f); }
        if (hpfFreqChanged) { hpfFreqBlend.setCurrentAndTargetValue (0.0f); hpfFreqBlend.setTargetValue (1.0f); }
    }

    static constexpr double presencePotOhms = 10.0e3, presenceLegOhms = 2.7e3;
    static constexpr float freqSwitchCrossfadeSeconds = 0.025f;
    std::array<ChannelState, 2> channelState;
    juce::SmoothedValue<float> hpfFreqBlend, lowFreqBlend, midFreqBlend, hpfBlend;
    std::array<double, 2> boostWeight {}, cutWeight {}, hpfGain { 1.0, 1.0 };
    int lowActiveSlot = 0, midActiveSlot = 0, hpfActiveSlot = 0;
    bool hpfEnabled = false;
    double preampGain = 1.0;
    double dcBlockCoeff = 0.9996, fluxScale = 0.0, fluxLeak = 1.0;
    int cachedLowFreqIndex = -1, cachedMidFreqIndex = -1, cachedHpfFreqIndex = -1;
    float cachedLowGainDb = std::numeric_limits<float>::lowest();
    float cachedMidGainDb = std::numeric_limits<float>::lowest();
    float cachedHighGainDb = std::numeric_limits<float>::lowest();
    double sampleRate = 44100.0;
};
