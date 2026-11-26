#pragma once
#include <JuceHeader.h>
#include <array>
#include <cmath>

// Ported from Threadline (Source/DSP/WeftlineModule.h); Threadline's setEnabled() is
// gone (Voxalist's slots handle bypass). WetEQ is a DAW mix-level EQ, so its native
// headroom already suits vocals. MIT notice: THIRD_PARTY_NOTICES.md.
//
// "Weftline" -- a port of yonie's WetEQ (github.com/yonie/WetEQ, MIT
// license): a four-band British console EQ modelled as six independent
// gyrator-tank circuits (HPF, LPF, LF shelf, LMF bell, HMF bell, HF shelf)
// rather than a cascade of linear biquads. Three things a biquad chain
// cannot do, all ported here:
//
//   * Saturate INSIDE the filter loop. Each stage is a state-variable
//     topology-preserving-transform filter with its op-amp nonlinearity
//     placed on the two integrator states themselves (see AnalogStage::
//     process()) -- exactly where the amplifier sits in a real gyrator
//     tank, so the stage's own resonance detunes and compresses as it is
//     driven, instead of staying exactly as linear as it was.
//   * Have a stage-by-stage identity. Each of the 6 stages cross-feeds a
//     small amount of the OTHER channel's signal at that same point in the
//     chain (see kStageBleed below) -- a bleed a later stage receives has
//     already been shaped by the stages before it, the way adjacent
//     channels leak the whole way down a real desk.
//   * Gain-dependent bandwidth on the two bell bands, with no Q knob at
//     all: proportionalQ() derives Q from the same boost/cut pot's wiper
//     position that sets the gain, because on the real circuit (a gyrator
//     tank sitting on that wiper) the series resistance damping the tank
//     IS the wiper -- a small boost is broad, a large one narrows, as a
///    consequence of the topology rather than a hand-added formula.
//
// GAIN is drive into the input op-amp, not a trim, and is not compensated
// at the output -- matches the source (there is no separate output/makeup
// knob on the original panel). Formulas ported from analogcore.h/
// eqengine.cpp's post-2026-08 revision, which runs entirely at host rate
// (an earlier 24kHz-downsample/quantize/dither design was removed upstream
// for being a digital fingerprint on a device that never had one -- there is
// nothing of that to port). Not ported: per-instance component-tolerance
// randomization and each stage's own analog noise floor, for the same
// pedalboard-stacking reason as WarplineModule.
class WeftlineModule
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        reset();
    }

    void reset()
    {
        for (auto& stage : stagesL) stage.reset();
        for (auto& stage : stagesR) stage.reset();
    }

    // gainDb: input drive, -20..+20dB. hpfFreq/lpfFreq: 20-2000Hz/2000-
    // 20000Hz, parked at their own travel extreme (20Hz / 20000Hz) takes the
    // filter fully out of circuit -- matches the original panel exactly.
    // low/lowMid/highMid/high: shelf/bell centre frequency (Hz) + gain (dB,
    // +/-15) for each of the 4 bands, low-to-high.
    void setParameters (float gainDb, float hpfFreq, float lpfFreq,
                        float lowFreq, float lowGainDb,
                        float lowMidFreq, float lowMidGainDb,
                        float highMidFreq, float highMidGainDb,
                        float highFreq, float highGainDb)
    {
        driveGain = juce::Decibels::decibelsToGain (juce::jlimit (-20.0f, 20.0f, gainDb));

        using Mode = AnalogStage::Mode;
        const auto hpfActive = hpfFreq > kHpfMin + 0.5f;
        const auto lpfActive = lpfFreq < kLpfMax - 0.5f;
        const auto lowMidQ = proportionalQ (lowMidGainDb);
        const auto highMidQ = proportionalQ (highMidGainDb);

        for (auto* stages : { &stagesL, &stagesR })
        {
            (*stages)[0].set (hpfActive ? Mode::highPass : Mode::bypass, sampleRate, hpfFreq, 0.0, 0.707);
            (*stages)[1].set (lpfActive ? Mode::lowPass : Mode::bypass, sampleRate, lpfFreq, 0.0, 0.707);
            (*stages)[2].set (Mode::lowShelf, sampleRate, lowFreq, lowGainDb, 0.707);
            (*stages)[3].set (Mode::bell, sampleRate, lowMidFreq, lowMidGainDb, lowMidQ);
            (*stages)[4].set (Mode::bell, sampleRate, highMidFreq, highMidGainDb, highMidQ);
            (*stages)[5].set (Mode::highShelf, sampleRate, highFreq, highGainDb, 0.707);
        }
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const auto stereo = buffer.getNumChannels() > 1;
        auto* left = buffer.getWritePointer (0);
        auto* right = stereo ? buffer.getWritePointer (1) : nullptr;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            auto l = left[i] * driveGain;
            auto r = (right != nullptr ? right[i] : left[i]) * driveGain;

            // Input amplifier -- the first op-amp in the strip, ahead of the
            // EQ, which is where Drive/Gain bites.
            l = kHeadroom * std::tanh (l / kHeadroom);
            r = kHeadroom * std::tanh (r / kHeadroom);

            // Six stages, in strip order: HPF, LPF, LF shelf, LMF bell, HMF
            // bell, HF shelf. Each takes a little of the OTHER channel's
            // signal at that same point in the chain and passes it on --
            // see the class comment.
            for (size_t stage = 0; stage < stagesL.size(); ++stage)
            {
                const auto pl = l, pr = r;
                l = stagesL[stage].process (pl, kHeadroom, stereo ? kStageBleed * pr : 0.0f);
                r = stagesR[stage].process (pr, kHeadroom, stereo ? kStageBleed * pl : 0.0f);
            }

            left[i] = l;
            if (right != nullptr)
                right[i] = r;
        }
    }

