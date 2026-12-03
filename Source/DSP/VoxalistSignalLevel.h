#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include <complex>
#include <vector>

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

        double n0 = 1.0, n1 = 0.0, n2 = 0.0;
        switch (mode)
        {
            case Mode::lowPass:   n0 = 0.0; n1 = 0.0; n2 = 1.0; break;
            case Mode::highPass:  n0 = 1.0; n1 = -k;  n2 = -1.0; break;
            case Mode::bandPass:  n0 = 0.0; n1 = k;   n2 = 0.0; break; // unity 0 dB peak at centre
            case Mode::bell:      n0 = 1.0; n1 = k * (a * a - 1.0); n2 = 0.0; break;
            case Mode::lowShelf:  n0 = 1.0; n1 = k * (a - 1.0); n2 = a * a - 1.0; break;
            case Mode::highShelf: n0 = a * a; n1 = k * (1.0 - a) * a; n2 = 1.0 - a * a; break;
        }
        setSvf (g, k, n0, n1, n2);
    }

    // set() with the response matched to the analog prototype up to Nyquist instead of
    // bilinear-cramped near it (Vicanek, "Matched Second Order Digital Filters", 2016): poles
    // by impulse invariance, numerator fitted to the analog magnitude at DC, the corner and
    // halfway from the corner to Nyquist. A bell cut is the
    // inverse of the boost and a high-shelf boost the inverse of the cut, so the fitted
    // numerator is never the resonant side. Bell, high shelf and low-pass; other modes, and a
    // fit that fails (high-Q shelves near Nyquist), take set(). The SVF structure is kept.
    void setMatched (Mode mode, double sampleRate, double cutoffHz, double q, double gainDb = 0.0) noexcept
    {
        const bool fits = mode == Mode::bell || mode == Mode::highShelf || mode == Mode::lowPass;
        if (! fits || ! fitMatched (mode, sampleRate, cutoffHz, q, gainDb))
        {
            set (mode, sampleRate, cutoffHz, q, gainDb);
        }
    }

    // Any analog biquad (n2 s^2 + n1 s + n0) / (s^2 + k s + 1), s normalised to the corner, bilinear:
    // g = tan (pi fc / fs) prewarps at the corner, (fc / fr) tan (pi fr / fs) at another frequency fr
    // (EQ 73 builds its fitted sections this way).
    void setAnalog (double g, double k, double n2, double n1, double n0) noexcept
    {
        setSvf (g, k, n2, n1 - n2 * k, n0 - n2);
    }

    // Coefficients only (state untouched), so one design serves both channels.
    void copyCoefficients (const TptSvf& other) noexcept
    {
        a1 = other.a1; a2 = other.a2; a3 = other.a3;
        m0 = other.m0; m1 = other.m1; m2 = other.m2;
        warpG = other.warpG; damping = other.damping;
    }

    // Exact discrete-time magnitude (dB) of the current coefficients at probeHz.
    double responseDb (double sr, double probeHz) const noexcept
    {
        const auto w = juce::jlimit (1.0, sr * 0.495, probeHz);
        const std::complex<double> s (0.0, std::tan (juce::MathConstants<double>::pi * w / sr) / warpG);
        const auto h = m0 + (m1 * s + m2) / (s * s + damping * s + 1.0);
        return 20.0 * std::log10 (juce::jmax (1.0e-6, std::abs (h)));
    }

    // One section's response at probeHz: the EQ screens draw with it, and modules use it to
    // calibrate fixed voicing filters. matched = the setMatched() design.
    static double magnitudeDb (Mode mode, double sr, double cutoffHz, double q, double gainDb,
                               double probeHz, bool matched = false) noexcept
    {
        TptSvf f;
        if (matched) f.setMatched (mode, sr, cutoffHz, q, gainDb);
        else         f.set (mode, sr, cutoffHz, q, gainDb);
        return f.responseDb (sr, probeHz);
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
    void setSvf (double g, double k, double n0, double n1, double n2) noexcept
    {
        warpG = g;
        damping = k;
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        m0 = n0; m1 = n1; m2 = n2;
    }

    bool fitMatched (Mode mode, double sr, double cutoffHz, double q, double gainDb) noexcept
    {
        constexpr auto pi = juce::MathConstants<double>::pi;
        const auto fc = juce::jlimit (10.0, sr * 0.485, cutoffHz);
        auto a = std::pow (10.0, gainDb / 40.0);
        const bool invert = (mode == Mode::bell && a < 1.0) || (mode == Mode::highShelf && a > 1.0);
        if (invert) a = 1.0 / a;
        const auto kk = 1.0 / (juce::jmax (0.1, q) * (mode == Mode::bell ? a : 1.0));
        const auto c = mode == Mode::highShelf ? 1.0 / std::sqrt (a) : 1.0;

        // Analog |H|^2 in s = j (f / fc) c over s^2 + kk s + 1 (the prototypes set() warps).
        const auto analog = [&] (double f)
        {
            const std::complex<double> s (0.0, f / fc * c);
            const auto n = mode == Mode::bell      ? s * s + kk * a * a * s + 1.0
                         : mode == Mode::highShelf ? a * a * s * s + kk * a * s + 1.0
                                                   : std::complex<double> (1.0);
            return std::norm (n / (s * s + kk * s + 1.0));
        };

        // Impulse-invariant poles 1 + p1 z^-1 + p2 z^-2.
        const auto zeta = 0.5 * kk, w = 2.0 * pi * fc / (c * sr), e = std::exp (-zeta * w);
        const auto p1 = -2.0 * e * (zeta <= 1.0 ? std::cos (w * std::sqrt (1.0 - zeta * zeta))
                                                : std::cosh (w * std::sqrt (zeta * zeta - 1.0)));
        const auto p2 = e * e;

        // |H|^2 = (B0 f0 + B1 f1 + B2 f2) / (A0 f0 + A1 f1 + A2 f2), f1 = sin^2 (w / 2), f0 = 1 - f1, f2 = 4 f0 f1.
        const auto A0 = (1.0 + p1 + p2) * (1.0 + p1 + p2), A1 = (1.0 - p1 + p2) * (1.0 - p1 + p2), A2 = -4.0 * p2;
        struct Phi { double f0, f1, f2; };
        const auto phi = [&] (double f) { const auto s1 = std::pow (std::sin (pi * f / sr), 2.0); return Phi { 1.0 - s1, s1, 4.0 * (1.0 - s1) * s1 }; };
        const auto B0 = A0 * analog (0.0);
        // Target numerator power at f, less its DC term.
        const auto excess = [&] (double f, const Phi& p) { return analog (f) * (A0 * p.f0 + A1 * p.f1 + A2 * p.f2) - B0 * p.f0; };

        const auto pc = phi (fc);
        const auto fx = juce::jmin (0.5 * (fc + 0.5 * sr), 0.45 * sr);
        const auto px = phi (fx);
        const auto rc = excess (fc, pc), rx = excess (fx, px);
        const auto det = pc.f1 * px.f2 - pc.f2 * px.f1;
        const auto B1 = (rc * px.f2 - pc.f2 * rx) / det, B2 = (pc.f1 * rx - px.f1 * rc) / det;
        const auto W = 0.5 * (std::sqrt (B0) + std::sqrt (B1)), disc = W * W + B2;
        if (! (B1 >= 0.0 && disc >= 0.0)) return false;
        auto b0 = 0.5 * (W + std::sqrt (disc)); // minimum-phase root
        auto b1 = 0.5 * (std::sqrt (B0) - std::sqrt (B1));
        auto b2 = -B2 / (4.0 * b0);

        double d0 = 1.0, d1 = p1, d2 = p2;
        if (invert)
        {
            std::swap (b0, d0); std::swap (b1, d1); std::swap (b2, d2);
        }
        if (! (std::abs (d0) > 1.0e-300)) return false;
        b0 /= d0; b1 /= d0; b2 /= d0; d1 /= d0; d2 /= d0;

        // Biquad (b0 + b1 z^-1 + b2 z^-2) / (1 + d1 z^-1 + d2 z^-2) as an SVF: its denominator
        // is (1 + g k + g^2) + (2 g^2 - 2) z^-1 + (1 - g k + g^2) z^-2, normalised.
        const auto lo = 1.0 + d1 + d2, hi = 1.0 - d1 + d2; // 4 g^2 / D and 4 / D
        if (! (lo > 0.0 && hi > 0.0 && d2 < 1.0)) return false;
        const auto g2 = lo / hi, gg = std::sqrt (g2), gk = 2.0 * (1.0 - d2) / hi, D = 4.0 / hi;
        const auto n0 = D * (b0 - b1 + b2) * 0.25;
        const auto n2 = D * (b0 + b1 + b2) / (4.0 * g2) - n0;
        const auto n1 = (D * (b0 - b2) - 2.0 * gk * n0) / (2.0 * gg);
        if (! std::isfinite (n0 + n1 + n2)) return false;
        setSvf (gg, gk / gg, n0, n1, n2);
        return true;
    }

    double a1 = 1.0, a2 = 0.0, a3 = 0.0;
    double m0 = 1.0, m1 = 0.0, m2 = 0.0;
    double warpG = 1.0, damping = 1.0; // the SVF's g (warped corner) and k (damping)
    double ic1 = 0.0, ic2 = 0.0;
};

