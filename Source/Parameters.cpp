#include "Parameters.h"
#include "DSP/Biquad.h"

namespace Params
{
    namespace
    {
        using Float  = juce::AudioParameterFloat;
        using Bool   = juce::AudioParameterBool;
        using Choice = juce::AudioParameterChoice;
        using Attr   = juce::AudioParameterFloatAttributes;

        juce::ParameterID pid (const juce::String& id) { return { id, 1 }; }

        juce::NormalisableRange<float> logRange (float lo, float hi)
        {
            juce::NormalisableRange<float> r (lo, hi);
            r.setSkewForCentre (std::sqrt (lo * hi));
            return r;
        }

        juce::String hz (float v, int)
        {
            if (v >= 1000.0f) return juce::String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz";
            if (v >= 100.0f)  return juce::String (juce::roundToInt (v)) + " Hz";   // String (float, 0) doesn't round
            return juce::String (v, 1) + " Hz";
        }

        juce::String hzWithNote (float v, int n)
        {
            char note[8];
            sjam::noteName (v, note);
            return hz (v, n) + " " + juce::String (note);
        }

        juce::String db (float v, int)  { return (v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB"; }
        juce::String pct (float v, int) { return juce::String (juce::roundToInt (v)) + "%"; }
        juce::String num (float v, int) { return juce::String (v, 1); }

        void addFloat (APVTS::ParameterLayout& l, const juce::String& id, const juce::String& name,
                       juce::NormalisableRange<float> range, float def,
                       juce::String (*text) (float, int), const juce::String& label = {})
        {
            l.add (std::make_unique<Float> (pid (id), name, range, def,
                                            Attr().withStringFromValueFunction (text).withLabel (label)));
        }

        void addBand (APVTS::ParameterLayout& l, Band b)
        {
            const BandIds ids (b);
            const bool isSub = b == sub;
            const juce::String n = isSub ? "Sub " : "Mid ";

            // ---- filters
            l.add (std::make_unique<Bool> (pid (ids.hpfOn()), n + "HPF On", isSub));
            addFloat (l, ids.hpfFreq(), n + "HPF Freq", isSub ? logRange (15.0f, 150.0f) : logRange (40.0f, 1000.0f),
                      isSub ? 30.0f : 100.0f, hz);
            l.add (std::make_unique<Choice> (pid (ids.hpfSlope()), n + "HPF Slope", slopeNames, defaultSlope));

            l.add (std::make_unique<Bool> (pid (ids.lpfOn()), n + "LPF On", ! isSub));
            addFloat (l, ids.lpfFreq(), n + "LPF Freq", isSub ? logRange (40.0f, 500.0f) : logRange (1000.0f, 20000.0f),
                      isSub ? 400.0f : 8000.0f, hz);
            l.add (std::make_unique<Choice> (pid (ids.lpfSlope()), n + "LPF Slope", slopeNames, defaultSlope));

            // ---- EQ: two tight notes in the sub, two musical bells in the mids
            for (int i = 0; i < numBandEqs; ++i)
            {
                const juce::String en = n + (isSub ? "Note " : "Bell ") + juce::String (i + 1) + " ";

                if (isSub)
                {
                    addFloat (l, ids.eqFreq (i), en + "Freq", logRange (20.0f, 250.0f), i == 0 ? 41.2f : 55.0f, hzWithNote);
                    addFloat (l, ids.eqGain (i), en + "Gain", { -24.0f, 12.0f, 0.1f }, 0.0f, db);
                    addFloat (l, ids.eqQ (i),    en + "Q",    logRange (1.0f, 30.0f), 12.0f, num);
                    l.add (std::make_unique<Bool> (pid (ids.eqDyn (i)), en + "Dynamic", false));
                    addFloat (l, ids.eqThr (i),  en + "Threshold", { -60.0f, 0.0f, 0.1f }, -30.0f, db);
                }
                else
                {
                    addFloat (l, ids.eqFreq (i), en + "Freq", logRange (150.0f, 6000.0f), i == 0 ? 700.0f : 2500.0f, hz);
                    addFloat (l, ids.eqGain (i), en + "Gain", { -15.0f, 15.0f, 0.1f }, 0.0f, db);
                    addFloat (l, ids.eqQ (i),    en + "Q",    logRange (0.3f, 5.0f), 1.0f, num);
                }
            }

            if (isSub)
            {
                l.add (std::make_unique<Bool> (pid (ids.snap()), n + "Note Snap", true));
                l.add (std::make_unique<Bool> (pid (ids.harm()), n + "Note Harmonics", false));
            }

            // ---- compressor
            l.add (std::make_unique<Bool>   (pid (ids.compOn()),   n + "Comp On", false));
            l.add (std::make_unique<Choice> (pid (ids.compType()), n + "Comp Type", compTypeNames, isSub ? opto : fet));
            addFloat (l, ids.compAmount(),  n + "Comp Amount",  { 0.0f, 100.0f, 0.1f }, 30.0f, num);
            addFloat (l, ids.compGain(),    n + "Comp Gain",    { -12.0f, 24.0f, 0.1f }, 0.0f, db);
            addFloat (l, ids.compAttack(),  n + "Comp Attack",  { 1.0f, 7.0f, 0.01f }, 3.0f, num);
            addFloat (l, ids.compRelease(), n + "Comp Release", { 1.0f, 7.0f, 0.01f }, isSub ? 3.0f : 5.0f, num);
            l.add (std::make_unique<Choice> (pid (ids.compRatio()), n + "Comp Ratio", ratioNames, 0));
            l.add (std::make_unique<Bool>   (pid (ids.compLimit()), n + "Opto Limit", false));
            addFloat (l, ids.compMix(),     n + "Comp Mix",     { 0.0f, 100.0f, 0.1f }, 100.0f, pct);

            // ---- saturation / clipper
            l.add (std::make_unique<Bool>   (pid (ids.satOn()),   n + "Drive On", false));
            l.add (std::make_unique<Choice> (pid (ids.satType()), n + "Drive Type", satTypeNames, saturate));
            addFloat (l, ids.satDrive(), n + "Drive",     { 0.0f, 24.0f, 0.1f }, 6.0f, db);
            addFloat (l, ids.satMix(),   n + "Drive Mix", { 0.0f, 100.0f, 0.1f }, 100.0f, pct);

            // ---- channel
            addFloat (l, ids.level(), n + "Level", { -24.0f, 12.0f, 0.1f }, 0.0f, db);
            l.add (std::make_unique<Bool> (pid (ids.polarity()), n + "Polarity", false));
            l.add (std::make_unique<Bool> (pid (ids.solo()),     n + "Solo", false));
            l.add (std::make_unique<Bool> (pid (ids.mute()),     n + "Mute", false));
        }
    }

    APVTS::ParameterLayout createLayout()
    {
        APVTS::ParameterLayout l;

        addFloat (l, inGain,  "Input",     { -24.0f, 24.0f, 0.1f }, 0.0f, db);
        addFloat (l, xover,   "Crossover", logRange (60.0f, 250.0f), 120.0f, hz);
        l.add (std::make_unique<Bool> (pid (onAir), "On Air", true));
        addFloat (l, outGain, "Output",    { -24.0f, 24.0f, 0.1f }, 0.0f, db);

        addBand (l, sub);
        addBand (l, mid);

        l.add (std::make_unique<Bool> (pid (masterOn), "Master EQ On", true));

        const float defFreq[] = { 60.0f, 250.0f, 1200.0f, 5000.0f };
        const float lo[]      = { 20.0f, 60.0f, 250.0f, 1000.0f };
        const float hi[]      = { 500.0f, 2000.0f, 8000.0f, 20000.0f };

        for (int i = 0; i < numMasterBands; ++i)
        {
            const juce::String n = "Master EQ " + juce::String (i + 1) + " ";
            addFloat (l, masterFreq (i), n + "Freq", logRange (lo[i], hi[i]), defFreq[i], hz);
            addFloat (l, masterGain (i), n + "Gain", { -15.0f, 15.0f, 0.1f }, 0.0f, db);
            addFloat (l, masterQ (i),    n + "Q",    logRange (0.3f, 6.0f), 0.8f, num);
        }

        l.add (std::make_unique<Bool> (pid (masterLowShelf),  "Master EQ 1 Shelf", false));
        l.add (std::make_unique<Bool> (pid (masterHighShelf), "Master EQ 4 Shelf", false));

        return l;
    }
}
