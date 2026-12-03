#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>
#include "VoxalistSignalLevel.h"

// Lock-free, zero-allocation ring FIFO capturing mono-summed pre-EQ and post-EQ
// audio frames for the FabFilter Pro-Q 2 / Renaissance-style real-time FFT
// spectrum analyzer on the UI thread.
class PrePostSpectrumFifo
{
public:
    static constexpr int bufferSize = 4096;
    static constexpr int fftOrder = 11;
    static constexpr int fftSize = 1 << fftOrder; // 2048

    void clear() noexcept
    {
        preRing.fill (0.0f);
        postRing.fill (0.0f);
        writePos.store (0, std::memory_order_relaxed);
    }

    void pushSample (float preSample, float postSample) noexcept
    {
        auto idx = writePos.load (std::memory_order_relaxed);
        preRing[(size_t) idx] = preSample;
        postRing[(size_t) idx] = postSample;
        idx = (idx + 1) & (bufferSize - 1);
        writePos.store (idx, std::memory_order_release);
    }

    void copyLatestWindow (std::array<float, fftSize>& preOut, std::array<float, fftSize>& postOut) const noexcept
    {
        const auto head = writePos.load (std::memory_order_acquire);
        int readIdx = (head - fftSize + bufferSize) & (bufferSize - 1);
        for (int i = 0; i < fftSize; ++i)
        {
            preOut[(size_t) i] = preRing[(size_t) readIdx];
            postOut[(size_t) i] = postRing[(size_t) readIdx];
            readIdx = (readIdx + 1) & (bufferSize - 1);
        }
    }

private:
    std::array<float, bufferSize> preRing {};
    std::array<float, bufferSize> postRing {};
    std::atomic<int> writePos { 0 };
};

// EQ nodes as drawn, low to high: 0 = low cut, 1..5 = bands, 6 = high cut.
// Band 1 can switch to a low shelf and band 5 to a high shelf; bands 2-4 are bells.
// The DSP, the parameter layout and both EQ screens all read this one table.
namespace CurveEq
{
    constexpr int numBands = 5, numNodes = numBands + 2, lowCut = 0, highCut = numBands + 1;

    inline constexpr std::array<const char*, numNodes> freqIds { "veqHpf", "veqB1F", "veqB2F", "veqB3F", "veqB4F", "veqB5F", "veqLpf" };
    inline constexpr std::array<const char*, numNodes> gainIds { "", "veqB1G", "veqB2G", "veqB3G", "veqB4G", "veqB5G", "" };
    inline constexpr std::array<const char*, numNodes> qIds    { "", "veqB1Q", "veqB2Q", "veqB3Q", "veqB4Q", "veqB5Q", "" };
    inline constexpr std::array<const char*, numNodes> labels  { "L", "1", "2", "3", "4", "5", "R" };
    inline constexpr std::array<juce::uint32, numNodes> colours { 0xff9fb0c7, 0xfff07868, 0xfff0be5b, 0xff5cd69a,
                                                                   0xff5ec4f5, 0xffb48cf0, 0xff9fb0c7 };

    struct BandSpec { float minHz, maxHz, skew, defaultHz, defaultQ; bool shelf; };
    inline constexpr std::array<BandSpec, numBands> bands {{
        {   20.0f,   800.0f, 0.42f,   110.0f, 1.00f, true  },
        {   50.0f,  4000.0f, 0.40f,   320.0f, 2.00f, false },
        {  100.0f,  8000.0f, 0.42f,  1000.0f, 1.70f, false },
        {  250.0f, 12000.0f, 0.42f,  2800.0f, 1.70f, false },
        { 1000.0f, 20000.0f, 0.48f, 10000.0f, 1.00f, true  }
    }};

    constexpr bool isBand (int node) noexcept { return node >= 1 && node <= numBands; }

    // Band b (0-based) as a filter mode; shelf = that band's shelf switch.
    inline TptSvf::Mode modeFor (int b, bool shelf) noexcept
    {
        if (! shelf) return TptSvf::Mode::bell;
        return b == 0 ? TptSvf::Mode::lowShelf : TptSvf::Mode::highShelf;
    }

    inline const char* shelfIdFor (int b) noexcept
    {
        return b == 0 ? "veqB1Shelf" : (b == numBands - 1 ? "veqB5Shelf" : nullptr);
    }

