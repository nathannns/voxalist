#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>
#include "VoxalistSignalLevel.h"
#include "VisualEQModule.h"

// "Dynamic EQ": three bells that only move when their own band gets loud, shaped and timed like
// FabFilter Pro-Q 4's automatic dynamic mode (fitted to its renders, Tools/DynEqReference):
//  * level = the band's peak: band-pass at the band's frequency and Q, its envelope (analytic) caught at once
//    and let go over ~0.65 ms + 2 cycles. Peak, not power: two tones or a voice's harmonics in the band read
//    their summed peak, as Pro-Q does (2-5 dB above a power reading);
//  * static law: a cut holds the band's peak at Threshold (a lift raises it 1 dB per dB over) until
//    Range runs out, through a quadratic knee whose half-width grows with Range and below Q 1.12;
//  * automatic timing, on the gain itself: attack ~1.8 ms + 0.3 cycles of the band; release depends
//    on the material: one ~74 ms stage after a short burst, two S-shaped ~0.33 s stages once the band
//    has been held down (that memory charges in ~40 ms of sustained reduction, forgets over ~5 s).
// Range 0 = the band is off and the module passes it untouched. Zero latency.
class DynamicEQModule
{
public:
    static constexpr int numBands = 3;
    struct Band { float freqHz = 1000.0f, q = 1.4f, thresholdDb = -30.0f, rangeDb = 0.0f; };

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        fastRelease = coeff (0.074);
        slowRelease = coeff (0.327);
        memoryCharge = coeff (0.042);
        memoryForget = coeff (4.87);
        tunedHz.fill (-1.0f);
        reset();
    }

    void reset()
    {
        for (auto& ch : channels)
            for (size_t b = 0; b < (size_t) numBands; ++b) { ch.detector[b].reset(); ch.bell[b].reset(); ch.envelope[b] = {}; }
        for (auto& d : det) d = Detector {};
        gainDb.fill (0.0f);
        for (auto& g : shownGainDb) g.store (0.0f, std::memory_order_relaxed);
        countdown = 0;
        for (auto& d : designed) d.fill (-1.0f);
        refreshFilters();
    }

    void setParameters (const std::array<Band, numBands>& newBands)
    {
        for (size_t b = 0; b < (size_t) numBands; ++b)
        {
            bands[b].freqHz = juce::jlimit (20.0f, 20000.0f, newBands[b].freqHz);
            bands[b].q = juce::jlimit (0.3f, 8.0f, newBands[b].q);
            bands[b].thresholdDb = juce::jlimit (-60.0f, 0.0f, newBands[b].thresholdDb);
            bands[b].rangeDb = juce::jlimit (-18.0f, 18.0f, newBands[b].rangeDb);
            const auto r = bands[b].rangeDb, q = bands[b].q;
            kneeHalfWidth[b] = 1.535f + 0.0233f * r * r + (q < 1.12f ? 4.0f * std::log (1.12f / q) : 0.0f);
            if (! juce::exactlyEqual (bands[b].freqHz, tunedHz[b]))
            {
                tunedHz[b] = bands[b].freqHz;
                levelCoeff[b] = coeff (0.648e-3 + 1.975 / bands[b].freqHz);
                attackCoeff[b] = coeff (1.759e-3 + 0.287 / bands[b].freqHz);
            }
        }
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const auto numChannels = juce::jmin (2, buffer.getNumChannels());
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            if (--countdown <= 0)
            {
                refreshFilters();
                countdown = 4;
            }

            for (size_t b = 0; b < (size_t) numBands; ++b)
            {
                if (std::abs (bands[b].rangeDb) < 0.01f && std::abs (gainDb[b]) < 1.0e-4f)
                {
                    gainDb[b] = 0.0f;
                    continue;
                }
                float peak = 0.0f;
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    auto& c = channels[(size_t) ch];
                    peak = juce::jmax (peak, c.envelope[b].process ((float) c.detector[b].process ((double) buffer.getSample (ch, i))));
                }
                auto& d = det[b];
                d.peak = peak > d.peak ? peak : d.peak + (peak - d.peak) * levelCoeff[b];
                const auto level = 20.0f * std::log10 (d.peak + 1.0e-10f); // the band's peak, dB

                // |gain| smoothed in dB: a = attack / first release stage, b = second release stage
                // (instant after short bursts, slow and S-shaped once the memory has charged).
                const auto target = staticReduction (level - bands[b].thresholdDb, b);
                if (target > d.a) d.a += (target - d.a) * attackCoeff[b];
                else              d.a += (target - d.a) * (fastRelease + d.memory * (slowRelease - fastRelease));
                if (d.a > d.b)    d.b = d.a;
                else              d.b += (d.a - d.b) * (1.0f + d.memory * (slowRelease - 1.0f));
                if (d.a > 0.5f && target > d.a - 1.0f)
                    d.memory += (1.0f - d.memory) * memoryCharge;
                else if (target < d.a - 1.0f)
                    d.memory -= d.memory * memoryForget;

                const auto amount = d.b;
                gainDb[b] = std::copysign (amount, bands[b].rangeDb);
            }

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto y = (double) buffer.getSample (ch, i);
                for (size_t b = 0; b < (size_t) numBands; ++b)
                    if (std::abs (bands[b].rangeDb) >= 0.01f || gainDb[b] != 0.0f) // keep an active band's state warm
                        y = channels[(size_t) ch].bell[b].process (y);
                buffer.setSample (ch, i, (float) y);
            }
        }

        for (size_t b = 0; b < (size_t) numBands; ++b)
            shownGainDb[b].store (gainDb[b], std::memory_order_relaxed);
    }

    // Live gain of each band (dB) for the card's screen and meter.
    float getBandGainDb (int b) const noexcept { return shownGainDb[(size_t) juce::jlimit (0, numBands - 1, b)].load (std::memory_order_relaxed); }

    float getGainReductionDb() const noexcept
    {
        float most = 0.0f;
        for (int b = 0; b < numBands; ++b) most = juce::jmax (most, std::abs (getBandGainDb (b)));
        return most;
    }

