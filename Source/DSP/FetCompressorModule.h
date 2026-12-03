#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "FET 76": UREI 1176 behaviour, voiced per revision after Waves CLA-76 (Blue = "Bluey", Rev B
// blue stripe; Black = "Blacky", Rev D-LN), fitted black-box to its renders (Tools/CompReference).
// Each revision's fitted numbers live in a Voicing (static curve per ratio, FET floor, attack and
// release laws, output roll-off); the circuit stages (gain cell, Class-A, push-pull, iron) are shared.
//
// Controls (the hardware front panel + CLA's Revision switch):
//   * Input  (-24..+24 dB into the fixed threshold; 0 dB = CLA-76 Input -30)
//   * Output (-24..+24 dB)
//   * Attack, Release (1..7 dials, 7 fastest)
//   * Ratio  (4:1, 8:1, 12:1, 20:1, ALL-Buttons)
//   * Revision (Blue, Black)
//
// Topology: FET gain cell -> feedback detector (after the cell, like the hardware) -> character
// stage -> output amp (clean until its rail, the 1176's +24 dBm maximum) -> output iron -> roll-off.
// The detector is a full-wave held true peak (HeldTruePeak): CLA-76 reads waveforms of equal peak alike
// (squares, pulses of either polarity within ~0.4 dB, 100 Hz = 1 kHz), and the hold keeps a steady tone's
// gain steady (no twice-per-cycle ripple, which adds bass distortion CLA-76 doesn't have).
// CLA-76's harmonics follow only the level after the gain cell (not the amount of reduction, not
// Output, no extra in ALL): H2 and H3 both rise 1 dB per dB, from a term fed through a ~250 Hz
// high-pass (so lows stay cleaner), plus low-frequency iron saturation.
class FetCompressorModule
{
public:
    // Fitted per revision; per-ratio fields are indexed 4, 8, 12, 20, All.
    struct Voicing
    {
        float thresholdDb;                    // ratio-4 threshold at Input 0 (detector peak, dBFS)
        std::array<float, 5> offsetDb;        // threshold offset per ratio
        std::array<float, 5> slope;           // dB of reduction requested per dB over
        std::array<float, 5> kneeDb;
        float rdsOn, rdsSoft;                 // FET floor: reduction flattens towards it
        float attackSlowSec, attackFastSec;   // dial 1 / dial 7
        float releaseSlowSec, releaseFastSec; // dial 1 / dial 7
        float tailWeight, attackTailMult, releaseTailMult; // second, slower envelope
        float hfHz, hfQ;                      // output roll-off: bilinear low-pass near Nyquist (CLA's own) ...
        float hf1Hz;                          // ... and a gentle one-pole after it
        float h2, h3;                         // character after the gain cell: x + h2 x xh + h3 x |xh|
        float ironDrive;                      // output iron: low-frequency flux saturation
    };

    // 0 = Blue, 1 = Black.
    static const Voicing& voicingFor (int revision) noexcept { return revision == 0 ? blueVoicing : blackVoicing; }

    // hostRateIn: the session rate when the rack runs oversampled (0 = spec.sampleRate); the roll-off follows it.
    void prepare (const juce::dsp::ProcessSpec& spec, double hostRateIn = 0.0)
    {
        sampleRate = spec.sampleRate;
        hostRate = hostRateIn > 0.0 ? hostRateIn : spec.sampleRate;
        outputIronL.prepare (sampleRate, 63.0);
        outputIronR.prepare (sampleRate, 63.0);
        inputGainSmoothed.reset (sampleRate, 0.02);
        outputGainSmoothed.reset (sampleRate, 0.02);
        characterHp = (float) std::exp (-juce::MathConstants<double>::twoPi * 250.0 / sampleRate);
        envelopeSmooth = (float) (1.0 - std::exp (-1.0 / (0.0004 * sampleRate)));
        outputRail = VoxalistSignalLevel::railForMaxOutputDbu (24.0f);
        dcBlock = (float) std::exp (-juce::MathConstants<double>::twoPi * 5.0 / sampleRate);
        scHpf.prepare (sampleRate);
        for (auto& e : envelope) e.prepare (sampleRate, peakHoldSec, peakDecaySec);
        setVoicing (v);
        reset();
    }