// |analytic signal|: two all-pass chains 90 degrees apart from ~15 Hz to ~20 kHz (Niemitalo's
// eight-coefficient pair); a sine's envelope comes out flat (< 0.1 dB ripple, 50 Hz - 20 kHz at
// 48 kHz) instead of rectified, so a detector built on it holds a steady gain on a steady tone.
struct AnalyticEnvelope
{
    static constexpr std::array<float, 4> ca { 0.6923878f, 0.9360654322959f, 0.9882295226860f, 0.9987488452737f };
    static constexpr std::array<float, 4> cb { 0.4021921162426f, 0.8561710882420f, 0.9722909545651f, 0.9952884791278f };
    std::array<std::array<float, 4>, 4> a {}, b {}; // per stage: x1, x2, y1, y2
    float aDelay = 0.0f;

    static float chain (float x, const std::array<float, 4>& c, std::array<std::array<float, 4>, 4>& st) noexcept
    {
        for (size_t k = 0; k < 4; ++k)
        {
            auto& z = st[k];
            const auto c2 = c[k] * c[k];
            const auto y = c2 * (x + z[3]) - z[1];
            z[1] = z[0]; z[0] = x; z[3] = z[2]; z[2] = y;
            x = y;
        }
        return x;
    }

    float process (float x) noexcept
    {
        const auto i = aDelay;          // the first chain runs one sample late
        aDelay = chain (x, ca, a);
        const auto q = chain (x, cb, b);
        return std::sqrt (i * i + q * q);
    }
};

