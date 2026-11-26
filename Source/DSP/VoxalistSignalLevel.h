#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include <complex>

// Studio vocal/line calibration contract for Voxalist. Unlike Threadline's
// Focusrite Hi-Z guitar contract (+12.25 dBu = 0 dBFS), studio vocal chains
// calibrate 0 VU (+4 dBu = 1.228 V RMS = 1.736 V peak) to -18 dBFS, putting
// converter clip (0 dBFS) at +22 dBu (9.75 V RMS = 13.79 V peak).
namespace VoxalistSignalLevel
{
    inline constexpr float nominalRmsLinear = 0.12589254f; // -18 dBFS RMS = 0 VU = +4 dBu
    inline constexpr float voltsPerDigitalUnit = 13.79f;   // +22 dBu peak at 0 dBFS
    inline constexpr float digitalUnitsPerVolt = 1.0f / voltsPerDigitalUnit;

    inline constexpr float fromVolts (float volts) noexcept
    {
        return volts * digitalUnitsPerVolt;
    }

    // Digital peak of a sine at the given dBu (0 dBu = 0.7746 V RMS = 1.0954 V peak).
    inline float sinePeakForDbu (float dBu) noexcept
    {
        return fromVolts (1.0954451f * std::pow (10.0f, dBu / 20.0f));
    }

    // Solid-state line-driver rail y = x / (1 + |x/r|^8)^(1/8): linear to
    // < 0.005% THD until 6 dB below its 1% point. A sine reaches exactly 1% THD
    // at 0.8407 r (solved numerically), so a datasheet "maximum output level"
    // (quoted at 1% THD) maps to r = sinePeakForDbu (maxDbu) / 0.8407.
    inline float railForMaxOutputDbu (float maxDbu) noexcept
    {
        return sinePeakForDbu (maxDbu) / 0.8407f;
    }

    inline float lineDriverRail (float x, float rail) noexcept
    {
        const auto u = x / rail;
        const auto u2 = u * u;
        const auto u4 = u2 * u2;
        return x / std::sqrt (std::sqrt (std::sqrt (1.0f + u4 * u4)));
    }

    // Stable evaluation of log(cosh(x)) = |x| + log1p(exp(-2|x|)) - ln(2)
    // for first-order antiderivative antialiasing (Parker et al., DAFx-16).
    inline double logCoshStable (double x) noexcept
    {
        const auto ax = std::abs (x);
        return ax + std::log1p (std::exp (-2.0 * ax)) - 0.6931471805599453;
    }
}

// Topology-preserving-transform (TPT) 2nd-order state-variable filter (Zavalishin,
// "The Art of VA Filter Design"). Guaranteed stable under rapid frequency and
// gain modulation, used by DeEsserModule (LR4 crossover + dynamic bell) and
// ToneShaperModule.
class TptSvf
{
public:
    enum class Mode { lowPass, highPass, bandPass, bell, lowShelf, highShelf };

    void reset() noexcept
    {
        ic1 = 0.0;
        ic2 = 0.0;
    }

    void set (Mode mode, double sampleRate, double cutoffHz, double q, double gainDb = 0.0) noexcept
    {
        const auto clampedHz = juce::jlimit (10.0, sampleRate * 0.485, cutoffHz);
        const auto clampedQ = juce::jmax (0.1, q);
        const auto a = std::pow (10.0, gainDb / 40.0);

        auto g = std::tan (juce::MathConstants<double>::pi * clampedHz / sampleRate);
        if (mode == Mode::lowShelf)
        {
            g /= std::sqrt (a);
        }
        else if (mode == Mode::highShelf)
        {
            g *= std::sqrt (a);
        }

        auto k = 1.0 / clampedQ;
        if (mode == Mode::bell)
        {
            k /= a;
        }

        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;

        switch (mode)
        {
            case Mode::lowPass:
                m0 = 0.0; m1 = 0.0; m2 = 1.0;
                break;
            case Mode::highPass:
                m0 = 1.0; m1 = -k; m2 = -1.0;
                break;
            case Mode::bandPass:
                m0 = 0.0; m1 = k; m2 = 0.0; // unity 0 dB peak at centre
                break;
            case Mode::bell:
                m0 = 1.0; m1 = k * (a * a - 1.0); m2 = 0.0;
                break;
            case Mode::lowShelf:
                m0 = 1.0; m1 = k * (a - 1.0); m2 = a * a - 1.0;
                break;
            case Mode::highShelf:
                m0 = a * a; m1 = k * (1.0 - a) * a; m2 = 1.0 - a * a;
                break;
        }
    }

