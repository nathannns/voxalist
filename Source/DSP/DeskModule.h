#pragma once
#include <JuceHeader.h>

// Ported from Threadline (Source/DSP/DeskModule.h). Voxalist's slots handle bypass, so
// Threadline's setEnabled() is gone; nothing else changed. See THIRD_PARTY_NOTICES.md.
//
// "Desk" -- a console-summing-style coloration stage. Its core shaping
// curve is an inverse-power soft-clip/compand function -- for x >= 0,
// y = 1-(1-x)^n; for x < 0, mirrored (odd symmetry) -- generalizing the
// specific n=2 "inverse square" curve used by Airwindows' Console-series
// plugins (Copyright (c) airwindows, MIT license; that exact 1-(1-x)^2 /
// 1-(1-x)^0.5 formulation is itself credited in Airwindows' own source to
// "torridgristle" under the MIT license) to a continuously variable
// steepness selected by the Style control, blended against dry by Amount.
// This is an original architecture/implementation around that small
// credited technique, not a port of any specific Airwindows plugin file.
//
// HEADROOM. That curve is defined on a [-1,1] domain and saturates exactly
// at its edge: its slope reaches zero at |x| = 1 and it is flat from there
// on, so anything hotter is not soft-clipped but destroyed. Applied at
// unity that put the saturation point at 0 dBFS, which is an arbitrary
// place for a console's rail and one Desk's own position in the chain
// walks straight past -- it sits after Amp, Cab and the reverbs, where
// above-0 dBFS peaks are routine, and the output limiter downstream exists
// precisely because they happen. Measured with a 1 kHz sine at Style max,
// Amount 100%: an input peak of 1.5 came out pinned dead flat at 1.000 with
// 30.4% THD and -1.6 dB of gain, and a peak of 3.0 at 39.0% THD and -7.5 dB
// -- a brickwall limiter, not a coloration.
//
// The curve is intrinsically bounded, so the only fix is to move where it
// saturates: the stage now evaluates H * f(x/H) with H = +6 dB, the
// conventional analogue "rail above nominal" headroom. The shape is
// identical -- what moves is the level at which colour turns into clipping.
// Same measurement after: 16.4% THD at a 1.5 peak and 30.4% at 3.0.
// Coloration at ordinary levels is roughly halved as a consequence (10.2%
// -> 4.7% THD at a 0.5 peak).
//
// LEVEL. f's slope at zero is n, so Amount added gain along with colour:
// switching Desk on measured +3.1 dB at the default (35%, Classic) and
// +9.4 dB at 100% Hot on a -30 dBFS sine -- louder reads as better, and no
// other coloration stage here jumps when engaged. The blend is now divided
// by its own small-signal slope, 1 + Amount * (n - 1): unity gain at every
// setting and otherwise the same waveform, so THD at any level, Amount and
// Style is what it was. Kept over the alternative of feeding the curve
// x/(nH) (unity gain with the rail intact, but ~10 dB less distortion at
// every level; user's choice 2026-10-23). The cost is that hot peaks come
// down with everything else: at Amount 100% the output tops out at H/n,
// i.e. +2.5 / -1.0 / -3.5 dBFS for Subtle / Classic / Hot.
//
// Both controls are ramped. Amount is continuous and gets an ordinary 20 ms
// ramp; Style picks between three fixed exponents, so switching crossfades
// between the two curves' outputs over the same 20 ms rather than sliding
// the exponent -- the same treatment TrifoldSweep gives its own discrete
// Drive/Range switch. Before this, Desk was the only DSP module here with
// no parameter smoothing at all: both stepped at block boundaries.
class DeskModule
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        // Same 20ms ramp OutputGainNode's gainSmoothed and GraphicEQModule's
        // band gains use.
        amountSmoothed.reset (spec.sampleRate, 0.02);
        styleBlend.reset (spec.sampleRate, 0.02);
        reset();
    }

    void reset()
    {
        amountSmoothed.setCurrentAndTargetValue (amount);
        styleBlend.setCurrentAndTargetValue (1.0f);
        previousPower = power;
    }

    // amountPercent: 0-100, dry/wet blend of the shaping curve.
    // stylePower: the curve's exponent n -- higher n compands harder.
    void setParameters (float amountPercent, float stylePower)
    {
        amount = juce::jlimit (0.0f, 1.0f, amountPercent * 0.01f);
        amountSmoothed.setTargetValue (amount);

        const auto requested = juce::jlimit (1.2f, 3.5f, stylePower);
        if (! juce::approximatelyEqual (requested, power))
        {
            // Retarget from the current target rather than from the
            // mid-crossfade blend, so repeated fast switching stays
            // continuous in the same (bounded) way TrifoldSweep's own mode
            // retarget does.
            previousPower = power;
            power = requested;
            styleBlend.setCurrentAndTargetValue (0.0f);
            styleBlend.setTargetValue (1.0f);
        }
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        // Settled at zero means genuinely nothing to do; a moving Amount
        // still has to be rendered so the ramp is audible rather than
        // snapped on the block it finishes.
        if (! amountSmoothed.isSmoothing() && amountSmoothed.getCurrentValue() <= 0.00001f)
            return;

        const auto channels = buffer.getNumChannels();
        // Sample-outer, channel-inner so both smoothed values advance exactly
        // once per sample and both channels read the same value -- calling
        // getNextValue() per channel would desync L/R and double the ramp
        // rate (the same reasoning GraphicEQModule documents).
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto blendAmount = amountSmoothed.getNextValue();
            const auto blendStyle = styleBlend.getNextValue();
            // Small-signal slope of what is about to be written; the Style
            // crossfade blends the two curves, so it blends their slopes too.
            const auto slope = blendStyle < 1.0f ? previousPower + (power - previousPower) * blendStyle : power;
            const auto makeup = 1.0f / (1.0f + blendAmount * (slope - 1.0f));

            for (int ch = 0; ch < channels; ++ch)
            {
                auto* samples = buffer.getWritePointer (ch);
                const auto x = samples[i];
                auto shaped = shape (x, power);
                if (blendStyle < 1.0f)
                    shaped = shape (x, previousPower) * (1.0f - blendStyle) + shaped * blendStyle;
                samples[i] = juce::jmap (blendAmount, x, shaped) * makeup;
            }
        }
    }

private:
    // H * f(x/H). f is unchanged; H only moves where it saturates.
    static float shape (float x, float exponent)
    {
        const auto clamped = juce::jlimit (-1.0f, 1.0f, x * (1.0f / headroom));
        const auto shaped = clamped >= 0.0f
            ?  (1.0f - std::pow (1.0f - clamped, exponent))
            : -(1.0f - std::pow (1.0f + clamped, exponent));
        return headroom * shaped;
    }

    // +6 dB over full scale. Deliberately a fixed constant and not a control: it sets
    // where the modelled rail sits, the same way a real console's does. Under Voxalist's
    // calibration (0 dBFS = +22 dBu) that is +28 dBu, a typical console rail.
    static constexpr float headroom = 2.0f;

    float amount = 0.0f;
    float power = 2.0f, previousPower = 2.0f;
    juce::SmoothedValue<float> amountSmoothed { 0.0f };
    juce::SmoothedValue<float> styleBlend { 1.0f };
};
