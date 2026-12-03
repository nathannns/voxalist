#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"
#include "SaturationTables.h"

// "Saturation" -- three vocal colours fitted black-box to Soundtoys Decapitator (Tools/SatReference):
//   0: Tube = style T, 1: Iron = style N, 2: Tape = style A. Drive 0..100 % = Decapitator Drive 0..5.
// Decapitator's Drive is an input gain into ONE fixed circuit per style (T 2.4, N 3.0, A 3.35 dB per Drive unit:
// its harmonic-vs-level curves line up across Drive within 0.04-0.3 dB), so each type is one model driven harder:
//   input gain -> [Iron: transformer flux] -> [signal-driven bias] -> curve (residual ADAA1)
//   -> [level-dependent response] -> the style's small-signal response -> input gain divided back out
//   (unity small signal, like Decapitator's Auto).
// The styles are not memoryless: Tube's operating point jumps on a loud note, overshoots ~25 ms after the attack
// and settles (the dip after each attack); Iron's swings away and back over ~250 ms after an onset (its dip), sooner
// when louder, and on a loud held note moves away again from ~0.4 s, settling by ~1 s (its steady even harmonics). Tube's response also moves with the instantaneous level, within each cycle and whatever the note's
// pitch: a pole near 9 kHz slides down and a low bell deepens; Tape's top drops with its level's envelope above about
// -16 dBFS.
// All were measured on Decapitator's tones and bursts, and the curves were fitted in the time domain on vocals,
// bursts and steady tones against its true response and latency; Iron's and Tube's curves were then rescaled to match
// N's / T's distortion spectra on vocals (their even harmonics swing in sign, which a waveform fit averages away).
//
// VOCAL SAFEGUARDS:
//   * Complementary Sibilance Safe pre/de-emphasis shelves attenuate 4.2 kHz+ before the curve and
//     restore the exact inverse after it: less "ess-splatter", flat in the linear regime.
//   * The input passes straight through; only the curve's residual (curve - u) gets 1st-order ADAA
//     (no half-sample delay on the signal, so Mix never comb-filters). The slot runs this module
//     inside its own 2x when the rack is at 1x.
class SaturationModule
{
public:
    static constexpr int numTypes = 3;

    SaturationModule() { (void) tables(); } // build the residual tables off the audio thread

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        dcBlockCoeff = 1.0 - (2.0 * juce::MathConstants<double>::pi * 5.0) / sampleRate;

