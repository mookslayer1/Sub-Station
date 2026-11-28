#pragma once

#include "Biquad.h"

namespace sjam
{
    /** Soft-knee static gain computer. Returns gain reduction in dB (>= 0). */
    inline float gainComputer (float levelDb, float thresholdDb, float ratio, float kneeDb) noexcept
    {
        const float over = levelDb - thresholdDb;
        const float slope = 1.0f - 1.0f / ratio;

        if (2.0f * over <= -kneeDb)  return 0.0f;
        if (2.0f * over >=  kneeDb)  return over * slope;

        const float t = over + kneeDb * 0.5f;
        return slope * t * t / (2.0f * kneeDb);
    }

    // ======================================================================
    /** Opto-style levelling amp, after the LA-2A:
        - fixed ~10 ms attack
        - two-stage, program-dependent release: the first half of the gain reduction
          recovers in ~60 ms, the rest takes 0.5 - 3 s depending on how long the
          cell has been working (the "memory" of a real T4 cell)
        - Compress (~3:1, very soft knee) or Limit (~10:1). */
    class OptoComp
    {
    public:
        void prepare (double sampleRate) noexcept
        {
            fs = sampleRate;
            detCoef  = timeCoeff (0.005, fs);
            atkCoef  = timeCoeff (0.010, fs);
            fastRel  = timeCoeff (0.060, fs);
            memUp    = timeCoeff (2.0, fs);
            memDown  = timeCoeff (5.0, fs);
            reset();
        }

        void reset() noexcept { env = 0.0f; gr = 0.0f; grHold = 0.0f; memory = 0.0f; }

        /** peakReduction 0..100, like the big knob on the hardware. */
        void set (float peakReduction, bool limitMode) noexcept
        {
            threshold = -peakReduction * 0.45f;   // 0 -> 0 dBFS, 100 -> -45 dBFS
            ratio     = limitMode ? 10.0f : 3.0f;
            knee      = limitMode ? 6.0f : 12.0f;
        }

        /** Feed the detector sample (max |x| across channels); returns linear gain. */
        inline float process (float detector) noexcept
        {
            env += detCoef * (detector * detector - env);
            const float levelDb = 10.0f * std::log10 (env + 1.0e-12f) + 3.0f;   // RMS -> sine-peak-ish
            const float target  = gainComputer (levelDb, threshold, ratio, knee);

            if (target > gr)
            {
                gr += atkCoef * (target - gr);
                grHold = std::max (grHold, gr);
            }
            else
            {
                const bool firstStage = gr > grHold * 0.5f;
                const float slowRel = timeCoeff (0.5 + 2.5 * memory, fs);
                gr += (firstStage ? fastRel : slowRel) * (target - gr);
                if (! firstStage) grHold = gr * 2.0f;
            }

            memory += (gr > 2.0f ? memUp * (1.0f - memory) : -memDown * memory);
            return dbToGain (-gr);
        }

        float getReductionDb() const noexcept { return gr; }

    private:
        double fs = 48000.0;
        float detCoef = 0, atkCoef = 0, fastRel = 0, memUp = 0, memDown = 0;
        float env = 0, gr = 0, grHold = 0, memory = 0;
        float threshold = -12.0f, ratio = 3.0f, knee = 12.0f;
    };

    // ======================================================================
    /** FET-style peak compressor, after the 1176:
        - Input drives the signal into a fixed threshold (level-compensated here so
          turning it up adds compression, not just volume)
        - Attack 1..7 = 800 us .. 20 us, Release 1..7 = 1.1 s .. 50 ms (7 is fastest, as on the unit)
        - Ratios 4, 8, 12, 20 and "All" (all-buttons-in: ~30:1 with GR overshoot and grit). */
    class FetComp
    {
    public:
        enum Ratio { r4 = 0, r8, r12, r20, all };

        void prepare (double sampleRate) noexcept { fs = sampleRate; reset(); }
        void reset() noexcept { gr = 0.0f; }

        void set (float inputDb, float attackKnob, float releaseKnob, int ratioIndex) noexcept
        {
            inputGain = dbToGain (inputDb);
            const float a = std::clamp ((attackKnob - 1.0f) / 6.0f, 0.0f, 1.0f);
            const float r = std::clamp ((releaseKnob - 1.0f) / 6.0f, 0.0f, 1.0f);
            atkCoef = timeCoeff (800.0e-6 * std::pow (20.0 / 800.0, a), fs);
            relCoef = timeCoeff (1.1 * std::pow (0.05 / 1.1, r), fs);
            allButtons = ratioIndex == all;

            static const float ratios[] = { 4.0f, 8.0f, 12.0f, 20.0f, 30.0f };
            ratio = ratios[std::clamp (ratioIndex, 0, 4)];
            threshold = allButtons ? -21.0f : -18.0f;
            knee = ratioIndex == r4 ? 6.0f : 3.0f;
        }