    // Knob Q (FabFilter Pro-Q 2's scale) -> the Q TptSvf designs with. Measured on Pro-Q 2's
    // Natural Phase impulse responses (Tools/EqReference): its bell, shelves and 12/24 dB cuts
    // are exactly TptSvf's prototypes (0.000 dB rms); only the Q scale differs. Bell: Q / sqrt 2.
    // Shelf: Pro-Q's 0.025..40 maps geometrically onto 0.125..4, 1 -> 0.707.
    inline double designQ (bool shelf, double knobQ) noexcept
    {
        constexpr double invSqrt2 = 0.70710678118654752;
        if (! shelf) return knobQ * invSqrt2;
        static const double shelfExp = 2.5 * std::log (2.0) / std::log (40.0);
        return std::pow (knobQ, shelfExp) * invSqrt2;
    }
}

// "EQ" -- graphical parametric equalizer (HPF + 5 parametric bands + LPF). Shapes and the Q
// knob follow FabFilter Pro-Q 2 (see CurveEq::designQ). Uses
// double-precision TPT SVF sections so rapid 2D node dragging across frequency,
// gain, and Q is unconditionally stable and free of biquad zipper transients.
class VisualEQModule
{
public:
    struct Parameters
    {
        float hpfHz = 75.0f;
        bool hpf24dB = true;

        std::array<float, CurveEq::numBands> freq { 110.0f, 320.0f, 1000.0f, 2800.0f, 10000.0f };
        std::array<float, CurveEq::numBands> gainDb {};
        std::array<float, CurveEq::numBands> q { 1.00f, 2.00f, 1.70f, 1.70f, 1.00f }; // knob (Pro-Q 2) scale
        std::array<bool, CurveEq::numBands> shelf { true, false, false, false, true };

        float lpfHz = 20000.0f;
        bool lpf24dB = false;

        float outputDb = 0.0f;
    };

    VisualEQModule()
    {
        for (size_t b = 0; b < CurveEq::bands.size(); ++b)
        {
            bandFreq[b].setCurrentAndTargetValue (CurveEq::bands[b].defaultHz);
            bandQ[b].setCurrentAndTargetValue (CurveEq::bands[b].defaultQ);
        }
    }

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        const double smoothSec = 0.015;

