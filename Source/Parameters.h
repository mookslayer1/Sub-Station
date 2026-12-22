#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace Params
{
    using APVTS = juce::AudioProcessorValueTreeState;

    // ---------------------------------------------------------------- global
    inline const juce::String inGain  { "in_gain" };
    inline const juce::String xover   { "xover" };
    inline const juce::String onAir   { "on_air" };
    inline const juce::String outGain { "out_gain" };

    // ---------------------------------------------------------------- master EQ
    constexpr int numMasterBands = 4;
    inline const juce::String masterOn { "meq_on" };
    inline juce::String masterFreq (int i) { return "meq" + juce::String (i + 1) + "_freq"; }
    inline juce::String masterGain (int i) { return "meq" + juce::String (i + 1) + "_gain"; }
    inline juce::String masterQ    (int i) { return "meq" + juce::String (i + 1) + "_q"; }
    inline const juce::String masterLowShelf  { "meq1_shelf" };
    inline const juce::String masterHighShelf { "meq4_shelf" };

    // ---------------------------------------------------------------- per band
    enum Band { sub = 0, mid = 1, numBands = 2 };
    constexpr int numBandEqs = 2;

    enum CompType { opto = 0, fet = 1 };
    enum SatType  { saturate = 0, softClip = 1 };

    inline const juce::StringArray compTypeNames { "OPTO", "FET" };
    inline const juce::StringArray satTypeNames  { "SAT", "CLIP" };
    inline const juce::StringArray ratioNames    { "4", "8", "12", "20", "ALL" };
    // Filter slopes in dB/oct, and the Butterworth order each one uses (6 dB/oct per order).
    inline const juce::StringArray slopeNames    { "6", "12", "18", "24", "48", "72" };
    inline constexpr int slopeOrders[]           { 1, 2, 3, 4, 8, 12 };
    inline constexpr int defaultSlope = 3;   // 24 dB/oct
    inline int slopeOrder (float choice) { return slopeOrders[juce::jlimit (0, 5, juce::roundToInt (choice))]; }

    /** All parameter IDs for one band ("sub_..." or "mid_..."). */
    struct BandIds
    {
        explicit BandIds (Band b) : prefix (b == sub ? "sub_" : "mid_") {}

        juce::String id (const char* name) const { return prefix + name; }
        juce::String eq (int i, const char* name) const { return prefix + "eq" + juce::String (i + 1) + "_" + name; }

        juce::String hpfOn()   const { return id ("hpf_on"); }
        juce::String hpfFreq() const { return id ("hpf_freq"); }
        juce::String hpfSlope()const { return id ("hpf_slope"); }
        juce::String lpfOn()   const { return id ("lpf_on"); }
        juce::String lpfFreq() const { return id ("lpf_freq"); }
        juce::String lpfSlope()const { return id ("lpf_slope"); }

        juce::String eqFreq (int i) const { return eq (i, "freq"); }
        juce::String eqGain (int i) const { return eq (i, "gain"); }
        juce::String eqQ    (int i) const { return eq (i, "q"); }
        juce::String eqDyn  (int i) const { return eq (i, "dyn"); }   // sub only
        juce::String eqThr  (int i) const { return eq (i, "thr"); }   // sub only
        juce::String snap()         const { return id ("snap"); }     // sub only
        juce::String harm()         const { return id ("harm"); }     // sub only

        juce::String compOn()      const { return id ("comp_on"); }
        juce::String compType()    const { return id ("comp_type"); }
        juce::String compAmount()  const { return id ("comp_amount"); }
        juce::String compGain()    const { return id ("comp_gain"); }
        juce::String compAttack()  const { return id ("comp_attack"); }
        juce::String compRelease() const { return id ("comp_release"); }
        juce::String compRatio()   const { return id ("comp_ratio"); }
        juce::String compLimit()   const { return id ("comp_limit"); }
        juce::String compMix()     const { return id ("comp_mix"); }

        juce::String satOn()    const { return id ("sat_on"); }
        juce::String satType()  const { return id ("sat_type"); }
        juce::String satDrive() const { return id ("sat_drive"); }
        juce::String satMix()   const { return id ("sat_mix"); }

        juce::String level()    const { return id ("level"); }
        juce::String polarity() const { return id ("polarity"); }
        juce::String solo()     const { return id ("solo"); }
        juce::String mute()     const { return id ("mute"); }

        juce::String prefix;
    };

    APVTS::ParameterLayout createLayout();
}