        inline float process (float detector) noexcept
        {
            const float levelDb = gainToDb (detector * inputGain);
            float target = gainComputer (levelDb, threshold, ratio, knee);
            if (allButtons) target *= 1.2f;

            gr += (target > gr ? atkCoef : relCoef) * (target - gr);
            return dbToGain (-gr);
        }

        /** Gentle FET colour, only really audible in all-buttons mode. */
        inline float colour (float x) const noexcept
        {
            if (! allButtons) return x;
            constexpr float k = 1.6f;
            return std::tanh (k * x) / k + 0.03f * x * x;
        }

        float getReductionDb() const noexcept { return gr; }
        bool isAllButtons() const noexcept { return allButtons; }

    private:
        double fs = 48000.0;
        float inputGain = 1.0f, atkCoef = 0, relCoef = 0, gr = 0;
        float ratio = 4.0f, threshold = -18.0f, knee = 6.0f;
        bool allButtons = false;
    };

    // ======================================================================
    /** Tight bell that can be static or dynamic. In dynamic mode the set gain is only
        reached once the band (measured by a matching band-pass) is 6 dB over threshold. */
    class DynamicBell
    {
    public:
        void prepare (double sampleRate) noexcept
        {
            fs = sampleRate;
            envAtk = timeCoeff (0.005, fs);
            envRel = timeCoeff (0.080, fs);
            reset();
        }

        void reset() noexcept { filter.reset(); detector.reset(); env = 0.0f; currentGainDb = 0.0f; }

        /** Call once per sub-block (every ~32 samples). */
        void update (double freq, double q, float gainDb, bool dynamic, float thresholdDb) noexcept
        {
            float effective = gainDb;

            if (dynamic)
            {
                detector.setCoeffs (makeBiquad (Shape::bandPass, fs, freq, q));
                const float over = gainToDb (env) - thresholdDb;
                effective = gainDb * std::clamp (over / 6.0f, 0.0f, 1.0f);
            }

            isDynamic = dynamic;
            currentGainDb = effective;
            filter.setCoeffs (makeBiquad (Shape::bell, fs, freq, q, effective));
        }

        inline float process (int ch, float x) noexcept
        {
            if (isDynamic)
            {
                const float d = std::abs (detector.process (ch, x));
                env += (d > env ? envAtk : envRel) * (d - env);
            }

            return filter.process (ch, x);
        }

        float getAppliedGainDb() const noexcept { return currentGainDb; }

    private:
        double fs = 48000.0;
        Biquad filter, detector;
        float env = 0.0f, envAtk = 0, envRel = 0, currentGainDb = 0.0f;
        bool isDynamic = false;
    };

    // ======================================================================
    /** Saturation curves.
        Auto gain: the output is matched to the input at a -12 dBFS reference peak, so Drive changes
        the character, not the level (small signals get a touch louder, big peaks get squashed). */
    namespace shaper
    {
        constexpr float reference = 0.25f;   // -12 dBFS

        /** Asymmetric tanh: warm, mostly 2nd + 3rd harmonics. Unity slope at zero. */
        inline float rawSaturate (float u) noexcept
        {
            constexpr float bias = 0.25f;
            static const float tb = std::tanh (bias);
            static const float slope = 1.0f - tb * tb;
            return (std::tanh (u + bias) - tb) / slope;
        }

        /** Linear up to the knee, then rounds smoothly into a ceiling of 1. */
        inline float rawSoftClip (float u) noexcept
        {
            constexpr float knee = 0.7f;
            const float a = std::abs (u);
            if (a <= knee) return u;
            return std::copysign (knee + (1.0f - knee) * std::tanh ((a - knee) / (1.0f - knee)), u);
        }

        inline float makeup (bool clip, float drive) noexcept
        {
            const float out = clip ? rawSoftClip (reference * drive) : rawSaturate (reference * drive);
            return reference / std::max (std::abs (out), 1.0e-6f);
        }

        inline float process (bool clip, float x, float drive, float makeupGain) noexcept
        {
            return (clip ? rawSoftClip (x * drive) : rawSaturate (x * drive)) * makeupGain;
        }
    }
}