        hpfHz.reset (sampleRate, smoothSec);
        lpfHz.reset (sampleRate, smoothSec);
        for (size_t i = 0; i < CurveEq::bands.size(); ++i)
        {
            bandFreq[i].reset (sampleRate, smoothSec);
            bandGain[i].reset (sampleRate, smoothSec);
            bandQ[i].reset (sampleRate, smoothSec);
        }
        outputGain.reset (sampleRate, smoothSec);
        hpfMix.reset (sampleRate, 0.010);
        lpfMix.reset (sampleRate, 0.010);
        soloMix.reset (sampleRate, 0.010);
        reset();
    }

    void reset()
    {
        for (auto& ch : channels)
        {
            ch.hpfA.reset();
            ch.hpfB.reset();
            ch.lpfA.reset();
            ch.lpfB.reset();
            for (auto& b : ch.bands)
            {
                b.reset();
            }
        }
        hpfHz.setCurrentAndTargetValue (hpfHz.getTargetValue());
        lpfHz.setCurrentAndTargetValue (lpfHz.getTargetValue());
        for (size_t i = 0; i < CurveEq::bands.size(); ++i)
        {
            bandFreq[i].setCurrentAndTargetValue (bandFreq[i].getTargetValue());
            bandGain[i].setCurrentAndTargetValue (bandGain[i].getTargetValue());
            bandQ[i].setCurrentAndTargetValue (bandQ[i].getTargetValue());
        }
        outputGain.setCurrentAndTargetValue (outputGain.getTargetValue());
        coeffCountdown = 0;
        designedKey.fill (-1.0);
        refreshFiltersFromCurrent();
        hpfMix.setCurrentAndTargetValue (hpfMix.getTargetValue());
        lpfMix.setCurrentAndTargetValue (lpfMix.getTargetValue());
        soloNode = soloTarget;
        soloMix.setCurrentAndTargetValue (soloNode >= 0 ? 1.0 : 0.0);
        for (auto& ch : channels) ch.solo.reset();
        refreshSoloFilter();
    }

    // Band solo (the headphone button): -1 = off, else a node (0 = low cut, 1..5 = bands,
    // 6 = high cut). Plays that node's region of the EQ's input: a bell its band-pass at
    // its frequency and Q, a shelf its shelf side, a cut what it removes. Changes fade
    // out, switch, and fade back in over 10 ms.
    void setSoloNode (int node) noexcept { soloTarget = juce::jlimit (-1, CurveEq::highCut, node); }

    void setParameters (const Parameters& p)
    {
        hpfHz.setTargetValue (juce::jlimit (20.0, 600.0, (double) p.hpfHz));
        hpf24 = p.hpf24dB;

        for (size_t b = 0; b < CurveEq::bands.size(); ++b)
        {
            const auto& spec = CurveEq::bands[b];
            bandFreq[b].setTargetValue (juce::jlimit ((double) spec.minHz, (double) spec.maxHz, (double) p.freq[b]));
            bandGain[b].setTargetValue (juce::jlimit (-18.0, 18.0, (double) p.gainDb[b]));
            shelf[b] = spec.shelf && p.shelf[b];
            bandQ[b].setTargetValue (juce::jlimit (spec.shelf ? 0.1 : 0.3, shelf[b] ? 40.0 : 18.0, (double) p.q[b]));
        }

        lpfHz.setTargetValue (juce::jlimit (1500.0, 20000.0, (double) p.lpfHz));
        lpf24 = p.lpf24dB;

        outputGain.setTargetValue ((double) juce::Decibels::decibelsToGain (juce::jlimit (-18.0f, 18.0f, p.outputDb)));
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const auto numChannels = juce::jmin (2, buffer.getNumChannels());

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            hpfHz.getNextValue();
            lpfHz.getNextValue();
            for (size_t b = 0; b < CurveEq::bands.size(); ++b)
            {
                bandFreq[b].getNextValue();
                bandGain[b].getNextValue();
                bandQ[b].getNextValue();
            }
            const auto outLin = outputGain.getNextValue();
            const auto hpfAmount = hpfMix.getNextValue();
            const auto lpfAmount = lpfMix.getNextValue();

            if (soloNode != soloTarget)
            {
                soloMix.setTargetValue (0.0);
                if (! soloMix.isSmoothing())
                {
                    soloNode = soloTarget;
                    for (auto& ch : channels) ch.solo.reset();
                    refreshSoloFilter();
                }
            }
            else
            {
                soloMix.setTargetValue (soloNode >= 0 ? 1.0 : 0.0);
            }
            const auto soloAmount = soloMix.getNextValue();

            if (--coeffCountdown <= 0)
            {
                refreshFiltersFromCurrent();
                coeffCountdown = 16;
            }

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto& state = channels[(size_t) ch];
                const auto x = (double) buffer.getSample (ch, i);
                auto y = x;

                // HPF/LPF always run (warm state) and crossfade in and out at their
                // OFF ends, so leaving 20 Hz / 20 kHz never switches a filter in mid-wave.
                {
                    const auto hp = state.hpfA.process (y);
                    const auto hp2 = state.hpfB.process (hp);
                    y += ((hpf24 ? hp2 : hp) - y) * hpfAmount;
                }

                for (auto& band : state.bands)
                {
                    y = band.process (y);
                }

                {
                    const auto lp = state.lpfA.process (y);
                    const auto lp2 = state.lpfB.process (lp);
                    y += ((lpf24 ? lp2 : lp) - y) * lpfAmount;
                }

                y *= outLin;
                if (soloNode >= 0 || soloAmount > 0.0)
                    y += (state.solo.process (x) - y) * soloAmount;
                buffer.setSample (ch, i, (float) y);
            }
        }
    }