        for (int t = 0; t < numTypes; ++t)
        {
            const auto& r = SaturationTables::response[t];
            auto& s = channels[0].response[(size_t) t];
            s[0].set (TptSvf::Mode::highPass, sampleRate, r.hpHz, r.hpQ);
            s[1].setMatched (TptSvf::Mode::bell, sampleRate, r.b1Hz, r.b1Q, r.b1Db);
            s[2].setMatched (TptSvf::Mode::bell, sampleRate, r.b2Hz, r.b2Q, r.b2Db);
            s[3].setMatched (TptSvf::Mode::highShelf, sampleRate, r.hsHz, r.hsQ, r.hsDb);
            double at1k = 0.0;
            for (auto& f : s) at1k += f.responseDb (sampleRate, 1000.0);
            responseTrim[(size_t) t] = std::pow (10.0, -at1k / 20.0); // 0 dB at 1 kHz exactly
            const auto& mod = SaturationTables::modulation[t];
            channels[0].lfBand[(size_t) t].set (TptSvf::Mode::bandPass, sampleRate, mod.bpHz, mod.bpQ);
            for (size_t c = 1; c < channels.size(); ++c)
            {
                for (size_t k = 0; k < s.size(); ++k) channels[c].response[(size_t) t][k].copyCoefficients (s[k]);
                channels[c].lfBand[(size_t) t].copyCoefficients (channels[0].lfBand[(size_t) t]);
            }

            const auto& m = SaturationTables::model[t];
            const auto onePole = [this] (double tau) { return tau > 0.0 ? 1.0 - std::exp (-1.0 / (tau * sampleRate)) : 1.0; };
            auto& c = coeffs[(size_t) t];
            c.iron = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * m.ironHz / sampleRate);
            c.a1 = onePole (m.t1);
            c.a2 = onePole (m.t2);
            c.a3 = onePole (m.t3);
            c.pulseFast = onePole (m.pulseFast);
            c.pulseSlow = onePole (m.pulseSlow);
            c.hold = onePole (m.holdTau);
            c.env = onePole (mod.envTau);
            const auto g = std::tan (juce::MathConstants<double>::pi * juce::jmin (mod.hpHz, 0.45 * sampleRate) / sampleRate);
            c.hp = g / (1.0 + g);
        }

        driveSmoothed.reset (sampleRate, 0.02);
        toneSmoothed.reset (sampleRate, 0.02);
        sibSafeSmoothed.reset (sampleRate, 0.02);
        mixSmoothed.reset (sampleRate, 0.02);
        outputSmoothed.reset (sampleRate, 0.02);
        typeBlend.reset (sampleRate, 0.02);
        reset();
    }

    void reset()
    {
        for (auto& ch : channels)
        {
            ch.sibPre.reset();
            ch.sibPost.reset();
            ch.toneTiltLow.reset();
            ch.toneTiltHigh.reset();
            for (auto& s : ch.types) s = {};
            for (auto& s : ch.response) for (auto& f : s) f.reset();
            for (auto& f : ch.lfBand) f.reset();
            ch.dcPrevIn = ch.dcPrevOut = 0.0;
        }
        driveSmoothed.setCurrentAndTargetValue (driveSmoothed.getTargetValue());
        toneSmoothed.setCurrentAndTargetValue (toneSmoothed.getTargetValue());
        sibSafeSmoothed.setCurrentAndTargetValue (sibSafeSmoothed.getTargetValue());
        mixSmoothed.setCurrentAndTargetValue (mixSmoothed.getTargetValue());
        outputSmoothed.setCurrentAndTargetValue (outputSmoothed.getTargetValue());
        typeBlend.setCurrentAndTargetValue (1.0f);
        previousType = currentType;
        coeffCountdown = 0;
        updateFilters (sibSafeSmoothed.getCurrentValue(), toneSmoothed.getCurrentValue());
    }

    // satTypeIndex: 0 = Tube (T), 1 = Iron (N), 2 = Tape (A).
    void setParameters (int satTypeIndex, float drivePercent, float tonePercent,
                        float sibSafePercent, float mixPercent, float outputDb)
    {
        const auto clampedType = juce::jlimit (0, numTypes - 1, satTypeIndex);
        if (clampedType != currentType)
        {
            previousType = currentType;
            currentType = clampedType;
            for (auto& ch : channels) // the incoming type starts from rest
            {
                ch.types[(size_t) currentType] = {};
                ch.lfBand[(size_t) currentType].reset();
            }
            typeBlend.setCurrentAndTargetValue (0.0f);
            typeBlend.setTargetValue (1.0f);
        }

        driveSmoothed.setTargetValue (juce::jlimit (0.0f, 1.0f, drivePercent * 0.01f));
        toneSmoothed.setTargetValue (juce::jlimit (-1.0f, 1.0f, tonePercent * 0.01f));
        sibSafeSmoothed.setTargetValue (juce::jlimit (0.0f, 1.0f, sibSafePercent * 0.01f));
        mixSmoothed.setTargetValue (juce::jlimit (0.0f, 1.0f, mixPercent * 0.01f));
        outputSmoothed.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-12.0f, 12.0f, outputDb)));
    }

    // The type's static curve at this Drive (no bias), for the card's screen.
    static double transferCurve (int type, double x, float drive01) noexcept
    {
        const auto t = juce::jlimit (0, numTypes - 1, type);
        const auto g = inputGain (t, drive01);
        const auto u = g * x;
        return (u + tables().residual (t, u)) / g;
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const auto numChannels = juce::jmin (2, buffer.getNumChannels());

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto drive01 = driveSmoothed.getNextValue();
            const auto tone = toneSmoothed.getNextValue();
            const auto sibSafe = sibSafeSmoothed.getNextValue();
            const auto wetMix = mixSmoothed.getNextValue();
            const auto outGain = outputSmoothed.getNextValue();
            const auto cross = (double) typeBlend.getNextValue();

            if (--coeffCountdown <= 0)
            {
                updateFilters (sibSafe, tone);
                coeffCountdown = 16;
            }

            const bool crossfading = cross < 0.9999 && previousType != currentType;

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto& state = channels[(size_t) ch];
                const auto dry = (double) buffer.getSample (ch, i);

                const auto preFiltered = state.sibPre.process (dry);
                auto shaped = evaluateType (currentType, preFiltered, drive01, state);
                if (crossfading)
                {
                    const auto prevShaped = evaluateType (previousType, preFiltered, drive01, state);
                    shaped = prevShaped * (1.0 - cross) + shaped * cross;
                }

                // The curve's DC (its even harmonics, the bias) is removed, as in the reference.
                const auto dcFree = shaped - state.dcPrevIn + dcBlockCoeff * state.dcPrevOut;
                state.dcPrevIn = shaped;
                state.dcPrevOut = dcFree;

                auto wet = state.sibPost.process (dcFree);
                wet = state.toneTiltHigh.process (state.toneTiltLow.process (wet));

                const auto mixed = dry + (double) wetMix * (wet - dry);
                buffer.setSample (ch, i, (float) (mixed * (double) outGain));
            }
        }
    }

