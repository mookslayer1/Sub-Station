#pragma once

#include <juce_dsp/juce_dsp.h>
#include <cmath>

namespace sjam
{
    /** Studio-mode crossover.

        The low band is a linear-phase FIR with exactly the magnitude of a 24 dB/oct
        Linkwitz-Riley low-pass: |H(f)| = 1 / (1 + (f/fc)^4).
        The high band is the input delayed by the FIR's centre minus the low band, so
        low + high reconstructs the (delayed) input perfectly - with no phase rotation at all. */
    struct LinearPhaseCrossover
    {
        /** ~85 ms of kernel; enough for the impulse to decay > 90 dB at a 60 Hz crossover. */
        static int kernelSizeFor (double sampleRate)
        {
            return juce::nextPowerOfTwo ((int) std::ceil (sampleRate * 0.085));
        }

        static int latencyFor (double sampleRate) { return kernelSizeFor (sampleRate) / 2; }

        static juce::AudioBuffer<float> makeLowKernel (double sampleRate, double fc)
        {
            const int size  = kernelSizeFor (sampleRate);
            const int order = juce::roundToInt (std::log2 ((double) size));

            juce::dsp::FFT fft (order);
            std::vector<float> data ((size_t) size * 2, 0.0f);

            for (int k = 0; k <= size / 2; ++k)
            {
                const double ratio = (k * sampleRate / size) / fc;
                data[(size_t) (2 * k)] = (float) (1.0 / (1.0 + ratio * ratio * ratio * ratio));
            }

            fft.performRealOnlyInverseTransform (data.data());

            juce::AudioBuffer<float> kernel (1, size);
            auto* h = kernel.getWritePointer (0);
            double sum = 0.0;

            for (int n = 0; n < size; ++n)
            {
                const double w = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * n / size);   // Hann
                h[n] = (float) (data[(size_t) ((n + size / 2) % size)] * w);
                sum += h[n];
            }

            if (std::abs (sum) > 1.0e-9)
                kernel.applyGain ((float) (1.0 / sum));   // exact unity at DC

            return kernel;
        }
    };
}