private:
    void refreshFiltersFromCurrent()
    {
        const auto curHpf = hpfHz.getCurrentValue();
        const auto curLpf = lpfHz.getCurrentValue();
        hpfMix.setTargetValue (curHpf > 20.5 ? 1.0 : 0.0);
        lpfMix.setTargetValue (curLpf < 19900.0 ? 1.0 : 0.0);

        // 4th-order Butterworth Q pair (0.541196, 1.306563) vs 2nd-order (0.707107).
        const double hpfQ1 = hpf24 ? 0.5411961 : 0.70710678;
        const double hpfQ2 = 1.3065630;
        const double lpfQ1 = lpf24 ? 0.5411961 : 0.70710678;
        const double lpfQ2 = 1.3065630;

        // Designs only change while a value moves; static settings cost nothing here.
        std::array<double, 4 * CurveEq::numBands + 5> key { curHpf, curLpf, hpf24 ? 1.0 : 0.0, lpf24 ? 1.0 : 0.0, (double) soloNode };
        for (size_t b = 0; b < CurveEq::bands.size(); ++b)
        {
            key[5 + 4 * b] = bandFreq[b].getCurrentValue();
            key[6 + 4 * b] = bandQ[b].getCurrentValue();
            key[7 + 4 * b] = bandGain[b].getCurrentValue();
            key[8 + 4 * b] = shelf[b] ? 1.0 : 0.0;
        }
        if (key == designedKey)
            return;
        designedKey = key;

        // One design per filter for both channels. Bands and the low-pass are matched to their
        // analog shapes up to Nyquist (no cramping at 1x); the high-pass sits far below it.
        auto& first = channels[0];
        first.hpfA.set (TptSvf::Mode::highPass, sampleRate, curHpf, hpfQ1);
        first.hpfB.set (TptSvf::Mode::highPass, sampleRate, curHpf, hpfQ2);
        for (size_t b = 0; b < CurveEq::bands.size(); ++b)
        {
            first.bands[b].setMatched (CurveEq::modeFor ((int) b, shelf[b]), sampleRate, bandFreq[b].getCurrentValue(),
                                       CurveEq::designQ (shelf[b], bandQ[b].getCurrentValue()), bandGain[b].getCurrentValue());
        }
        first.lpfA.setMatched (TptSvf::Mode::lowPass, sampleRate, curLpf, lpfQ1);
        first.lpfB.setMatched (TptSvf::Mode::lowPass, sampleRate, curLpf, lpfQ2);

        for (size_t c = 1; c < channels.size(); ++c)
        {
            auto& ch = channels[c];
            ch.hpfA.copyCoefficients (first.hpfA);
            ch.hpfB.copyCoefficients (first.hpfB);
            for (size_t b = 0; b < CurveEq::bands.size(); ++b)
                ch.bands[b].copyCoefficients (first.bands[b]);
            ch.lpfA.copyCoefficients (first.lpfA);
            ch.lpfB.copyCoefficients (first.lpfB);
        }
        refreshSoloFilter();
    }

    void refreshSoloFilter()
    {
        if (soloNode < 0) return;
        auto mode = TptSvf::Mode::bandPass;
        double hz = 0.0, q = 0.70710678;
        if (soloNode == CurveEq::lowCut)       { mode = TptSvf::Mode::lowPass;  hz = hpfHz.getCurrentValue(); }
        else if (soloNode == CurveEq::highCut) { mode = TptSvf::Mode::highPass; hz = lpfHz.getCurrentValue(); }
        else
        {
            const auto b = (size_t) (soloNode - 1);
            hz = bandFreq[b].getCurrentValue();
            if (shelf[b]) mode = b == 0 ? TptSvf::Mode::lowPass : TptSvf::Mode::highPass;
            else          q = CurveEq::designQ (false, bandQ[b].getCurrentValue());
        }
        for (auto& ch : channels)
            ch.solo.set (mode, sampleRate, hz, q);
    }

    struct ChannelState
    {
        TptSvf hpfA, hpfB, lpfA, lpfB, solo;
        std::array<TptSvf, CurveEq::numBands> bands;
    };

    std::array<ChannelState, 2> channels;
    juce::SmoothedValue<double> hpfHz { 75.0 }, lpfHz { 20000.0 }, outputGain { 1.0 };
    std::array<juce::SmoothedValue<double>, CurveEq::numBands> bandFreq, bandGain, bandQ;
    std::array<bool, CurveEq::numBands> shelf { true, false, false, false, true };

    juce::SmoothedValue<double> hpfMix { 1.0 }, lpfMix { 0.0 }, soloMix { 0.0 };
    std::array<double, 4 * CurveEq::numBands + 5> designedKey {};
    int soloNode = -1, soloTarget = -1;
    bool hpf24 = true, lpf24 = false;
    double sampleRate = 48000.0;
    int coeffCountdown = 0;
};
