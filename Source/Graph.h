#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <complex>
#include "PluginProcessor.h"
#include "SjamKeyNudge.h"

namespace ui
{
    /** The big display: live spectrum (in + out), the strip's actual EQ curve, a peak-note
        readout, and draggable handles for every frequency-based control.

        Drag a node: frequency (and gain where it has one). Mouse wheel: Q.
        Double-click: reset gain. Hover: readout.
        Click a node, then Up / Down: its gain (or frequency, for nodes without gain). */
    class Graph : public juce::Component, public sjam::KeyNudgeTarget
    {
    public:
        explicit Graph (SubStationAudioProcessor&);

        juce::RangedAudioParameter* getNudgeParameter() override;

        /** Pull the latest audio, run the analyser, rebuild curves. Call ~30x a second. */
        void refresh();

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

        // ---- geometry (public for tests)
        float xForFreq (double f) const noexcept;
        double freqForX (float x) const noexcept;
        float yForGain (float db) const noexcept;
        float gainForY (float y) const noexcept;

        enum class Kind { note, bell, master, hpf, lpf, xover };
        struct Node
        {
            Kind kind;
            juce::String name, tag;
            juce::String freqId, gainId, qId, enableId;
            juce::Colour colour;
        };

        int numNodes() const noexcept { return (int) nodes.size(); }
        const Node& getNode (int i) const { return nodes[(size_t) i]; }
        juce::Point<float> nodePosition (int index) const;
        /** What a drag does: move node `index` to `pos` (component coordinates). */
        void moveNodeTo (int index, juce::Point<float> pos);
        int nodeAt (juce::Point<float> pos) const;

        /** Total response of the strip at frequency f, in dB (as drawn). */
        float responseDb (double f) const;
        float getPeakFrequency() const noexcept { return peakFreq; }
        const juce::Path& getTotalCurve() const noexcept { return totalCurve; }

        static constexpr double minFreq = 20.0, maxFreq = 20000.0;
        static constexpr float gainRange = 24.0f;              // EQ scale: +/- 24 dB
        static constexpr float floorDb = -90.0f;               // analyser scale: -90 .. 0 dBFS

    private:
        float param (const juce::String& id) const;
        void setParam (const juce::String& id, float value);
        void beginGesture (int node);
        void endGesture();
        double nodeFreq (const Node&) const;
        float nodeGain (int index) const;
        void computeSpectrum (bool post, std::vector<float>& smoothed, bool findPeak);
        juce::Path spectrumPath (const std::vector<float>& db, bool closed) const;
        std::complex<double> evalChain (double f, int which) const;   // 0 = total, 1 = sub, 2 = mid
        void drawReadout (juce::Graphics&, int index);

        SubStationAudioProcessor& proc;
        juce::AudioProcessorValueTreeState& state;
        std::vector<Node> nodes;

        static constexpr int fftOrder = 13, fftSize = 1 << fftOrder;   // 8192: ~6 Hz bins, enough for bass
        juce::dsp::FFT fft { fftOrder };
        juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann };
        std::vector<float> fftData, preDb, postDb;
        float peakFreq = 0.0f, peakLevel = -120.0f, shownPeak = 0.0f;

        // cached coefficients for the curve, rebuilt every refresh
        std::vector<sjam::BiquadCoeffs> outer, subOnly, midOnly, masterEq;
        double sampleRate = 48000.0, xover = 120.0;
        bool live = true;
        float gSub = 1.0f, gMid = 1.0f;
        juce::Path totalCurve, subCurve, midCurve;

        juce::Rectangle<float> plot;
        int hovered = -1, dragging = -1;
        int selected = -1;   // last node clicked: the one the arrow keys move
        juce::Array<juce::RangedAudioParameter*> gestureParams;
    };
}
