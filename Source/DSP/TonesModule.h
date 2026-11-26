#pragma once
#include <JuceHeader.h>
#include <array>

// "Tones" -- ported unchanged from Threadline (Source/DSP/TonesModule.h). A linear
// EQ, so it needs no level calibration for vocals.
// Two compact EQ voicings. Smooth is our broad sweetening design; Focus
// adapts selected 550B frequencies and proportional-bandwidth behavior to
// the same continuous controls. It is not a component-level circuit model.
class TonesModule
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        for (auto& gain : tone)
        {
            gain.reset (sampleRate, 0.025);
        }
        volume.reset (sampleRate, 0.025);
        modelBlend.reset (sampleRate, 0.025);
        reset();
    }

    void setParameters (float low, float mid, float high, float presence, float volumeDb, int model = 0)
    {
        const std::array<float, 4> values { low, mid, high, presence };
        for (size_t i = 0; i < tone.size(); ++i)
        {
            tone[i].setTargetValue (juce::jlimit (-12.0f, 12.0f, values[i]));
        }
        volume.setTargetValue (juce::Decibels::decibelsToGain (
            juce::jlimit (-24.0f, 12.0f, volumeDb)));
        modelBlend.setTargetValue (model == 1 ? 1.0f : 0.0f);
    }

    void reset()
    {
        for (auto& bank : banks)
        {
            bank.states = {};
        }
        for (auto& gain : tone)
        {
            gain.setCurrentAndTargetValue (gain.getTargetValue());
        }
        volume.setCurrentAndTargetValue (volume.getTargetValue());
        modelBlend.setCurrentAndTargetValue (modelBlend.getTargetValue());
        coefficientCountdown = 0;
        coefficientsValid = false;
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        juce::ScopedNoDenormals noDenormals;
        const auto channels = juce::jmin (2, buffer.getNumChannels());
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            std::array<float, 4> db;
            for (size_t band = 0; band < tone.size(); ++band)
            {
                db[band] = tone[band].getNextValue();
            }
            // Persistent sample clock makes automation independent of host
            // block size. ArrayCoefficients and fixed states allocate nothing.
            if (--coefficientCountdown <= 0)
            {
                updateCoefficients (db);
                coefficientCountdown = 16;
            }
            const auto outputGain = volume.getNextValue();
            const auto blend = (double) modelBlend.getNextValue();
            for (int channel = 0; channel < channels; ++channel)
            {
                const auto input = static_cast<double> (buffer.getSample (channel, sample));
                // Keep both histories warm, including the inactive model:
                // rapid/reversed selection changes never reset an audible filter.
                const auto original = banks[0].process (input, channel);
                const auto api = banks[1].process (input, channel);
                const auto value = original + blend * (api - original);
                buffer.setSample (channel, sample, static_cast<float> (value * outputGain));
            }
        }
    }

private:
    struct Bank
    {
        double process (double value, int channel)
        {
            for (size_t band = 0; band < coefficients.size(); ++band)
            {
                auto& state = states[(size_t) channel][band];
                const auto& c = coefficients[band];
                const auto out = c[0] * value + state[0];
                state[0] = c[1] * value - c[4] * out + state[1];
                state[1] = c[2] * value - c[5] * out;
                value = out;
            }
            return value;
        }

        std::array<std::array<double, 6>, 4> coefficients {};
        std::array<std::array<std::array<double, 2>, 4>, 2> states {};
    };

    void updateCoefficients (const std::array<float, 4>& db)
    {
        if (coefficientsValid && db == lastDb)
        {
            return;
        }
        lastDb = db;
        coefficientsValid = true;
        using Design = juce::dsp::IIR::ArrayCoefficients<double>;
        const auto frequency = [this] (double hz) { return juce::jmin (hz, sampleRate * 0.4); };
        const auto gain = [&db] (size_t i) { return juce::Decibels::decibelsToGain ((double) db[i]); };
        auto& coefficients = banks[0].coefficients;
        coefficients[0] = Design::makeLowShelf (sampleRate, frequency (140.0), 0.70710678, gain (0));
        coefficients[1] = Design::makePeakFilter (sampleRate, frequency (750.0), 0.65, gain (1));
        coefficients[2] = Design::makeHighShelf (sampleRate, frequency (2200.0), 0.70710678, gain (2));
        coefficients[3] = Design::makePeakFilter (sampleRate, frequency (3800.0), 0.85, gain (3));
        // API's documented 550B choices include LF 100 Hz, LMF 700 Hz,
        // HMF 3 kHz and HF 10 kHz. We select shelves for the outer bands.
        // The 0.65..2.0 half-gain Q curve is our approximation of API's
        // documented narrowing at larger gain, not a measured hardware law.
        const auto apiQ = [&db] (size_t i) { return 0.65 + 1.35 * std::abs ((double) db[i]) / 12.0; };
        auto& api = banks[1].coefficients;
        api[0] = Design::makeLowShelf (sampleRate, frequency (100.0), 0.70710678, gain (0));
        api[1] = Design::makePeakFilter (sampleRate, frequency (700.0), apiQ (1), gain (1));
        api[2] = Design::makeHighShelf (sampleRate, frequency (10000.0), 0.70710678, gain (2));
        api[3] = Design::makePeakFilter (sampleRate, frequency (3000.0), apiQ (3), gain (3));
        for (auto& bank : banks)
        {
            for (auto& c : bank.coefficients)
            {
                const auto a0 = c[3];
                for (auto& value : c)
                {
                    value /= a0;
                }
            }
        }
    }

    double sampleRate = 48000.0;
    int coefficientCountdown = 0;
    bool coefficientsValid = false;
    std::array<float, 4> lastDb {};
    std::array<juce::SmoothedValue<float>, 4> tone;
    juce::SmoothedValue<float> volume { 1.0f };
    juce::SmoothedValue<float> modelBlend { 0.0f };
    std::array<Bank, 2> banks;
};
