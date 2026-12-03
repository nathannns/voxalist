#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "De-Esser": FabFilter Pro-DS behaviour, fitted black-box to its renders (Tools/CompReference, ds_fit).
//  * detection band: High-Pass / Low-Pass, 4th-order Butterworth each (24 dB/oct: Pro-DS starts cutting ~1 octave
//    under its High-Pass), peak-ish level (fast charge,
//    short hold) read from the band's analytic envelope (no ripple, so a loud "s" can't wobble the cut), stereo linked;
//  * Single Vocal: the cut is scaled down by a logistic in (vowel level - band level), both held ~15-25 ms
//    (the vowel = everything under ~1.5 kHz, read by level not voicing: Pro-DS masks noise there too), so an "s"
//    under a loud vowel (or a bright vowel) is left alone; Allround: the band level alone;
//  * reduction = Range x a ramp in dB from just under Threshold up to a fixed top level (higher Thresholds
//    ramp steeper), soft corners;
//  * the cut is planned like Pro-DS's: the deepest cut of the last 10 ms of detection is held, box-averaged (linear
//    gain) over boxFrac x 10 ms and lightly smoothed. With Lookahead the detector runs 10 ms ahead of the audio, so an
//    abrupt "s" is ~90 % cut as it starts, a gradual one is met half-way and the cut holds to its end; without it the
//    same cut arrives 10 ms later (Pro-DS measured both ways);
//  * Wide: the whole signal ducks; Shelf (Pro-DS's split band): a dynamic high shelf below the High-Pass frequency;
//    Bell (like Waves Renaissance DeEsser's): a dynamic bell, Q 0.75, at the High-Pass frequency.
// Lookahead = the slot's fixed 10 ms (the detector gets the undelayed input).
class DeEsserModule
{
public:
    struct Voicing
    {
        float detAttackSec, detReleaseSec;          // level-domain charge / hold on the rectified band
        float floorBelowThrDb, topDb, cornerDb;     // ramp from Threshold - floorBelowThrDb to topDb (detector dBFS)
        float vowelHz, maskCentreDb, maskWidthDb, maskReleaseSec; // Single Vocal: cut x (1 - logistic ((vowel - band - centre) / width)),
                                                                  // both detectors held maskReleaseSec
        float boxFrac, attackSec, releaseSec;       // the plan's box = boxFrac x 10 ms, then a one-pole on the cut (dB)
        float shelfRatio, shelfQ;                   // Shelf: high shelf at shelfRatio x High-Pass
        float bellQ;                                // Bell: Renaissance DeEsser's (0.67-0.79 measured, deeper = wider)
        float bandWidthDb;                          // a wider band reads lower: - this x log2 (width in octaves)
    };

    static constexpr Voicing proDsVoicing { 0.0000363f, 0.000006f, 4.9756f, -5.3857f, 0.0040f, 1383.4f, -9.0566f, 0.4709f, 0.0065f,
                                            0.7816f, 0.002883f, 0.000011f, 0.34635f, 0.48842f, 0.75f, 5.364f }; // ds_fit 4th-order band, 11-29 // ds_fit planner, 11-29 // attack 11 ms by hand (Pro-DS onset), ds_fit "s"-weighted 11-29

