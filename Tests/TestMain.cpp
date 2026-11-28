// Offline checks for the Sub Station DSP. Build with -DSJAM_BUILD_TESTS=ON and run SubStationTests.

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    constexpr double fs = 48000.0;
    constexpr int block = 512;
    int failures = 0;

    void check (bool ok, const juce::String& what)
    {
        std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
        if (! ok) ++failures;
    }

    void set (SubStationAudioProcessor& p, const juce::String& id, float value)
    {
        auto* param = p.apvts.getParameter (id);
        jassert (param != nullptr);
        param->setValueNotifyingHost (param->convertTo0to1 (value));
    }

    /** Neutral settings: no filters, so the crossover alone should be transparent. */
    void neutral (SubStationAudioProcessor& p)
    {
        for (auto b : { Params::sub, Params::mid })
        {
            Params::BandIds ids (b);
            set (p, ids.hpfOn(), 0); set (p, ids.lpfOn(), 0);
            set (p, ids.compOn(), 0); set (p, ids.satOn(), 0);
        }
    }

    std::unique_ptr<SubStationAudioProcessor> make (bool live)
    {
        auto p = std::make_unique<SubStationAudioProcessor>();
        p->setPlayConfigDetails (2, 2, fs, block);
        neutral (*p);
        set (*p, Params::onAir, live ? 1.0f : 0.0f);
        p->prepareToPlay (fs, block);
        return p;
    }

    /** Runs `seconds` of a sine through and returns the output RMS of the last half (dB re input). */
    float sineGainDb (SubStationAudioProcessor& p, double freq, float amp = 0.25f, double seconds = 1.0)
    {
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        const int total = (int) (seconds * fs);
        double phase = 0.0, inSq = 0.0, outSq = 0.0;
        bool finite = true;

        for (int pos = 0; pos < total; pos += block)
        {
            for (int i = 0; i < block; ++i)
            {
                const float x = amp * (float) std::sin (phase);
                phase += 2.0 * juce::MathConstants<double>::pi * freq / fs;
                buf.setSample (0, i, x); buf.setSample (1, i, x);
                if (pos > total / 2) inSq += (double) x * x;
            }

            p.processBlock (buf, midi);

            for (int i = 0; i < block; ++i)
            {
                const float y = buf.getSample (0, i);
                finite = finite && std::isfinite (y);
                if (pos > total / 2) outSq += (double) y * y;
            }
        }

        if (! finite) return 999.0f;
        return (float) (10.0 * std::log10 ((outSq + 1e-20) / (inSq + 1e-20)));
    }

    int impulsePeakIndex (SubStationAudioProcessor& p, int length)
    {
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        int best = -1; float bestVal = 0.0f;

        for (int pos = 0; pos < length; pos += block)
        {
            buf.clear();
            if (pos == 0) { buf.setSample (0, 0, 1.0f); buf.setSample (1, 0, 1.0f); }
            p.processBlock (buf, midi);
            for (int i = 0; i < block; ++i)
                if (std::abs (buf.getSample (0, i)) > bestVal) { bestVal = std::abs (buf.getSample (0, i)); best = pos + i; }
        }
        return best;
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;

    const double freqs[] = { 30, 60, 100, 120, 150, 250, 1000, 5000 };

    for (bool live : { true, false })
    {
        const juce::String mode = live ? "LIVE" : "STUDIO";

        {
            auto p = make (live);
            float worst = 0.0f;
            for (auto f : freqs)
                worst = juce::jmax (worst, std::abs (sineGainDb (*p, f)));
            check (worst < 0.15f, mode + ": crossover sums flat (worst " + juce::String (worst, 3) + " dB)");
        }

        {
            auto p = make (live);
            const int lat = p->getLatencySamples();
            const int peak = impulsePeakIndex (*p, 16384);
            check (live ? lat < 16 : (lat > 1000 && std::abs (peak - lat) <= 2),
                   mode + ": reported latency " + juce::String (lat) + " samples, impulse peak at " + juce::String (peak));
        }

        {
            auto p = make (live);
            set (*p, Params::BandIds (Params::sub).compOn(), 1);
            set (*p, Params::BandIds (Params::sub).compAmount(), 80);
            const float g = sineGainDb (*p, 50.0, 0.5f, 2.0);
            check (g < -3.0f, mode + ": opto pulls a loud 50 Hz down (" + juce::String (g, 2) + " dB)");
            check (p->gainReductionDb[Params::sub].load() > 3.0f, mode + ": sub GR meter reports reduction");
        }

        {
            auto p = make (live);
            Params::BandIds m (Params::mid);
            set (*p, m.compOn(), 1);
            set (*p, m.compType(), Params::fet);
            set (*p, m.compAmount(), 70);
            set (*p, m.compAttack(), 7); set (*p, m.compRelease(), 4);
            const float g = sineGainDb (*p, 800.0, 0.5f, 1.0);
            check (g < -3.0f, mode + ": FET compresses the mids (" + juce::String (g, 2) + " dB)");
            set (*p, m.compRatio(), 4);   // all buttons
            const float g2 = sineGainDb (*p, 800.0, 0.5f, 1.0);
            check (g2 < g && g2 > -60.0f, mode + ": all-buttons compresses harder (" + juce::String (g2, 2) + " dB)");
        }

        {
            auto p = make (live);
            Params::BandIds s (Params::sub);
            set (*p, s.eqGain (0), -18); set (*p, s.eqDyn (0), 1); set (*p, s.eqThr (0), -30);
            const float loud  = sineGainDb (*p, 41.2, 0.5f, 1.5);
            const float quiet = sineGainDb (*p, 41.2, 0.005f, 1.5);
            check (loud < -6.0f && quiet > -1.0f,
                   mode + ": dynamic note cuts loud E1 (" + juce::String (loud, 2) + " dB) but leaves quiet E1 (" + juce::String (quiet, 2) + " dB)");
        }

        {
            auto p = make (live);
            Params::BandIds s (Params::sub);
            set (*p, s.eqGain (1), -18); set (*p, s.eqFreq (1), 54.0f); set (*p, s.snap(), 1);
            const float atA = sineGainDb (*p, 55.0, 0.25f, 1.5);
            check (atA < -12.0f, mode + ": note snap moves 54 Hz onto A1 = 55 Hz (" + juce::String (atA, 2) + " dB at 55 Hz)");
        }

        for (int type : { Params::saturate, Params::softClip })
        {
            auto p = make (live);
            Params::BandIds m (Params::mid);
            set (*p, m.satOn(), 1); set (*p, m.satType(), (float) type); set (*p, m.satDrive(), 24);
            const float g = sineGainDb (*p, 300.0, 0.8f, 0.5);
            check (g < 3.0f && g > -20.0f, mode + ": " + Params::satTypeNames[type] + " stays sane at full drive (" + juce::String (g, 2) + " dB)");
            set (*p, m.satDrive(), 12);
            const float atRef = sineGainDb (*p, 300.0, 0.25f, 0.5);
            check (std::abs (atRef) < 3.0f, mode + ": " + Params::satTypeNames[type] + " auto gain holds level at -12 dBFS (" + juce::String (atRef, 2) + " dB)");
        }

        {
            auto p = make (live);
            set (*p, Params::BandIds (Params::mid).mute(), 1);
            const float g = sineGainDb (*p, 2000.0);
            check (g < -40.0f, mode + ": mid mute kills 2 kHz (" + juce::String (g, 1) + " dB)");
        }

        {
            auto p = make (live);
            set (*p, Params::masterGain (2), 12.0f);
            const float g = sineGainDb (*p, 1200.0);
            check (std::abs (g - 12.0f) < 0.5f, mode + ": master EQ band 3 +12 dB at 1.2 kHz (" + juce::String (g, 2) + " dB)");
        }
    }

    // engine switch mid-stream must not blow up and must report the new latency
    {
        auto p = make (true);
        sineGainDb (*p, 80.0, 0.3f, 0.2);
        const int liveLat = p->getLatencySamples();
        set (*p, Params::onAir, 0);
        const float g = sineGainDb (*p, 80.0, 0.3f, 0.5);
        check (std::isfinite (g) && p->getLatencySamples() > liveLat, "switching ON AIR off updates latency ("
               + juce::String (liveLat) + " -> " + juce::String (p->getLatencySamples()) + ")");
    }

    // state round trip
    {
        auto a = make (true);
        set (*a, Params::xover, 180.0f);
        set (*a, Params::onAir, 0);
        juce::MemoryBlock mb;
        a->getStateInformation (mb);
        auto b = make (true);
        b->setStateInformation (mb.getData(), (int) mb.getSize());
        check (std::abs (b->apvts.getRawParameterValue (Params::xover)->load() - 180.0f) < 0.5f
               && b->apvts.getRawParameterValue (Params::onAir)->load() < 0.5f, "state save / restore");
    }

    // editor builds and lays out
    {
        auto p = make (true);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed->setSize (SubStationAudioProcessorEditor::baseWidth, SubStationAudioProcessorEditor::baseHeight);
        juce::Image img (juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
        juce::Graphics g (img);
        ed->paintEntireComponent (g, true);
        juce::PNGImageFormat png;
        juce::FileOutputStream out (juce::File::getCurrentWorkingDirectory().getChildFile ("editor.png"));
        if (out.openedOk()) { out.setPosition (0); out.truncate(); png.writeImageToStream (img, out); }
        check (ed != nullptr, "editor constructs and paints (editor.png)");
    }

    std::printf ("\n%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