    void reset()
    {
        outputIronL.reset();
        outputIronR.reset();
        for (auto& f : hf) f.reset();
        hf1.fill (0.0f);
        hf1x.fill (0.0f);
        for (auto& c : character) c = Character {};
        for (auto& e : envelope) e.reset();
        scHpf.reset();
        envFast = envSlow = smoothed = 0.0f;
        lastGain = 1.0f;
        inputGainSmoothed.setCurrentAndTargetValue (inputGainSmoothed.getTargetValue());
        outputGainSmoothed.setCurrentAndTargetValue (outputGainSmoothed.getTargetValue());
    }

    void setRevision (int revision) noexcept
    {
        const auto r = juce::jlimit (0, 1, revision);
        if (r != revisionIndex)
        {
            revisionIndex = r;
            setVoicing (voicingFor (r));
        }
    }

    // The fit (Tools/CompReference) drives this directly.
    void setVoicing (const Voicing& newVoicing) noexcept
    {
        v = newVoicing;
        designRollOff();
        lastAttackDial = lastReleaseDial = -1.0f;
        lastRatio = -1;
    }

    void setParameters (float inputDb, float outputDb, float attackDial, float releaseDial, int ratioIndex)
    {
        inputGainSmoothed.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-24.0f, 24.0f, inputDb)));
        outputGainSmoothed.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-24.0f, 24.0f, outputDb)));

        const auto r = juce::jlimit (0, 4, ratioIndex);
        const auto a = juce::jlimit (1.0f, 7.0f, attackDial), rl = juce::jlimit (1.0f, 7.0f, releaseDial);
        if (r == lastRatio && juce::exactlyEqual (a, lastAttackDial) && juce::exactlyEqual (rl, lastReleaseDial))
            return;
        lastRatio = r; lastAttackDial = a; lastReleaseDial = rl;

        allButtons = r == 4;
        thresholdDb = v.thresholdDb + v.offsetDb[(size_t) r];
        slope = v.slope[(size_t) r];
        kneeDb = v.kneeDb[(size_t) r];

        // Dials interpolate geometrically between their end points.
        auto attackSec = v.attackSlowSec * std::pow (v.attackFastSec / v.attackSlowSec, (a - 1.0f) / 6.0f);
        auto releaseSec = v.releaseSlowSec * std::pow (v.releaseFastSec / v.releaseSlowSec, (rl - 1.0f) / 6.0f);
        if (allButtons)
        {
            attackSec = attackSec * 3.0f + 0.4e-3f;
            releaseSec *= 0.35f;
        }
        attackCoeff = timeCoefficient (attackSec);
        attackTailCoeff = timeCoefficient (attackSec * v.attackTailMult);
        releaseCoeff = timeCoefficient (releaseSec);
        releaseTailCoeff = timeCoefficient (releaseSec * v.releaseTailMult);
        tailWeight = allButtons ? 0.0f : v.tailWeight;
    }

    void setSidechainHighPass (float hz) noexcept { scHpf.setCutoff (hz); }

    float getGainReductionDb() const noexcept
    {
        return -juce::Decibels::gainToDecibels (lastGain, -120.0f);
    }

    // key: external sidechain (2 channels from keyOffset), or nullptr to detect on the input.
    void process (juce::AudioBuffer<float>& buffer, const float* const* key = nullptr, int keyOffset = 0)
    {
        const auto stereo = buffer.getNumChannels() > 1;
        auto* left = buffer.getWritePointer (0);
        auto* right = stereo ? buffer.getWritePointer (1) : nullptr;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto inGain = inputGainSmoothed.getNextValue();
            const auto outGain = outputGainSmoothed.getNextValue();

            auto l = left[i] * inGain;
            auto r = (right != nullptr ? right[i] : left[i]) * inGain;

            {
                // The detector reads the level before the gain cell (the hardware's feedback detector sees the output,
                // which plus the reduction is this): a held peak inside the loop would see stale pre-reduction peaks.
                // An external key is read at the Input knob's gain.
                const auto dl = scHpf.process (0, key != nullptr ? key[0][keyOffset + i] * inGain : l);
                const auto e = stereo ? juce::jmax (envelope[0].process (dl), envelope[1].process (scHpf.process (1, key != nullptr ? key[1][keyOffset + i] * inGain : r)))
                                      : envelope[0].process (dl);
                smoothed += (e - smoothed) * envelopeSmooth; // ~0.4 ms
                float request = 0.0f;
                if (smoothed > 1.0e-7f)
                    request = slope * softKnee (juce::Decibels::gainToDecibels (smoothed, -140.0f) - thresholdDb);
                envFast += (request - envFast) * (request > envFast ? attackCoeff : releaseCoeff);
                envSlow += (request - envSlow) * (request > envSlow ? attackTailCoeff : releaseTailCoeff);
                lastGain = gainFor (envFast + tailWeight * (envSlow - envFast));
            }

            l *= lastGain;
            r *= lastGain;

            l = (float) hf[0].process ((double) outputIronL.process (VoxalistSignalLevel::lineDriverRail (character[0].process (l, *this), outputRail), v.ironDrive));
            r = (float) hf[1].process ((double) outputIronR.process (VoxalistSignalLevel::lineDriverRail (character[1].process (r, *this), outputRail), v.ironDrive));
            hf1[0] = hf1B0 * l + hf1B1 * hf1x[0] + hf1P * hf1[0]; hf1x[0] = l;
            hf1[1] = hf1B0 * r + hf1B1 * hf1x[1] + hf1P * hf1[1]; hf1x[1] = r;
            l = hf1[0] * outGain;
            r = hf1[1] * outGain;

            left[i] = l;
            if (right != nullptr)
            {
                right[i] = r;
            }
        }
    }