    // The plan's buffers are reserved here for 10 ms at 4x 192 kHz: prepare() also runs on the audio thread
    // (oversampling switches) and must not allocate.
    DeEsserModule()
    {
        planMin.reserve (maxPlan); planBox.reserve (maxPlan); planAt.reserve (maxPlan);
    }

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        rangeSmoothed.reset (sampleRate, 0.02);
        lookaheadLength = juce::jlimit (1, (int) maxPlan - 1, (int) std::lround (0.010 * sampleRate));
        planMin.assign ((size_t) lookaheadLength + 1, 1.0f);
        planAt.assign ((size_t) lookaheadLength + 1, 0);
        planBox.assign ((size_t) lookaheadLength + 1, 1.0f);
        listenBlend.reset (sampleRate, 0.015);
        setVoicing (v);
        reset();
    }

    void reset()
    {
        for (auto& ch : channels) ch.reset();
        sibEnv = lowEnv = maskSibEnv = 0.0f;
        gainReductionDb = 0.0f;
        splitGrDb = -1.0f;
        planHead = planTail = planN = 0; planPos = 0; planSum = 0.0; planPrimed = false;
        rangeSmoothed.setCurrentAndTargetValue (rangeSmoothed.getTargetValue());
        listenBlend.setCurrentAndTargetValue (listenBlend.getTargetValue());
    }

    // The fit (Tools/CompReference) drives this directly.
    void setVoicing (const Voicing& nv) noexcept
    {
        v = nv;
        detAttack = coeff (v.detAttackSec);
        detRelease = coeff (v.detReleaseSec);
        maskRelease = coeff (v.maskReleaseSec);
        attack = coeff (v.attackSec);
        release = coeff (v.releaseSec);
        planBoxLength = juce::jlimit (1, lookaheadLength, (int) std::lround (v.boxFrac * (float) lookaheadLength));
        planPrimed = false;
        designedHp = designedLp = -1.0f;
        for (auto& ch : channels) ch.vowel.set (TptSvf::Mode::lowPass, sampleRate, v.vowelHz, 0.7071);
    }

    enum class Shape { wide, shelf, bell };

    // Pro-DS controls: Threshold (dB), Range (dB), Single Vocal / Allround, Wide / Shelf / Bell, detection High-Pass and
    // Low-Pass (Hz), Listen (the detection band).
    void setParameters (float thresholdDbIn, float rangeDbIn, bool singleVocalIn, Shape bandIn, float highPassHz, float lowPassHz, bool listenIn)
    {
        thresholdDb = juce::jlimit (-60.0f, 0.0f, thresholdDbIn);
        rangeSmoothed.setTargetValue (juce::jlimit (0.0f, 24.0f, rangeDbIn));
        singleVocal = singleVocalIn;
        if (bandIn != band) splitGrDb = -1.0f;   // redesign the split filter for the new shape
        band = bandIn;
        listenBlend.setTargetValue (listenIn ? 1.0f : 0.0f);
        const auto hp = juce::jlimit (2000.0f, 20000.0f, highPassHz), lp = juce::jlimit (2000.0f, 20000.0f, lowPassHz);
        if (! juce::exactlyEqual (hp, designedHp) || ! juce::exactlyEqual (lp, designedLp))
        {
            designedHp = hp; designedLp = lp;
            const auto nyq = 0.49 * sampleRate;
            for (auto& ch : channels)
                for (auto* bank : { &ch.detect, &ch.listen })
                    for (size_t k = 0; k < butterworthQ.size(); ++k)
                    {
                        bank->hp[k].set (TptSvf::Mode::highPass, sampleRate, juce::jmin ((double) hp, nyq), butterworthQ[k]);
                        bank->lp[k].setMatched (TptSvf::Mode::lowPass, sampleRate, juce::jmin ((double) lp, nyq), butterworthQ[k], 0.0);
                    }
            splitGrDb = -1.0f;
            widthOffsetDb = -v.bandWidthDb * std::log2 (juce::jmax (0.1f, std::log2 (juce::jmax (lp, hp * 1.07f) / hp)));
        }
    }

    float getGainReductionDb() const noexcept { return gainReductionDb; }

    // detector: the undelayed input (2 channels from detectorOffset) while Lookahead is on (the slot delays the
    // audio 10 ms), else nullptr and the audio itself is analysed.
    void process (juce::AudioBuffer<float>& buffer, const float* const* detector = nullptr, int detectorOffset = 0)
    {
        const auto numChannels = juce::jmin (2, buffer.getNumChannels());
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto range = rangeSmoothed.getNextValue();
            const auto listen = (double) listenBlend.getNextValue();

            float sibPeak = 0.0f, lowPeak = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto& c = channels[(size_t) ch];
                const auto d = (double) (detector != nullptr ? detector[ch][detectorOffset + i] : buffer.getSample (ch, i));
                sibPeak = juce::jmax (sibPeak, c.bandEnv.process ((float) c.detect.process (d)));
                lowPeak = juce::jmax (lowPeak, (float) std::abs (c.vowel.process (d)));
            }
            sibEnv += (sibPeak > sibEnv ? detAttack : detRelease) * (sibPeak - sibEnv);
            maskSibEnv += (sibPeak > maskSibEnv ? detAttack : maskRelease) * (sibPeak - maskSibEnv);
            lowEnv += (lowPeak > lowEnv ? detAttack : maskRelease) * (lowPeak - lowEnv);

            const auto level = juce::Decibels::gainToDecibels (sibEnv, -140.0f) + widthOffsetDb;
            const auto bottom = thresholdDb - v.floorBelowThrDb;
            auto target = range * ramp ((level - bottom) / juce::jmax (1.0f, v.topDb - bottom), v.cornerDb / juce::jmax (1.0f, v.topDb - bottom));
            if (singleVocal && target > 0.0f)
            {
                const auto x = (juce::Decibels::gainToDecibels (lowEnv, -140.0f) - juce::Decibels::gainToDecibels (maskSibEnv, -140.0f)
                                - v.maskCentreDb) / v.maskWidthDb;
                target *= 1.0f / (1.0f + std::exp (juce::jlimit (-30.0f, 30.0f, x)));
            }
            const auto planned = -juce::Decibels::gainToDecibels (plan (juce::Decibels::decibelsToGain (-target)), -60.0f);
            gainReductionDb += (planned > gainReductionDb ? attack : release) * (planned - gainReductionDb);

            if (band != Shape::wide && (i & 3) == 0 && std::abs (gainReductionDb - splitGrDb) > 0.02f)
            {
                splitGrDb = gainReductionDb;
                if (band == Shape::bell)
                    channels[0].split.setMatched (TptSvf::Mode::bell, sampleRate, juce::jmin (0.45 * sampleRate, (double) designedHp), v.bellQ, -gainReductionDb);
                else
                    channels[0].split.set (TptSvf::Mode::highShelf, sampleRate, juce::jmin (0.45 * sampleRate, (double) (v.shelfRatio * designedHp)), v.shelfQ, -gainReductionDb);
                channels[1].split.copyCoefficients (channels[0].split);
            }
            const auto wideGain = (double) juce::Decibels::decibelsToGain (-gainReductionDb);

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto& c = channels[(size_t) ch];
                const auto x = (double) buffer.getSample (ch, i);
                const auto splitOut = c.split.process (x);           // kept warm in every mode
                const auto wet = band != Shape::wide ? splitOut : x * wideGain;
                const auto band = c.listen.process (x);
                buffer.setSample (ch, i, (float) (wet + listen * (band - wet)));
            }
        }
    }