private:
    // |gain| (dB) for a peak `over` dB above Threshold: the over itself (cut: peak held at Threshold;
    // lift: +1 dB per dB) through a quadratic knee of half-width h, limited to Range.
    float staticReduction (float over, size_t b) const noexcept
    {
        const auto h = kneeHalfWidth[b];
        const auto g = over <= -h ? 0.0f : over >= h ? over : (over + h) * (over + h) / (4.0f * h);
        return juce::jmin (g, std::abs (bands[b].rangeDb));
    }

    float coeff (double seconds) const noexcept { return (float) (1.0 - std::exp (-1.0 / (seconds * sampleRate))); }

    // Redesigns a band only when its settings or live gain moved; the bell is matched to its
    // analog shape up to Nyquist, one design shared by both channels.
    void refreshFilters()
    {
        for (size_t b = 0; b < (size_t) numBands; ++b)
        {
            const std::array<float, 3> key { bands[b].freqHz, bands[b].q, gainDb[b] };
            const bool retune = ! (juce::exactlyEqual (key[0], designed[b][0]) && juce::exactlyEqual (key[1], designed[b][1]));
            // The live gain ripples with the detector; steps under 0.02 dB are not worth a redesign
            // (exact 0 still lands exactly, so Range 0 stays a true bypass).
            const auto step = std::abs (key[2] - designed[b][2]);
            if (! retune && (step < 0.02f && ! (juce::exactlyEqual (key[2], 0.0f) && step > 0.0f)))
                continue;
            designed[b] = key;
            auto& first = channels[0];
            if (retune)
                first.detector[b].set (TptSvf::Mode::bandPass, sampleRate, bands[b].freqHz, bands[b].q);
            first.bell[b].setMatched (TptSvf::Mode::bell, sampleRate, bands[b].freqHz, CurveEq::designQ (false, bands[b].q), gainDb[b]);
            for (size_t c = 1; c < channels.size(); ++c)
            {
                if (retune) channels[c].detector[b].copyCoefficients (first.detector[b]);
                channels[c].bell[b].copyCoefficients (first.bell[b]);
            }
        }
    }

    struct Channel { std::array<TptSvf, numBands> detector, bell; std::array<AnalyticEnvelope, numBands> envelope {}; };
    std::array<Channel, 2> channels;
    std::array<Band, numBands> bands {};
    struct Detector { float peak = 0.0f, a = 0.0f, b = 0.0f, memory = 0.0f; };
    std::array<Detector, numBands> det {};
    std::array<float, numBands> gainDb {}, kneeHalfWidth {}, levelCoeff {}, attackCoeff {}, tunedHz {};
    std::array<std::array<float, 3>, numBands> designed {};
    std::array<std::atomic<float>, numBands> shownGainDb {};
    double sampleRate = 48000.0;
    float fastRelease = 0.0f, slowRelease = 0.0f, memoryCharge = 0.0f, memoryForget = 0.0f;
    int countdown = 0;
};