// |x| at its inter-sample ("true") peak: the sample itself (undelayed, so onsets still read at once) and three
// points between the samples four back, from a 4x Kaiser-windowed-sinc interpolator (8 taps per phase, within
// 0.05 dB to 14 kHz at 48 kHz). A plain sample-peak detector reads a loud high tone up to ~1 dB low in a pattern
// that repeats with the sample grid, and a gain that follows it adds off-pitch tones; below a few kHz the two agree.
struct TruePeak
{
    static constexpr std::array<float, 8> quarter { -0.002910766f, 0.023160983f, -0.107585184f, 0.854727128f,
                                                     0.302364615f, -0.09164993f, 0.024895007f, -0.003001852f };
    static constexpr std::array<float, 8> half { -0.005211424f, 0.035961356f, -0.138565146f, 0.607815214f,
                                                  0.607815214f, -0.138565146f, 0.035961356f, -0.005211424f };
    std::array<float, 8> z {}; // the last 8 inputs, newest last

    float process (float x) noexcept
    {
        for (size_t i = 0; i < 7; ++i) z[i] = z[i + 1];
        z[7] = x;
        float a = 0.0f, b = 0.0f, c = 0.0f;
        for (size_t i = 0; i < 8; ++i)
        {
            a += quarter[i] * z[i];
            b += half[i] * z[i];
            c += quarter[7 - i] * z[i];
        }
        return juce::jmax (juce::jmax (std::abs (x), std::abs (a)), juce::jmax (std::abs (b), std::abs (c)));
    }
};

// Full-wave held true peak: TruePeak, held holdSamples (re-armed by any peak within 0.1 dB), then a fast decay.
// Waveforms of equal peak read the same (squares, pulses, either polarity), and a tone above 1 / (2 x hold)
// holds a steady reading (no twice-per-cycle ripple).
struct HeldTruePeak
{
    TruePeak peak;
    float env = 0.0f, decay = 0.99f;
    int holdSamples = 288, left = 0;

    void prepare (double sampleRate, double holdSec, double decaySec) noexcept
    {
        holdSamples = juce::jmax (0, (int) std::lround (holdSec * sampleRate));
        decay = (float) std::exp (-1.0 / (decaySec * sampleRate));
    }
    void reset() noexcept { peak = {}; env = 0.0f; left = 0; }

    float process (float x) noexcept
    {
        const auto a = peak.process (x);
        if (a >= env * 0.98855f) { env = juce::jmax (a, env); left = holdSamples; }
        else if (left > 0) --left;
        else env = juce::jmax (a, env * decay);
        return env;
    }
};

// Lookahead gain building blocks (Dynamix, Rebirth): the lowest value of the last len samples (monotonic queue), and a
// moving average of the last len samples (primed with its first input). Buffers are allocated once at construction
// (never while processing) and kept off the object, so slots holding several of them stay small.
struct SlidingMin
{
    static constexpr int maxLen = 2048, mask = maxLen - 1; // 4x at 192 kHz
    std::vector<float> val = std::vector<float> ((size_t) maxLen);
    std::vector<juce::uint32> at = std::vector<juce::uint32> ((size_t) maxLen);
    juce::uint32 n = 0, head = 0, tail = 0;
    int len = 1;

    void setLength (int samples) noexcept { len = juce::jlimit (1, maxLen, samples); reset(); }
    void reset() noexcept { n = head = tail = 0; }

    float process (float x) noexcept
    {
        while (tail != head && val[(tail - 1) & mask] >= x) --tail;
        val[tail & mask] = x; at[tail & mask] = n; ++tail;
        while (n - at[head & mask] >= (juce::uint32) len) ++head;
        ++n;
        return val[head & mask];
    }
};

struct MovingAverage
{
    static constexpr int maxLen = 1024;
    std::vector<float> buf = std::vector<float> ((size_t) maxLen);
    double sum = 0.0;
    int len = 0, pos = 0;
    bool primed = false;

    void setLength (int samples) noexcept { len = juce::jlimit (0, maxLen, samples); reset(); }
    void reset() noexcept { pos = 0; primed = false; }

    float process (float x) noexcept
    {
        if (len == 0) return x;
        if (! primed) { std::fill (buf.begin(), buf.begin() + len, x); sum = (double) x * len; primed = true; }
        sum += x - buf[(size_t) pos]; buf[(size_t) pos] = x;
        if (++pos == len) pos = 0;
        return (float) (sum / len);
    }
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