private:
    // Iron: the core's low-passed (flux) share bends as flux |flux| (CLA-76's low-frequency H3 rises
    // 1 dB per dB of level, not 2 like a cubic), easing off before it can run away; highs pass clean.
    class Transformer
    {
    public:
        void prepare (double sr, double fluxHz)
        {
            fluxCoeff = (float) std::exp (-2.0 * juce::MathConstants<double>::pi * fluxHz / sr);
            reset();
        }

        void reset() noexcept { lp = 0.0f; }

        float process (float x, float drive) noexcept
        {
            lp = (1.0f - fluxCoeff) * x + fluxCoeff * lp;
            const auto bend = drive * std::abs (lp);
            return x - lp * bend / (1.0f + bend);
        }

    private:
        float fluxCoeff = 0.0f, lp = 0.0f;
    };

    struct Character
    {
        float hp = 0.0f, lp = 0.0f, dc = 0.0f;

        float process (float x, const FetCompressorModule& m) noexcept
        {
            lp = x + (lp - x) * m.characterHp;      // one-pole low-pass; x - lp = the ~250 Hz high-pass
            const auto xh = x - lp;
            const auto even = m.v.h2 * x * xh;
            dc = even + (dc - even) * m.dcBlock;     // the even term's DC, removed
            return x + (even - dc) + m.v.h3 * x * std::abs (xh);
        }
    };

    // CLA-76's own output low-pass moves with the session rate (bilinear near Nyquist): the Voicing holds the
    // 48 kHz one, these the 44.1 and 96 kHz ones, fitted to CLA-76 renders at those rates (within 0.2-0.5 dB to
    // 20 kHz; Waves ignores Revision by name at 44.1 kHz, so it was set by index there).
    struct RollOff { float hz, q, onePoleHz; };
    static constexpr RollOff blue441 { 21275.0f, 0.1000f, 251191.7f }, black441 { 21388.5f, 0.3606f, 26039.2f },
                             blue96 { 46560.0f, 0.3921f, 17821.2f },  black96 { 46560.0f, 0.6494f, 39195.9f };

    // At the session rate the roll-off is CLA-76's own filter at that rate. When the rack runs oversampled the
    // same corner would cut deep into the audio band (-3.5 dB at 15 kHz), so there the session-rate curve from
    // 1 to 16 kHz is refitted as one analog low-pass, 1/|H|^2 = 1 + A u^2 + B u^4 (weighted least squares,
    // u = f / 10 kHz; the one-pole folds into it), and matched up to Nyquist; a curve that is first order in
    // the audio band (B <= 0, 96 kHz sessions) or a corner too near Nyquist takes a matched one-pole,
    // 1 + A1 u^2, instead. 1x and 2x / 4x then agree within ~0.2 dB to 15 kHz at every session rate.
    void designRollOff() noexcept
    {
        constexpr auto twoPi = juce::MathConstants<double>::twoPi;
        const auto design = hostRate < 46000.0 ? 44100.0 : hostRate < 70000.0 ? 48000.0 : 96000.0;
        const bool blue = revisionIndex == 0;
        const auto r = design == 48000.0 ? RollOff { v.hfHz, v.hfQ, v.hf1Hz }
                     : design == 44100.0 ? (blue ? blue441 : black441) : (blue ? blue96 : black96);
        const auto at48 = [&] (double f)
        {
            const auto c = 1.0 - std::exp (-twoPi * r.onePoleHz / design), w = twoPi * f / design;
            const auto onePole = c / std::sqrt (1.0 - 2.0 * (1.0 - c) * std::cos (w) + (1.0 - c) * (1.0 - c));
            return std::pow (10.0, TptSvf::magnitudeDb (TptSvf::Mode::lowPass, design, r.hz, r.q, 0.0, f) / 20.0) * onePole;
        };
        double s22 = 0.0, s23 = 0.0, s24 = 0.0, s1y = 0.0, s2y = 0.0;
        for (int k = 0; k < 64; ++k)
        {
            const auto f = 1000.0 + 15000.0 * k / 63.0, t = at48 (f), y = 1.0 / (t * t) - 1.0;
            const auto x = (f * 1.0e-4) * (f * 1.0e-4), w2 = t * t * t * t; // weight t^2: error ~ dB
            s22 += w2 * x * x; s23 += w2 * x * x * x; s24 += w2 * x * x * x * x;
            s1y += w2 * x * y; s2y += w2 * x * x * y;
        }
        const auto det = s22 * s24 - s23 * s23;
        const auto A = (s1y * s24 - s23 * s2y) / det, B = (s22 * s2y - s23 * s1y) / det;
        const auto fcU = B > 0.0 ? std::pow (B, -0.25) : 0.0, invQ2 = A * fcU * fcU + 2.0;
        const bool atDesignRate = std::abs (sampleRate - design) <= 0.01 * design;
        const bool secondOrder = std::isfinite (fcU) && fcU > 0.0 && invQ2 > 0.0 && 1.0e4 * fcU <= 0.4 * sampleRate;
        hf1B1 = 0.0f;
        if (atDesignRate)
        {
            for (auto& f : hf) f.set (TptSvf::Mode::lowPass, sampleRate, r.hz, r.q);
            hf1B0 = (float) (1.0 - std::exp (-twoPi * r.onePoleHz / sampleRate));
            hf1P = 1.0f - hf1B0;
        }
        else if (secondOrder)
        {
            for (auto& f : hf) f.setMatched (TptSvf::Mode::lowPass, sampleRate, 1.0e4 * fcU, 1.0 / std::sqrt (invQ2));
            hf1B0 = 1.0f; hf1P = 0.0f;
        }
        else
        {
            for (auto& f : hf) f.set (TptSvf::Mode::bell, sampleRate, 1000.0, 0.7071, 0.0); // flat
            const auto A1 = s1y / s22;
            if (A1 > 0.0)
            {
                // Matched one-pole: impulse-invariant pole, zero set so |H| at Nyquist is the analog one's.
                const auto fc1 = 1.0e4 / std::sqrt (A1), p = std::exp (-twoPi * fc1 / sampleRate);
                const auto nyq = 1.0 / std::sqrt (1.0 + std::pow (0.5 * sampleRate / fc1, 2.0));
                hf1B0 = (float) (0.5 * ((1.0 - p) + (1.0 + p) * nyq));
                hf1B1 = (float) (0.5 * ((1.0 - p) - (1.0 + p) * nyq));
                hf1P = (float) p;
            }
            else { hf1B0 = 1.0f; hf1P = 0.0f; }
        }
    }

    float timeCoefficient (float seconds) const noexcept
    {
        return 1.0f - std::exp (-1.0f / juce::jmax (1.0e-6f, seconds * (float) sampleRate));
    }

    float softKnee (float overDb) const noexcept
    {
        const auto half = 0.5f * kneeDb;
        if (overDb <= -half) return 0.0f;
        if (overDb >= half)  return overDb;
        const auto t = overDb + half;
        return t * t / (2.0f * kneeDb);
    }

    // FET channel resistance needed for the requested reduction, softly floored at rdsOn.
    float gainFor (float cv) const noexcept
    {
        if (cv <= 0.0f) return 1.0f;
        const auto want = std::exp (-cv * 0.115129255f);
        const auto rNeed = want / juce::jmax (1.0f - want, 1.0e-6f);
        const auto soft = v.rdsOn * v.rdsSoft;
        const auto z = (rNeed - v.rdsOn) / soft;
        const auto rds = v.rdsOn + soft * (z > 20.0f ? z : std::log1p (std::exp (z)));
        return rds / (rds + 1.0f);
    }

    // Fitted to Waves CLA-76 (Tools/CompReference/README.md): compression curves per ratio, attack and
    // release per dial, output roll-off. Input 0 dB = CLA-76 Input -30.
    static constexpr Voicing blackVoicing { -20.358f, {{ 0.000f, 2.300f, 3.793f, 4.563f, -0.504f }}, {{ 0.7954f, 0.8659f, 0.9519f, 0.9373f, 0.9443f }}, {{ 0.831f, 3.146f, 1.559f, 0.914f, 0.611f }},
        0.01275f, 1.7740f, 0.003043f, 0.001687f, 3.0002f, 0.20334f, 0.3013f, 4.480f, 2.788f, 22742.0f, 0.4330f, 10000000.0f, 0.0447f, 0.0451f, 0.22f };
    static constexpr Voicing blueVoicing { -26.076f, {{ 0.000f, 2.880f, 4.614f, 6.343f, 1.627f }}, {{ 0.7705f, 0.8651f, 0.9309f, 0.9864f, 0.9670f }}, {{ 2.819f, 3.128f, 0.238f, 3.678f, 1.655f }},
        0.00497f, 4.6598f, 0.004277f, 0.000985f, 2.2623f, 0.11458f, 0.3323f, 4.794f, 3.390f, 20183.0f, 0.4000f, 29458.0f, 0.0525f, 0.0555f, 0.378f };

    double sampleRate = 48000.0, hostRate = 48000.0;
    Voicing v = blackVoicing;
    int revisionIndex = 1, lastRatio = -1;
    float lastAttackDial = -1.0f, lastReleaseDial = -1.0f;
    bool allButtons = false;
    float thresholdDb = -22.0f, slope = 0.75f, kneeDb = 10.0f, characterHp = 0.97f, dcBlock = 0.999f;
    float attackCoeff = 0.1f, attackTailCoeff = 0.1f, releaseCoeff = 0.01f, releaseTailCoeff = 0.001f, tailWeight = 0.35f;
    float envFast = 0.0f, envSlow = 0.0f, smoothed = 0.0f, envelopeSmooth = 0.05f, lastGain = 1.0f, outputRail = 1.5f;

    Transformer outputIronL, outputIronR;
    std::array<TptSvf, 2> hf;
    std::array<float, 2> hf1 {}, hf1x {};
    std::array<Character, 2> character {};
    static constexpr double peakHoldSec = 0.006, peakDecaySec = 0.002;
    std::array<HeldTruePeak, 2> envelope {};
    float hf1B0 = 1.0f, hf1B1 = 0.0f, hf1P = 0.0f; // output one-pole: y = b0 x + b1 x[-1] + p y[-1]
    SidechainHighPass scHpf;
    juce::SmoothedValue<float> inputGainSmoothed { 1.0f }, outputGainSmoothed { 1.0f };
};
