#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "SAT-PRE" -- Tri-mode vocal harmonic saturator & preamp coloration module
// unifying three circuit-grounded nonlinear topologies from Threadline:
//   0: Tube -- Cathode-biased 12AX7 triode solved around a real quiescent DC
//              bias point (vBias = 0.38) so even-order H2 harmonics dominate,
//              adding condenser-tube chest warmth.
//   1: Iron -- Neve BA283AV single-rail Class-A stage + Marinair L01166 20 Hz
//              leaky voltage-integrator core flux (u^4 + u^5, adapted from
//              Threadline ChannelEQModule::classAStage), thickening vocal
//              low-mids (80-250 Hz) while staying clean above 1 kHz.
//   2: Tape -- Studer A80 transfer curve u / (1 + |u/1.70|^1.5)^(1/1.5) wrapped
//              in complementary 30 ips AES (17.5 us = 9.09 kHz) pre/de-emphasis
//              for silky odd-harmonic H3 peak rounding.
//
// VOCAL SAFEGUARDS:
//   * Small-signal derivative at x = 0 is analytically normalized to 1.0000
//     across every Drive setting (Threadline DeskModule rule: engaging or
//     increasing Drive adds harmonic density, never a deceptive volume jump).
//   * Complementary Sibilance Safe pre/de-emphasis shelves attenuate 4.2 kHz+
//     before the nonlinearity and restore the exact inverse after it, preventing
//     harsh sibilance intermodulation ("ess-splatter") while staying 100% flat
//     in the linear regime.
class SaturationModule
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        dcBlockCoeff = 1.0 - (2.0 * juce::MathConstants<double>::pi * 5.0) / sampleRate;
        fluxScale = 2.0 * juce::MathConstants<double>::pi * 20.0 / sampleRate;
        fluxLeak = 1.0 - 2.0 * juce::MathConstants<double>::pi * 2.0 / sampleRate;

        // 30 ips AES 17.5 us turnover (~9094 Hz), capped at +10 dB so high drive
        // compresses harsh vocal peaks smoothly into tape sheen.
        for (auto& ch : channels)
        {
            ch.tapePre.set (TptSvf::Mode::highShelf, sampleRate, 4800.0, 0.65, 9.0);
            ch.tapePost.set (TptSvf::Mode::highShelf, sampleRate, 4800.0, 0.65, -9.0);
            ch.tapeHeadBump.set (TptSvf::Mode::bell, sampleRate, 68.0, 0.90, 1.1);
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
            ch.tapePre.reset();
            ch.tapePost.reset();
            ch.tapeHeadBump.reset();
            ch.toneTiltLow.reset();
            ch.toneTiltHigh.reset();
            ch.dcPrevIn = ch.dcPrevOut = 0.0;
            ch.ironPrevIn = ch.ironPrevOut = ch.flux = 0.0;
            ch.adaaPrevX = 0.0;
            ch.adaaPrimed = false;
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

    // satTypeIndex: 0 = Tube, 1 = Iron, 2 = Tape (30 ips).
    void setParameters (int satTypeIndex, float drivePercent, float tonePercent,
                        float sibSafePercent, float mixPercent, float outputDb)
    {
        const auto clampedType = juce::jlimit (0, 2, satTypeIndex);
        if (clampedType != currentType)
        {
            previousType = currentType;
            currentType = clampedType;
            typeBlend.setCurrentAndTargetValue (0.0f);
            typeBlend.setTargetValue (1.0f);
        }

        driveSmoothed.setTargetValue (juce::jlimit (0.0f, 1.0f, drivePercent * 0.01f));
        toneSmoothed.setTargetValue (juce::jlimit (-1.0f, 1.0f, tonePercent * 0.01f));
        sibSafeSmoothed.setTargetValue (juce::jlimit (0.0f, 1.0f, sibSafePercent * 0.01f));
        mixSmoothed.setTargetValue (juce::jlimit (0.0f, 1.0f, mixPercent * 0.01f));
        outputSmoothed.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-12.0f, 12.0f, outputDb)));
    }

    // Memoryless transfer curve of each type at this Drive, for the card's screen (Iron's
    // drive acts on the LF core, which has no static curve, so Iron shows its rail).
    static double transferCurve (int type, double x, float drive01) noexcept
    {
        const auto driveGain = driveGainFor (type, drive01);
        if (type == 0)
        {
            const auto tb = std::tanh (tubeBias);
            return (std::tanh (x / tubeKnee * driveGain + tubeBias) - tb) / (1.0 - tb * tb) * tubeKnee / driveGain;
        }
        if (type == 1)
        {
            return ironRail (x);
        }
        const auto pre = x * driveGain;
        return pre / std::pow (1.0 + std::pow (std::abs (pre) / tapeKnee, 1.5), 1.0 / 1.5) / driveGain;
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

            // Drive scales the signal into the transfer curve and divides it back out, so the
            // x -> 0 slope stays exactly 1.000. Per-type dB ranges are fitted so a nominal
            // -18 dBFS RMS vocal reads ~0.1% THD at Drive 0, ~1% at noon, ~10% at Drive 100
            // (1 kHz for Tube/Tape; 100 Hz for Iron, whose drive pushes the LF core).
            const bool crossfading = cross < 0.9999 && previousType != currentType;
            const auto driveGain = driveGainFor (currentType, drive01);
            const auto prevDriveGain = crossfading ? driveGainFor (previousType, drive01) : driveGain;

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto& state = channels[(size_t) ch];
                const auto dry = (double) buffer.getSample (ch, i);

                const auto preFiltered = state.sibPre.process (dry);
                auto shaped = evaluateType (currentType, preFiltered, driveGain, state);
                if (crossfading)
                {
                    const auto prevShaped = evaluateType (previousType, preFiltered, prevDriveGain, state);
                    shaped = prevShaped * (1.0 - cross) + shaped * cross;
                }

                auto wet = state.sibPost.process (shaped);
                wet = state.toneTiltHigh.process (state.toneTiltLow.process (wet));

                const auto mixed = dry + (double) wetMix * (wet - dry);
                buffer.setSample (ch, i, (float) (mixed * (double) outGain));
            }
        }
    }