private:
    // A state-variable stage in topology-preserving-transform (TPT) form --
    // the digital equivalent of the two integrators (energy stores) a real
    // gyrator tank contains, with the nonlinearity placed in the integrator
    // path because that is physically where the op-amp sits.
    class AnalogStage
    {
    public:
        enum class Mode { bell, lowShelf, highShelf, highPass, lowPass, bypass };

        void reset() noexcept { ic1 = ic2 = 0.0f; }

        // fc/sr in Hz; gainDb only meaningful for bell/shelf modes.
        void set (Mode m, double sr, double fc, double gainDb, double q) noexcept
        {
            mode = m;
            if (m == Mode::bypass)
                return;

            const auto nyquist = sr * 0.5;
            fc = juce::jlimit (10.0, nyquist * 0.995, fc);
            const auto a = std::pow (10.0, gainDb / 40.0);
            const auto qq = juce::jmax (0.05, q);

            // Topology-preserving prewarp: g is the exact integrator gain,
            // so the corner lands exactly where asked rather than a few
            // percent low, the way the bilinear transform alone would put
            // it. Shelves additionally prewarp with sqrt(A) -- without it
            // the shelf's corner walks as its own gain changes and boost
            // stops mirroring cut.
            auto gg = std::tan (juce::MathConstants<double>::pi * fc / sr);
            if (m == Mode::lowShelf) gg /= std::sqrt (a);
            if (m == Mode::highShelf) gg *= std::sqrt (a);
            g = (float) gg;

            // k is 1/Q for every mode, bell included -- NOT divided by A the
            // way a "shelf-referenced Q" convention does, which would narrow
            // the boost a second time on top of the narrowing the gyrator
            // already produces and make boost/cut different widths. The pot
            // (via q, from proportionalQ() below) decides the width; nothing
            // else should.
            const auto kk = 1.0 / qq;
            k = (float) kk;

            // Output mix: one set of three coefficients selects what the
            // stage is, tapped from the same two integrator outputs every
            // time -- also how the real tank works, tapped differently.
            switch (m)
            {
                case Mode::bell:      m0 = 1.0f; m1 = (float) (kk * (a * a - 1.0)); m2 = 0.0f; break;
                case Mode::lowShelf:  m0 = 1.0f; m1 = (float) (kk * (a - 1.0)); m2 = (float) (a * a - 1.0); break;
                case Mode::highShelf: m0 = (float) (a * a);
                                      m1 = (float) (kk * (1.0 - a) * a);
                                      m2 = (float) (1.0 - a * a); break;
                case Mode::highPass:  m0 = 1.0f; m1 = -k; m2 = -1.0f; break;
                case Mode::lowPass:   m0 = 0.0f; m1 = 0.0f; m2 = 1.0f; break;
                case Mode::bypass:    break; // unreachable -- guarded above
            }

            const auto d = 1.0f + g * (g + k);
            a1 = 1.0f / d;
            a2 = g * a1;
            a3 = g * a2;
        }

        // headroom: how hard this stage's op-amp is being pushed. bleed:
        // signal from the other channel, injected here rather than once at
        // the input. Saturating v1/v2 (the integrator states) rather than
        // the output is what lets the stage's own resonance detune and
        // compress as it is driven, the way a real tank's amplifier running
        // out of headroom does.
        float process (float v0, float headroom, float bleed) noexcept
        {
            if (mode == Mode::bypass)
                return v0 + bleed;

            v0 += bleed;
            const auto v3 = v0 - ic2;
            auto v1 = a1 * ic1 + a2 * v3;
            auto v2 = ic2 + a2 * ic1 + a3 * v3;
            v1 = headroom * std::tanh (v1 / headroom);
            v2 = headroom * std::tanh (v2 / headroom);
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            return m0 * v0 + m1 * v1 + m2 * v2;
        }

    private:
        Mode mode = Mode::bypass;
        float g = 0.0f, k = 1.0f;
        float m0 = 1.0f, m1 = 0.0f, m2 = 0.0f;
        float a1 = 1.0f, a2 = 0.0f, a3 = 0.0f;
        float ic1 = 0.0f, ic2 = 0.0f;
    };

    // SSL-style proportional Q for the two bell bands: a console bell is a
    // gyrator tank sitting on the boost/cut pot's wiper, and that same wiper
    // sets both the gain AND the series resistance damping the tank -- heavy
    // damping (wide curve) near centre, light damping (narrow curve) at the
    // travel extremes. Rp is the pot, endOhms the wiper/end-stop/op-amp Zout
    // floor a real pot can't go below, tankZ0 the tank's characteristic
    // impedance sqrt(L/Cs), tankLoss the series loss in the tank itself.
    static double proportionalQ (double gainDb) noexcept
    {
        const auto travel = 0.5 * std::abs (gainDb) / 15.0; // wiper travel, 0..0.5
        const auto seriesOhms = kPotOhms * (0.5 - travel) + kTankLoss + kEndOhms;
        return kTankZ0 / seriesOhms;
    }

    double sampleRate = 44100.0;
    float driveGain = 1.0f;

    // hpf, lpf, low shelf, low-mid bell, high-mid bell, high shelf -- strip
    // order, matching the source exactly.
    std::array<AnalogStage, 6> stagesL, stagesR;

    static constexpr float kHeadroom = 2.6f;   // where each op-amp starts to bite
    // ~-40dB total bleed across the 6 stages, injected at each rather than
    // once at the input -- see the class comment.
    static constexpr float kStageBleed = 0.0041f;
    static constexpr float kHpfMin = 20.0f, kLpfMax = 20000.0f;
    static constexpr double kPotOhms = 10000.0, kEndOhms = 3600.0;
    static constexpr double kTankZ0 = 2600.0, kTankLoss = 90.0;
};
