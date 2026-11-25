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

// "Visual EQ" -- Interactive 6-section graphical parametric equalizer (HPF +
// 4 parametric bell/shelf bands + LPF) in the style of FabFilter Pro-Q 2 and
// Waves Renaissance Channel. Uses double-precision TPT SVF sections so rapid
// 2D node dragging across frequency, gain, and Q is unconditionally stable and
// free of biquad zipper transients.
class VisualEQModule
{
public:
    struct Parameters
    {
        float hpfHz = 75.0f;
        bool hpf24dB = true;

        float b1Freq = 110.0f, b1GainDb = 0.0f, b1Q = 0.75f;
        bool b1Shelf = true;

        float b2Freq = 320.0f, b2GainDb = 0.0f, b2Q = 1.40f;
        float b3Freq = 2800.0f, b3GainDb = 0.0f, b3Q = 1.20f;

        float b4Freq = 10000.0f, b4GainDb = 0.0f, b4Q = 0.75f;
        bool b4Shelf = true;

        float lpfHz = 20000.0f;
        bool lpf24dB = false;

        float outputDb = 0.0f;
    };

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        const double smoothSec = 0.015;

        hpfHz.reset (sampleRate, smoothSec);
        lpfHz.reset (sampleRate, smoothSec);
        for (int i = 0; i < 4; ++i)
        {
            bandFreq[(size_t) i].reset (sampleRate, smoothSec);
            bandGain[(size_t) i].reset (sampleRate, smoothSec);
            bandQ[(size_t) i].reset (sampleRate, smoothSec);
        }
        outputGain.reset (sampleRate, smoothSec);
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
        for (int i = 0; i < 4; ++i)
        {
            bandFreq[(size_t) i].setCurrentAndTargetValue (bandFreq[(size_t) i].getTargetValue());
            bandGain[(size_t) i].setCurrentAndTargetValue (bandGain[(size_t) i].getTargetValue());
            bandQ[(size_t) i].setCurrentAndTargetValue (bandQ[(size_t) i].getTargetValue());
        }
        outputGain.setCurrentAndTargetValue (outputGain.getTargetValue());
        coeffCountdown = 0;
        refreshFiltersFromCurrent();
    }

    void setParameters (const Parameters& p)
    {
        hpfHz.setTargetValue (juce::jlimit (20.0, 600.0, (double) p.hpfHz));
        hpf24 = p.hpf24dB;

        bandFreq[0].setTargetValue (juce::jlimit (20.0, 800.0, (double) p.b1Freq));
        bandGain[0].setTargetValue (juce::jlimit (-18.0, 18.0, (double) p.b1GainDb));
        bandQ[0].setTargetValue (juce::jlimit (0.25, 10.0, (double) p.b1Q));
        b1Shelf = p.b1Shelf;

        bandFreq[1].setTargetValue (juce::jlimit (50.0, 4000.0, (double) p.b2Freq));
        bandGain[1].setTargetValue (juce::jlimit (-18.0, 18.0, (double) p.b2GainDb));
        bandQ[1].setTargetValue (juce::jlimit (0.25, 12.0, (double) p.b2Q));

        bandFreq[2].setTargetValue (juce::jlimit (250.0, 12000.0, (double) p.b3Freq));
        bandGain[2].setTargetValue (juce::jlimit (-18.0, 18.0, (double) p.b3GainDb));
        bandQ[2].setTargetValue (juce::jlimit (0.25, 12.0, (double) p.b3Q));

        bandFreq[3].setTargetValue (juce::jlimit (1000.0, 20000.0, (double) p.b4Freq));
        bandGain[3].setTargetValue (juce::jlimit (-18.0, 18.0, (double) p.b4GainDb));
        bandQ[3].setTargetValue (juce::jlimit (0.25, 10.0, (double) p.b4Q));
        b4Shelf = p.b4Shelf;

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
            for (int b = 0; b < 4; ++b)
            {
                bandFreq[(size_t) b].getNextValue();
                bandGain[(size_t) b].getNextValue();
                bandQ[(size_t) b].getNextValue();
            }
            const auto outLin = outputGain.getNextValue();

            if (--coeffCountdown <= 0)
            {
                refreshFiltersFromCurrent();
                coeffCountdown = 16;
            }

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto& state = channels[(size_t) ch];
                auto y = (double) buffer.getSample (ch, i);

                if (hpfActive)
                {
                    y = state.hpfA.process (y);
                    if (hpf24)
                    {
                        y = state.hpfB.process (y);
                    }
                }

                for (int b = 0; b < 4; ++b)
                {
                    y = state.bands[(size_t) b].process (y);
                }

                if (lpfActive)
                {
                    y = state.lpfA.process (y);
                    if (lpf24)
                    {
                        y = state.lpfB.process (y);
                    }
                }

                y *= outLin;
                buffer.setSample (ch, i, (float) y);
            }
        }
    }