private:
    struct ChannelState
    {
        TptSvf sibPre, sibPost;
        TptSvf tapePre, tapePost, tapeHeadBump;
        TptSvf toneTiltLow, toneTiltHigh;
        double dcPrevIn = 0.0, dcPrevOut = 0.0;
        double ironPrevIn = 0.0, ironPrevOut = 0.0, flux = 0.0;
        double adaaPrevX = 0.0;
        bool adaaPrimed = false;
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

    static constexpr double tubeBias = 0.38, tubeKnee = 0.55, tapeKnee = 0.72;

    // BA283AV single-rail asymmetric output swing.
    static double ironRail (double x) noexcept
    {
        constexpr double railPos = 0.82, railNeg = 0.92;
        const auto rail = x >= 0.0 ? railPos : railNeg;
        return x / std::pow (1.0 + std::pow (std::abs (x) / rail, 8.0), 0.125);
    }

    // Drive 0..1 -> dB into the curve: { dB at Drive 0, span }, fitted per type (see process()).
    static double driveGainFor (int type, float drive01) noexcept
    {
        static constexpr std::array<std::array<float, 2>, 3> driveRangeDb {{
            { -35.0f, 40.0f },  // Tube: H2 grows ~linearly with level
            { 1.0f, 15.0f },    // Iron: LF core flux u^4/u^5
            { -16.0f, 29.5f }   // Tape: H3 grows as level^1.5
        }};
        const auto& r = driveRangeDb[(size_t) juce::jlimit (0, 2, type)];
        return (double) juce::Decibels::decibelsToGain (r[0] + r[1] * drive01);
    }

    // tanh around a real cathode bias point vBias = 0.38:
    // raw(u) = (tanh(u + b) - tanh(b)) / sech^2(b) -> exact slope 1.0 at u = 0!
    // tanh(s) = tangent line at s = b (passed straight through: no ADAA droop or half-sample
    // delay on the signal itself, so Mix never comb-filters) + curvature residual, which alone
    // gets 1st-order ADAA so its harmonics stay anti-aliased.
    double processTube (double x, double driveGain, ChannelState& state) noexcept
    {
        const auto invDriveGain = 1.0 / driveGain;
        constexpr double bias = tubeBias;
        const auto tanhBias = std::tanh (bias);
        const auto slopeAtBias = 1.0 - tanhBias * tanhBias;
        const auto invSlopeAtBias = 1.0 / slopeAtBias;

        constexpr double knee = tubeKnee;
        const auto u = (x / knee) * driveGain;
        const auto shifted = u + bias;

        // Residual r(s) = tanh(s) - tanh(b) - sech^2(b)(s - b); antiderivative R(s).
        const auto residual = [&] (double s) { return std::tanh (s) - tanhBias - slopeAtBias * (s - bias); };
        const auto residualIntegral = [&] (double s)
        {
            const auto d = s - bias;
            return VoxalistSignalLevel::logCoshStable (s) - tanhBias * s - 0.5 * slopeAtBias * d * d;
        };

        double curvature = 0.0;
        if (! state.adaaPrimed)
        {
            state.adaaPrimed = true;
            curvature = residual (shifted);
        }
        else
        {
            const auto dx = shifted - state.adaaPrevX;
            curvature = std::abs (dx) > 1.0e-5
                ? (residualIntegral (shifted) - residualIntegral (state.adaaPrevX)) / dx
                : residual (0.5 * (shifted + state.adaaPrevX));
        }
        state.adaaPrevX = shifted;

        const auto tanhVal = tanhBias + slopeAtBias * u + curvature;
        const auto centered = (tanhVal - tanhBias) * invSlopeAtBias;
        const auto rawOut = centered * knee * invDriveGain;

        // Cathode coupling high-pass removes any rectified DC shift under heavy H2 drive.
        const auto dcFree = rawOut - state.dcPrevIn + dcBlockCoeff * state.dcPrevOut;
        state.dcPrevIn = rawOut;
        state.dcPrevOut = dcFree;
        return dcFree;
    }

    // Neve BA283AV single-rail Class-A stage + Marinair 20 Hz transformer flux
    // core (adapted from Threadline ChannelEQModule::classAStage). The rail sits
    // at its fixed real level (clean on a nominal vocal); Drive pushes the core,
    // whose flux ~ V/f makes the harmonics rise below ~250 Hz while 1 kHz stays
    // clean. Small-signal slope is identically 1.0 (rail p=8 and core u^4/u^5
    // vanish to O(x^4) around zero).
    double processIron (double x, double driveGain, ChannelState& state) noexcept
    {
        const auto clipped = ironRail (x);

        // fullFlux: a nominal -18 dBFS RMS 100 Hz vowel reaches u ~ 0.6 at Drive 0.
        // The soft clamp keeps plosive-level LF bursts smooth instead of kinking.
        constexpr double fullFlux = 0.0593, uMax = 3.0;
        state.flux = state.flux * fluxLeak + clipped * fluxScale;
        const auto u = uMax * std::tanh (state.flux * driveGain / (fullFlux * uMax));
        const auto u2 = u * u;
        const auto cored = clipped + (fullFlux / driveGain) * (0.032 * u2 * u2 + 0.058 * u2 * u2 * u);

        const auto out = cored - state.ironPrevIn + dcBlockCoeff * state.ironPrevOut;
        state.ironPrevIn = cored;
        state.ironPrevOut = out;
        return out;
    }

    // Studer A80 30 ips AES magnetic transfer curve u / (1 + |u/k|^1.5)^(1/1.5)
    // (small-signal slope at u=0 is identically 1.0) wrapped in complementary
    // pre/de-emphasis + subtle 68 Hz head bump.
    double processTape (double x, double driveGain, ChannelState& state) noexcept
    {
        const auto pre = state.tapePre.process (x) * driveGain;
        const auto mag = std::abs (pre) / tapeKnee;
        const auto magCurve = pre / std::pow (1.0 + std::pow (mag, 1.5), 1.0 / 1.5);
        const auto post = state.tapePost.process (magCurve / driveGain);
        return state.tapeHeadBump.process (post);
    }

    double evaluateType (int type, double x, double driveGain, ChannelState& state) noexcept
    {
        if (type == 0)
        {
            return processTube (x, driveGain, state);
        }
        if (type == 1)
        {
            return processIron (x, driveGain, state);
        }
        return processTape (x, driveGain, state);
    }

    std::array<ChannelState, 2> channels;
    juce::SmoothedValue<float> driveSmoothed { 0.50f }, toneSmoothed { 0.0f }, sibSafeSmoothed { 0.65f };
    juce::SmoothedValue<float> mixSmoothed { 0.50f }, outputSmoothed { 1.0f }, typeBlend { 1.0f };
    double sampleRate = 48000.0;
    double dcBlockCoeff = 0.9993, fluxScale = 0.0026, fluxLeak = 0.9997;
    int currentType = 0, previousType = 0, coeffCountdown = 0;
};