    // Exact discrete-time magnitude response (in dB) of one section at probeHz: the
    // EQ screens draw with it, and modules use it to calibrate fixed voicing filters.
    static double magnitudeDb (Mode mode, double sr, double cutoffHz,
                                  double q, double gainDb, double probeHz) noexcept
    {
        const auto fc = juce::jlimit (10.0, sr * 0.485, cutoffHz);
        const auto qq = juce::jmax (0.1, q);
        const auto a = std::pow (10.0, gainDb / 40.0);

        auto g = std::tan (juce::MathConstants<double>::pi * fc / sr);
        if (mode == Mode::lowShelf)
        {
            g /= std::sqrt (a);
        }
        else if (mode == Mode::highShelf)
        {
            g *= std::sqrt (a);
        }

        auto k = 1.0 / qq;
        if (mode == Mode::bell)
        {
            k /= a;
        }

        double m0 = 1.0, m1 = 0.0, m2 = 0.0;
        switch (mode)
        {
            case Mode::lowPass:   m0 = 0.0; m1 = 0.0; m2 = 1.0; break;
            case Mode::highPass:  m0 = 1.0; m1 = -k;  m2 = -1.0; break;
            case Mode::bandPass:  m0 = 0.0; m1 = k;   m2 = 0.0; break;
            case Mode::bell:      m0 = 1.0; m1 = k * (a * a - 1.0); m2 = 0.0; break;
            case Mode::lowShelf:  m0 = 1.0; m1 = k * (a - 1.0); m2 = a * a - 1.0; break;
            case Mode::highShelf: m0 = a * a; m1 = k * (1.0 - a) * a; m2 = 1.0 - a * a; break;
        }

        // Normalized TPT transfer function in s_hat = j * tan(pi * f / sr) / g:
        const auto w = juce::jlimit (1.0, sr * 0.495, probeHz);
        const auto sNorm = std::tan (juce::MathConstants<double>::pi * w / sr) / g;
        const std::complex<double> s (0.0, sNorm);
        const auto denom = s * s + k * s + 1.0;
        const auto hLp = 1.0 / denom;
        const auto hBp = s / denom;
        const auto hOut = m0 + m1 * hBp + m2 * hLp;
        const auto mag = std::abs (hOut);
        return 20.0 * std::log10 (juce::jmax (1.0e-6, mag));
    }

    double process (double v0) noexcept
    {
        const auto v3 = v0 - ic2;
        const auto v1 = a1 * ic1 + a2 * v3;
        const auto v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return m0 * v0 + m1 * v1 + m2 * v2;
    }

private:
    double a1 = 1.0, a2 = 0.0, a3 = 0.0;
    double m0 = 1.0, m1 = 0.0, m2 = 0.0;
    double ic1 = 0.0, ic2 = 0.0;
};

// 12 dB/oct Butterworth high-pass on a compressor's detector tap only, never the audio path,
// so plosives and proximity-effect lows stop pumping the whole vocal. <= 20 Hz = Off. The
// filters always run so switching it on never starts from stale state.
class SidechainHighPass
{
public:
    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        lastHz = -1.0f;
        setCutoff (cutoffHz);
        reset();
    }

    void reset() noexcept
    {
        for (auto& f : filters)
        {
            f.reset();
        }
    }

    void setCutoff (float hz) noexcept
    {
        cutoffHz = hz;
        if (std::abs (hz - lastHz) < 0.01f)
        {
            return;
        }
        lastHz = hz;
        enabled = hz > 20.5f;
        for (auto& f : filters)
        {
            f.set (TptSvf::Mode::highPass, sampleRate, (double) juce::jmax (20.0f, hz), 0.70710678);
        }
    }

    float process (int channel, float x) noexcept
    {
        const auto y = (float) filters[(size_t) channel].process ((double) x);
        return enabled ? y : x;
    }

private:
    std::array<TptSvf, 2> filters;
    double sampleRate = 48000.0;
    float cutoffHz = 20.0f, lastHz = -1.0f;
    bool enabled = false;
};