private:
    void refreshFiltersFromCurrent()
    {
        const auto curHpf = hpfHz.getCurrentValue();
        const auto curLpf = lpfHz.getCurrentValue();
        hpfActive = curHpf > 20.5;
        lpfActive = curLpf < 19900.0;

        // 4th-order Butterworth Q pair (0.541196, 1.306563) vs 2nd-order (0.707107).
        const double hpfQ1 = hpf24 ? 0.5411961 : 0.70710678;
        const double hpfQ2 = 1.3065630;
        const double lpfQ1 = lpf24 ? 0.5411961 : 0.70710678;
        const double lpfQ2 = 1.3065630;

        for (auto& ch : channels)
        {
            if (hpfActive)
            {
                ch.hpfA.set (TptSvf::Mode::highPass, sampleRate, curHpf, hpfQ1);
                if (hpf24)
                {
                    ch.hpfB.set (TptSvf::Mode::highPass, sampleRate, curHpf, hpfQ2);
                }
            }

            ch.bands[0].set (b1Shelf ? TptSvf::Mode::lowShelf : TptSvf::Mode::bell,
                             sampleRate, bandFreq[0].getCurrentValue(), bandQ[0].getCurrentValue(), bandGain[0].getCurrentValue());
            ch.bands[1].set (TptSvf::Mode::bell,
                             sampleRate, bandFreq[1].getCurrentValue(), bandQ[1].getCurrentValue(), bandGain[1].getCurrentValue());
            ch.bands[2].set (TptSvf::Mode::bell,
                             sampleRate, bandFreq[2].getCurrentValue(), bandQ[2].getCurrentValue(), bandGain[2].getCurrentValue());
            ch.bands[3].set (b4Shelf ? TptSvf::Mode::highShelf : TptSvf::Mode::bell,
                             sampleRate, bandFreq[3].getCurrentValue(), bandQ[3].getCurrentValue(), bandGain[3].getCurrentValue());

            if (lpfActive)
            {
                ch.lpfA.set (TptSvf::Mode::lowPass, sampleRate, curLpf, lpfQ1);
                if (lpf24)
                {
                    ch.lpfB.set (TptSvf::Mode::lowPass, sampleRate, curLpf, lpfQ2);
                }
            }
        }
    }

    struct ChannelState
    {
        TptSvf hpfA, hpfB, lpfA, lpfB;
        std::array<TptSvf, 4> bands;
    };

    std::array<ChannelState, 2> channels;
    juce::SmoothedValue<double> hpfHz { 75.0 }, lpfHz { 20000.0 }, outputGain { 1.0 };
    std::array<juce::SmoothedValue<double>, 4> bandFreq {{
        juce::SmoothedValue<double> (110.0),
        juce::SmoothedValue<double> (320.0),
        juce::SmoothedValue<double> (2800.0),
        juce::SmoothedValue<double> (10000.0)
    }};
    std::array<juce::SmoothedValue<double>, 4> bandGain {{
        juce::SmoothedValue<double> (0.0),
        juce::SmoothedValue<double> (0.0),
        juce::SmoothedValue<double> (0.0),
        juce::SmoothedValue<double> (0.0)
    }};
    std::array<juce::SmoothedValue<double>, 4> bandQ {{
        juce::SmoothedValue<double> (0.75),
        juce::SmoothedValue<double> (1.40),
        juce::SmoothedValue<double> (1.20),
        juce::SmoothedValue<double> (0.75)
    }};

    bool hpfActive = true, lpfActive = false;
    bool hpf24 = true, lpf24 = false;
    bool b1Shelf = true, b4Shelf = true;
    double sampleRate = 48000.0;
    int coeffCountdown = 0;
};