private:
    // 0..1 with quadratic corners of half-width c at both ends.
    static float ramp (float t, float c) noexcept
    {
        if (c <= 1.0e-4f) return juce::jlimit (0.0f, 1.0f, t);
        if (t <= -c) return 0.0f;
        if (t < c) return (t + c) * (t + c) / (4.0f * c);
        if (t <= 1.0f - c) return t;
        if (t < 1.0f + c) { const auto u = 1.0f + c - t; return 1.0f - u * u / (4.0f * c); }
        return 1.0f;
    }

    float coeff (double seconds) const noexcept { return seconds <= 1.0e-6 ? 1.0f : (float) (1.0 - std::exp (-1.0 / (seconds * sampleRate))); }

    // Lookahead plan on the linear gain g wanted now for the audio 10 ms later: the lowest g of the last 10 ms
    // (sliding minimum, monotonic queue), then a box average over planBoxLength samples.
    float plan (float g) noexcept
    {
        const auto size = (juce::uint32) planMin.size();
        if (! planPrimed)
        {
            std::fill (planBox.begin(), planBox.end(), g);
            planSum = (double) g * planBoxLength; planPos = 0; planHead = planTail = 0; planPrimed = true;
        }
        while (planTail != planHead && planMin[(planTail - 1) % size] >= g) --planTail;
        planMin[planTail % size] = g; planAt[planTail % size] = planN; ++planTail;
        while (planN - planAt[planHead % size] >= (juce::uint32) lookaheadLength) ++planHead;
        ++planN;
        const auto lowest = planMin[planHead % size];
        planSum += lowest - planBox[(size_t) planPos]; planBox[(size_t) planPos] = lowest;
        if (++planPos >= planBoxLength) planPos = 0;
        return (float) (planSum / planBoxLength);
    }

    static constexpr std::array<double, 2> butterworthQ { 0.5411961001, 1.3065629649 }; // 4th order

    struct Band
    {
        std::array<TptSvf, 2> hp, lp;
        void reset() noexcept { for (auto& f : hp) f.reset(); for (auto& f : lp) f.reset(); }
        double process (double x) noexcept { for (auto& f : hp) x = f.process (x); for (auto& f : lp) x = f.process (x); return x; }
    };

    struct Channel
    {
        Band detect, listen;
        TptSvf vowel, split;   // split: the Shelf / Bell filter
        AnalyticEnvelope bandEnv; // ripple-free on the high band, so the cut never wobbles with the waveform
        void reset() noexcept { detect.reset(); listen.reset(); vowel.reset(); split.reset(); bandEnv = {}; }
    };

    std::array<Channel, 2> channels;
    Voicing v = proDsVoicing;
    juce::SmoothedValue<float> rangeSmoothed { 6.0f }, listenBlend { 0.0f };
    double sampleRate = 48000.0;
    bool singleVocal = true;
    float thresholdDb = -36.0f, designedHp = -1.0f, designedLp = -1.0f, splitGrDb = -1.0f;
    Shape band = Shape::wide;
    float detAttack = 1.0f, detRelease = 0.01f, maskRelease = 0.001f, attack = 0.1f, release = 0.01f, widthOffsetDb = 0.0f;
    static constexpr size_t maxPlan = 7681; // 10 ms at 768 kHz, + 1
    std::vector<float> planMin, planBox;
    std::vector<juce::uint32> planAt;
    juce::uint32 planHead = 0, planTail = 0, planN = 0;
    int lookaheadLength = 480, planBoxLength = 480, planPos = 0;
    double planSum = 0.0;
    bool planPrimed = false;
    float sibEnv = 0.0f, lowEnv = 0.0f, maskSibEnv = 0.0f, gainReductionDb = 0.0f;
};