private:
    // Drive 0..1 -> Decapitator Drive 0..5 -> the style's input gain.
    static double inputGain (int type, float drive01) noexcept
    {
        return std::exp (SaturationTables::model[type].stepDb * 5.0 * (double) drive01 * (std::log (10.0) / 20.0));
    }

    // Residual r = curve - u per type and its antiderivative R, on an even grid built from the fitted knots
    // (the curve is piecewise linear between them, as fitted); outside the grid the end segments continue.
    struct Tables
    {
        static constexpr int n = 4097;
        static constexpr double x0 = -12.0, h = 24.0 / (n - 1);
        std::array<std::array<double, n>, numTypes> r {}, R {}, hf {}, lf {};

        Tables()
        {
            using namespace SaturationTables;
            for (int t = 0; t < numTypes; ++t)
            {
                auto& rr = r[(size_t) t];
                auto& RR = R[(size_t) t];
                int k = 0;
                for (int j = 0; j < n; ++j)
                {
                    const auto x = x0 + j * h;
                    while (k < numKnots - 2 && knots[k + 1] < x) ++k;
                    const auto f = (x - knots[k]) / (knots[k + 1] - knots[k]);
                    rr[(size_t) j] = (double) residualAtKnots[t][k] + f * ((double) residualAtKnots[t][k + 1] - (double) residualAtKnots[t][k]);
                }
                RR[0] = 0.0;
                for (int j = 1; j < n; ++j) RR[(size_t) j] = RR[(size_t) j - 1] + 0.5 * h * (rr[(size_t) j - 1] + rr[(size_t) j]);

                k = 0; // the modulation depths, linear between their own knots, held beyond them
                for (int j = 0; j < n; ++j)
                {
                    const auto x = juce::jlimit (modKnots[0], modKnots[numModKnots - 1], x0 + j * h);
                    while (k < numModKnots - 2 && modKnots[k + 1] < x) ++k;
                    const auto f = (x - modKnots[k]) / (modKnots[k + 1] - modKnots[k]);
                    hf[(size_t) t][(size_t) j] = (double) hfAtKnots[t][k] + f * ((double) hfAtKnots[t][k + 1] - (double) hfAtKnots[t][k]);
                    lf[(size_t) t][(size_t) j] = (double) lfAtKnots[t][k] + f * ((double) lfAtKnots[t][k + 1] - (double) lfAtKnots[t][k]);
                }
            }
        }

        void modulation (int t, double x, double& hfDepth, double& lfDepth) const noexcept
        {
            const auto p = juce::jlimit (0.0, (double) (n - 1) - 1.0e-9, (x - x0) / h);
            const auto j = (size_t) p; const auto f = p - (double) j;
            hfDepth = hf[(size_t) t][j] + (hf[(size_t) t][j + 1] - hf[(size_t) t][j]) * f;
            lfDepth = lf[(size_t) t][j] + (lf[(size_t) t][j + 1] - lf[(size_t) t][j]) * f;
        }

        double residual (int t, double x) const noexcept
        {
            const auto& rr = r[(size_t) t];
            const auto p = (x - x0) / h;
            if (p <= 0.0) return rr[0] + (rr[1] - rr[0]) * p;
            if (p >= n - 1) return rr[n - 1] + (rr[n - 1] - rr[n - 2]) * (p - (n - 1));
            const auto j = (int) p; const auto f = p - j;
            return rr[(size_t) j] + (rr[(size_t) j + 1] - rr[(size_t) j]) * f;
        }

        double integral (int t, double x) const noexcept
        {
            const auto& rr = r[(size_t) t]; const auto& RR = R[(size_t) t];
            const auto p = (x - x0) / h;
            const auto j = juce::jlimit (0, n - 2, (int) std::floor (p));
            const auto f = p - j; // beyond the ends f runs past [0, 1]: the end segment's line, integrated
            const auto a = rr[(size_t) j], b = rr[(size_t) j + 1] - rr[(size_t) j];
            return RR[(size_t) j] + h * (a * f + 0.5 * b * f * f);
        }
    };

    static const Tables& tables() noexcept
    {
        static const Tables t;
        return t;
    }

    struct TypeState
    {
        double ironLp = 0.0, ironPrev = 0.0;        // flux low-pass, previous flux residual
        double fast = 0.0, slow = 0.0, level = 0.0;  // Tube bias one-poles
        double pulse[5] {};                          // Iron pulse: 2 fast + 3 slow one-poles
        double hold[4] {};                           // Iron held-note bias one-poles (holdPoles <= 4)
        double hpState = 0.0;                        // level-dependent high-frequency term
        double env1 = 0.0, env2 = 0.0;               // Tape: the level envelope the response follows
        double prevU = 0.0, prevR = 0.0; bool primed = false; // ADAA
    };

    static_assert (SaturationTables::model[0].holdPoles <= 4 && SaturationTables::model[1].holdPoles <= 4
                   && SaturationTables::model[2].holdPoles <= 4, "TypeState::hold holds 4 poles");

    struct Coeffs { double iron = 1.0, a1 = 1.0, a2 = 1.0, a3 = 1.0, pulseFast = 1.0, pulseSlow = 1.0, hold = 1.0, env = 1.0, hp = 0.5; };

    struct ChannelState
    {
        TptSvf sibPre, sibPost, toneTiltLow, toneTiltHigh;
        std::array<TypeState, numTypes> types {};
        std::array<std::array<TptSvf, 4>, numTypes> response;
        std::array<TptSvf, numTypes> lfBand;         // level-dependent low-frequency term
        double dcPrevIn = 0.0, dcPrevOut = 0.0;
    };

    void updateFilters (float sibSafe01, float toneBipolar)
    {
        const auto sibDb = -5.5 * (double) sibSafe01;
        const auto tiltDb = 4.5 * (double) toneBipolar;
        for (auto& ch : channels)
        {
            ch.sibPre.set (TptSvf::Mode::highShelf, sampleRate, 4200.0, 0.68, sibDb);
            ch.sibPost.set (TptSvf::Mode::highShelf, sampleRate, 4200.0, 0.68, -sibDb);
            ch.toneTiltLow.set (TptSvf::Mode::lowShelf, sampleRate, 650.0, 0.55, -tiltDb);
            ch.toneTiltHigh.set (TptSvf::Mode::highShelf, sampleRate, 1800.0, 0.55, tiltDb);
        }
    }

    // Input gain, flux, bias, curve (ADAA on the residual), the type's measured response, gain back out.
    double evaluateType (int type, double x, float drive01, ChannelState& state) noexcept
    {
        const auto& m = SaturationTables::model[type];
        const auto& c = coeffs[(size_t) type];
        auto& s = state.types[(size_t) type];
        const auto gain = inputGain (type, drive01);
        auto v = gain * x;

        if (m.ironAmount != 0.0) // flux saturates on a low-passed copy; its residual is differentiated back
        {
            s.ironLp += c.iron * (v - s.ironLp);
            const auto z = s.ironLp, zk = z / m.ironKnee;
            const auto r = m.ironAmount * (z / std::sqrt (1.0 + zk * zk) - z);
            v += (r - (1.0 - c.iron) * s.ironPrev) / c.iron;
            s.ironPrev = r;
        }

        auto u = v;
        if (m.biased)
        {
            const auto level = std::abs (v);
            const auto over = level - m.th;
            const auto g = over > 0.0 ? std::pow (over, m.p) : 0.0;
            s.fast += c.a1 * (g - s.fast);
            s.slow += c.a2 * (g - s.slow);
            s.level += c.a3 * (level - s.level);
            u += m.k1 * s.fast - m.k2 * s.slow + m.c0 * s.level;
        }
        if (m.pulsed) // a fast envelope minus its slow follower: a dip that ends ~250 ms after an onset, sooner up when louder
        {
            const auto over = std::abs (v) - m.pulseTh;
            const auto g = over > 0.0 ? std::pow (over, m.pulseP) : 0.0;
            auto* q = s.pulse;
            q[0] += c.pulseFast * (g - q[0]);
            q[1] += c.pulseFast * (q[0] - q[1]);
            q[2] += c.pulseSlow * (q[1] - q[2]);
            q[3] += c.pulseSlow * (q[2] - q[3]);
            q[4] += c.pulseSlow * (q[3] - q[4]);
            u -= m.pulseMax * std::tanh (m.pulseGain * (q[1] - q[4]) / m.pulseMax);
        }
        if (m.holdK != 0.0) // a loud held note moves the operating point away again: 4 poles keep it out of the dip
        {
            const auto over = std::abs (v) - m.holdTh;
            auto in = over > 0.0 ? std::pow (over, m.holdP) : 0.0;
            for (int k = 0; k < m.holdPoles; ++k) in = (s.hold[k] += c.hold * (in - s.hold[k]));
            u -= m.holdBias * std::tanh (m.holdK * in);
        }

        const auto& tb = tables();
        double averaged;
        if (! s.primed)
        {
            s.primed = true;
            averaged = s.prevR = tb.residual (type, u);
        }
        else
        {
            const auto du = u - s.prevU;
            averaged = std::abs (du) > 1.0e-6 ? (tb.integral (type, u) - tb.integral (type, s.prevU)) / du
                                              : tb.residual (type, 0.5 * (u + s.prevU));
        }
        s.prevU = u;
        // ADAA's average sits half a sample late; extrapolate it back, else the compression lands with a phase lead
        // at high frequencies (+15 deg at 11 kHz under a loud note at 96 kHz, where Decapitator lags).
        const auto residual = 1.5 * averaged - 0.5 * s.prevR;
        s.prevR = averaged;

        // The response itself moves with the level: depth(level) x a fixed high-pass / band-pass of y. Tube: the
        // instantaneous level (any loud note does it to every frequency, within the cycle); Tape: its envelope.
        const auto y = u + residual;
        const auto hpLow = s.hpState + c.hp * (y - s.hpState);
        s.hpState = 2.0 * hpLow - s.hpState;
        double hfDepth, lfDepth;
        auto level = u;
        if (SaturationTables::modulation[type].envTau > 0.0)
        {
            s.env1 += c.env * (std::abs (v) - s.env1);
            s.env2 += c.env * (s.env1 - s.env2);
            level = juce::MathConstants<double>::halfPi * s.env2; // a sine reads its peak
        }
        tb.modulation (type, level, hfDepth, lfDepth);
        auto out = y + hfDepth * (y - hpLow) + lfDepth * state.lfBand[(size_t) type].process (y);
        for (auto& f : state.response[(size_t) type]) out = f.process (out);
        return out * responseTrim[(size_t) type] / gain;
    }

    std::array<ChannelState, 2> channels;
    std::array<Coeffs, numTypes> coeffs {};
    std::array<double, numTypes> responseTrim { 1.0, 1.0, 1.0 };
    juce::SmoothedValue<float> driveSmoothed { 0.50f }, toneSmoothed { 0.0f }, sibSafeSmoothed { 0.65f };
    juce::SmoothedValue<float> mixSmoothed { 0.50f }, outputSmoothed { 1.0f }, typeBlend { 1.0f };
    double sampleRate = 48000.0, dcBlockCoeff = 0.9993;
    int currentType = 0, previousType = 0, coeffCountdown = 0;
};
