#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Parameters.h"
#include "DSP/Biquad.h"
#include "DSP/Dynamics.h"
#include "DSP/LinearPhaseCrossover.h"

class SubStationAudioProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    SubStationAudioProcessor();
    ~SubStationAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;

    // ---- read by the editor
    std::atomic<float> gainReductionDb[Params::numBands] {};
    std::atomic<float> bandPeak[Params::numBands] {};
    std::atomic<float> outputPeak { 0.0f };
    std::atomic<float> latencyMs { 0.0f };
    std::atomic<float> noteGainDb[Params::numBandEqs] {};   // live gain of the sub notes (dynamic mode)

    // ---- analyser taps (mono, pre = after input gain, post = output), read by the graph
    static constexpr int scopeSize = 16384;
    /** Copies the most recent `num` samples (num <= scopeSize) of the pre or post tap. */
    void copyScope (bool post, float* dest, int num) const noexcept;
    double getCurrentSampleRate() const noexcept { return fs; }
    bool isLiveMode() const noexcept { return liveMode; }

private:
    struct BandParams
    {
        std::atomic<float> *hpfOn, *hpfFreq, *hpfSlope, *lpfOn, *lpfFreq, *lpfSlope;
        std::atomic<float> *eqFreq[Params::numBandEqs], *eqGain[Params::numBandEqs], *eqQ[Params::numBandEqs];
        std::atomic<float> *eqDyn[Params::numBandEqs] {}, *eqThr[Params::numBandEqs] {}, *snap = nullptr, *harm = nullptr;
        std::atomic<float> *compOn, *compType, *compAmount, *compGain, *compAttack, *compRelease, *compRatio, *compLimit, *compMix;
        std::atomic<float> *satOn, *satType, *satDrive, *satMix;
        std::atomic<float> *level, *polarity, *solo, *mute;
    };

    /** Smooths a control value once per 32-sample sub-block. */
    struct Smoothed
    {
        float value = 0.0f;
        bool primed = false;
        float next (float target, float coef = 0.35f) noexcept
        {
            if (! primed) { value = target; primed = true; }
            value += coef * (target - value);
            return value;
        }
        void snap() noexcept { primed = false; }
    };

    struct Band
    {
        BandParams p;
        sjam::PassFilter hpf, lpf;
        sjam::DynamicBell eq[Params::numBandEqs];
        Smoothed eqFreqS[Params::numBandEqs], eqGainS[Params::numBandEqs], eqQS[Params::numBandEqs];
        Smoothed hpfS, lpfS;
        sjam::OptoComp opto;
        sjam::FetComp fet;
        sjam::DcBlocker dc;
        std::unique_ptr<juce::dsp::Oversampling<float>> osLive, osStudio;
        juce::AudioBuffer<float> buffer;
        float outGain = 1.0f;
        float compMixS = 1.0f, compMakeupS = 1.0f, satMixS = 1.0f, satDriveS = 1.0f;
    };

    static constexpr int subBlock = 32;

    void timerCallback() override;
    void bindBand (Band&, Params::Band);
    void resetDsp();
    void updateLatency();
    void processChunk (float* const* io, int numChannels, int numSamples);
    void processOuter (float* const* io, int numChannels, int numSamples);
    void processBand (Band&, Params::Band, int numChannels, int numSamples);
    void captureScope (float* dest, float* const* io, int numChannels, int numSamples) noexcept;
    void loadCrossoverKernel (float fc);

    Band bands[Params::numBands];

    std::atomic<float> *inGainP, *xoverP, *onAirP, *outGainP;
    std::atomic<float> *masterOnP, *masterLowShelfP, *masterHighShelfP;
    std::atomic<float> *masterFreqP[Params::numMasterBands], *masterGainP[Params::numMasterBands], *masterQP[Params::numMasterBands];

    double fs = 48000.0;
    int maxBlock = 512;
    int numCh = 2;
    bool liveMode = true;
    bool prepared = false;

    // live crossover (LR4 IIR)
    sjam::Biquad xLow1, xLow2, xHigh1, xHigh2;
    Smoothed xoverS;

    // studio crossover (linear-phase FIR + matched delay)
    juce::dsp::Convolution xoverFir { juce::dsp::Convolution::NonUniform { 256 } };
    std::atomic<float> loadedXover { 0.0f };
    juce::AudioBuffer<float> delayLine;
    int delayWrite = 0, firLatency = 0;

    // full-band stage in front of the crossover: sub HPF, mid LPF, the two notes (+ harmonics)
    sjam::PassFilter outerHpf, outerLpf;
    Smoothed outerHpfS, outerLpfS;
    sjam::DynamicBell notes[Params::numBandEqs];
    sjam::Biquad harmonics[Params::numBandEqs][2];
    Smoothed noteFreqS[Params::numBandEqs], noteGainS[Params::numBandEqs], noteQS[Params::numBandEqs];

    float scopePre[scopeSize] {}, scopePost[scopeSize] {};
    std::atomic<int> scopeWrite { 0 };

    sjam::Biquad master[Params::numMasterBands];
    Smoothed masterFreqS[Params::numMasterBands], masterGainS[Params::numMasterBands], masterQS[Params::numMasterBands];

    float inGainS = 1.0f, outGainS = 1.0f;
    float fade = 1.0f, fadeStep = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SubStationAudioProcessor)
};
