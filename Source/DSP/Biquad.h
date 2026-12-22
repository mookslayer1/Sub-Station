#pragma once

#include <cmath>
#include <algorithm>

namespace sjam
{
    constexpr int maxChannels = 2;
    constexpr double pi = 3.14159265358979323846;

    struct BiquadCoeffs
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    };

    enum class Shape { lowPass, highPass, bell, lowShelf, highShelf, bandPass };

    /** RBJ "Audio EQ Cookbook" biquads. bandPass is the constant 0 dB peak gain variant. */
    inline BiquadCoeffs makeBiquad (Shape shape, double fs, double freq, double q, double gainDb = 0.0)
    {
        freq = std::clamp (freq, 5.0, fs * 0.49);
        q    = std::max (q, 0.025);

        const double A     = std::pow (10.0, gainDb / 40.0);
        const double w0    = 2.0 * pi * freq / fs;
        const double cw    = std::cos (w0);
        const double sw    = std::sin (w0);
        const double alpha = sw / (2.0 * q);

        double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;

        switch (shape)
        {
            case Shape::lowPass:
                b0 = (1.0 - cw) * 0.5; b1 = 1.0 - cw; b2 = b0;
                a0 = 1.0 + alpha; a1 = -2.0 * cw; a2 = 1.0 - alpha;
                break;

            case Shape::highPass:
                b0 = (1.0 + cw) * 0.5; b1 = -(1.0 + cw); b2 = b0;
                a0 = 1.0 + alpha; a1 = -2.0 * cw; a2 = 1.0 - alpha;
                break;

            case Shape::bandPass:
                b0 = alpha; b1 = 0.0; b2 = -alpha;
                a0 = 1.0 + alpha; a1 = -2.0 * cw; a2 = 1.0 - alpha;
                break;

            case Shape::bell:
                b0 = 1.0 + alpha * A; b1 = -2.0 * cw; b2 = 1.0 - alpha * A;
                a0 = 1.0 + alpha / A; a1 = -2.0 * cw; a2 = 1.0 - alpha / A;
                break;

            case Shape::lowShelf:
            {
                const double s = 2.0 * std::sqrt (A) * alpha;
                b0 =        A * ((A + 1) - (A - 1) * cw + s);
                b1 =  2.0 * A * ((A - 1) - (A + 1) * cw);
                b2 =        A * ((A + 1) - (A - 1) * cw - s);
                a0 =             (A + 1) + (A - 1) * cw + s;
                a1 = -2.0 *     ((A - 1) + (A + 1) * cw);
                a2 =             (A + 1) + (A - 1) * cw - s;
                break;
            }

            case Shape::highShelf:
            {
                const double s = 2.0 * std::sqrt (A) * alpha;
                b0 =        A * ((A + 1) + (A - 1) * cw + s);
                b1 = -2.0 * A * ((A - 1) + (A + 1) * cw);
                b2 =        A * ((A + 1) + (A - 1) * cw - s);
                a0 =             (A + 1) - (A - 1) * cw + s;
                a1 =  2.0 *     ((A - 1) - (A + 1) * cw);
                a2 =             (A + 1) - (A - 1) * cw - s;
                break;
            }
        }

        return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
    }

    /** Transposed direct form II biquad with double-precision state
        (needed for very tight Qs down at 30-40 Hz). */
    class Biquad
    {
    public:
        void setCoeffs (const BiquadCoeffs& newCoeffs) noexcept { c = newCoeffs; }
        void reset() noexcept
        {
            for (int ch = 0; ch < maxChannels; ++ch)
                z1[ch] = z2[ch] = 0.0;
        }

        inline float process (int ch, float in) noexcept
        {
            const double x = in;
            const double y = c.b0 * x + z1[ch];
            z1[ch] = c.b1 * x - c.a1 * y + z2[ch];
            z2[ch] = c.b2 * x - c.a2 * y;
            return (float) y;
        }

    private:
        BiquadCoeffs c;
        double z1[maxChannels] {}, z2[maxChannels] {};
    };

    /** First-order (6 dB/oct) low or high pass, as a biquad with b2 = a2 = 0. */
    inline BiquadCoeffs makeFirstOrder (bool highPass, double fs, double freq)
    {
        freq = std::clamp (freq, 5.0, fs * 0.49);
        const double k = std::tan (3.14159265358979323846 * freq / fs);
        const double a1 = (k - 1.0) / (k + 1.0);
        if (highPass) { const double b0 = 1.0 / (k + 1.0); return { b0, -b0, 0.0, a1, 0.0 }; }
        const double b0 = k / (k + 1.0);
        return { b0, b0, 0.0, a1, 0.0 };
    }

    /** The sections of a Butterworth high / low pass of order 1-12 (6 dB/oct per order).
        Second-order sections with the Butterworth Qs, plus a first-order one if the order is odd.
        Butterworth stays -3 dB at the cutoff whatever the slope. Used by the audio and the graph. */
    inline int butterworthSections (BiquadCoeffs* out, int order, double fs, double freq, bool highPass)
    {
        order = std::clamp (order, 1, 12);
        const auto shape = highPass ? Shape::highPass : Shape::lowPass;
        int n = 0;
        for (int k = 0; k < order / 2; ++k)
            out[n++] = makeBiquad (shape, fs, freq, 1.0 / (2.0 * std::sin ((2.0 * k + 1.0) * 3.14159265358979323846 / (2.0 * order))));
        if (order % 2) out[n++] = makeFirstOrder (highPass, fs, freq);
        return n;
    }

    /** High or low pass, 6 to 72 dB/oct (Butterworth, order 1-12). */
    class PassFilter
    {
    public:
        void set (double fs, double freq, bool highPass, int order) noexcept
        {
            order = std::clamp (order, 1, 12);
            if (order != lastOrder) { reset(); lastOrder = order; }   // new sections start clean
            BiquadCoeffs c[7];
            sections = butterworthSections (c, order, fs, freq, highPass);
            for (int k = 0; k < sections; ++k) s[k].setCoeffs (c[k]);
        }

        void reset() noexcept { for (auto& b : s) b.reset(); }

        inline float process (int ch, float x) noexcept
        {
            for (int k = 0; k < sections; ++k) x = s[k].process (ch, x);
            return x;
        }

    private:
        Biquad s[7];
        int sections = 2, lastOrder = 4;
    };

    /** One-pole DC blocker. */
    class DcBlocker
    {
    public:
        void prepare (double fs) noexcept { r = std::exp (-2.0 * pi * 5.0 / fs); reset(); }
        void reset() noexcept { for (int ch = 0; ch < maxChannels; ++ch) xm[ch] = ym[ch] = 0.0; }
        inline float process (int ch, float x) noexcept
        {
            const double y = x - xm[ch] + r * ym[ch];
            xm[ch] = x; ym[ch] = y;
            return (float) y;
        }
    private:
        double r = 0.9995, xm[maxChannels] {}, ym[maxChannels] {};
    };

    inline float dbToGain (float db) noexcept { return std::pow (10.0f, db * 0.05f); }
    inline float gainToDb (float g)  noexcept { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }

    /** Coefficient for a one-pole smoother reaching ~63% in `seconds`. */
    inline float timeCoeff (double seconds, double fs) noexcept
    {
        return (float) (1.0 - std::exp (-1.0 / (std::max (seconds, 1.0e-6) * fs)));
    }

    // ------------------------------------------------------------------ musical notes
    inline double snapToNote (double freq) noexcept
    {
        const double midi = std::round (69.0 + 12.0 * std::log2 (freq / 440.0));
        return 440.0 * std::pow (2.0, (midi - 69.0) / 12.0);
    }

    /** e.g. 41.2 -> "E1", 49.0 -> "G1". Writes into a caller-provided buffer of >= 8 chars. */
    inline void noteName (double freq, char* out) noexcept
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int midi   = (int) std::lround (69.0 + 12.0 * std::log2 (freq / 440.0));
        const int octave = midi / 12 - 1;
        const char* n    = names[((midi % 12) + 12) % 12];
        int i = 0;
        while (*n) out[i++] = *n++;
        if (octave < 0) out[i++] = '-';
        out[i++] = (char) ('0' + std::abs (octave) % 10);
        out[i] = 0;
    }
}
