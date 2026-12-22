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

        // ---- mid LPF slopes: an octave above a 2 kHz cutoff, each slope's own Butterworth figure
        for (int i = 0; i < 6; ++i)
        {
            auto p = make (live);
            Params::BandIds m (Params::mid);
            set (*p, m.lpfOn(), 1); set (*p, m.lpfFreq(), 2000.0f); set (*p, m.lpfSlope(), (float) i);
            const float g = sineGainDb (*p, 4000.0, 0.1f);
            const double expect = -10.0 * std::log10 (1.0 + std::pow (2.0, 2.0 * Params::slopeOrders[i]));
            // a digital low pass falls a little faster than the analogue formula towards the top of
            // the band (extra ~2.5% in dB at 4 kHz / 48 kHz), so allow 4% or 1 dB
            check (std::abs (g - expect) < juce::jmax (1.0, 0.04 * std::abs (expect)), mode + ": mid LPF " + Params::slopeNames[i] + " dB/oct is " + juce::String (g, 1)
                   + " dB an octave above (expect " + juce::String (expect, 1) + ")");
        }
    }

    // ---- regressions from real use (Dec 2026)
    for (bool live : { true, false })
    {
        const juce::String mode = live ? "LIVE" : "STUDIO";

        {   // defaults (sub HPF on at 30 Hz) must not dent the low-mids where the bands meet
            auto p = std::make_unique<SubStationAudioProcessor>();
            p->setPlayConfigDetails (2, 2, fs, block);
            set (*p, Params::onAir, live ? 1.0f : 0.0f);
            p->prepareToPlay (fs, block);
            float worst = 0.0f;
            for (double f : { 60.0, 80.0, 100.0, 120.0, 150.0, 200.0, 1000.0 })
                worst = juce::jmax (worst, std::abs (sineGainDb (*p, f)));
            check (worst < 0.2f, mode + ": default settings flat 60 Hz - 1 kHz (worst " + juce::String (worst, 2) + " dB)");
        }

        {   // the user's screenshot: a note just under a 105 Hz crossover must cut the whole note
            auto p = make (live);
            Params::BandIds s (Params::sub);
            set (*p, Params::xover, 104.9f); set (*p, s.snap(), 0);
            set (*p, s.eqFreq (1), 91.7f); set (*p, s.eqGain (1), -6.7f); set (*p, s.eqQ (1), 30.0f);
            const float g = sineGainDb (*p, 91.7);
            check (g < -6.0f, mode + ": note at 91.7 Hz near a 105 Hz crossover cuts fully (" + juce::String (g, 2) + " dB)");
        }

        {   // HARM carries the move up to the 2nd and 3rd harmonics
            auto p = make (live);
            Params::BandIds s (Params::sub);
            set (*p, s.eqFreq (0), 41.2f); set (*p, s.eqGain (0), -12.0f); set (*p, s.eqQ (0), 12.0f);
            const float h2off = sineGainDb (*p, 82.4);
            set (*p, s.harm(), 1);
            const float h2 = sineGainDb (*p, 82.4), h3 = sineGainDb (*p, 123.6), fund = sineGainDb (*p, 41.2);
            check (h2off > -1.0f && h2 < -7.0f && h3 < -5.0f && fund < -11.0f,
                   mode + ": HARM cuts E1 (" + juce::String (fund, 1) + ") plus 2nd (" + juce::String (h2, 1)
                   + ") and 3rd (" + juce::String (h3, 1) + ") harmonics");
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

    // old sessions (two slopes: 0 = 12, 1 = 24) load at the same slopes in the 6-step list
    {
        auto a = make (true);
        Params::BandIds sb (Params::sub), md (Params::mid);
        auto xml = a->apvts.copyState().createXml();          // no "slopeSteps" marker = an old session
        for (auto* e : xml->getChildIterator())
        {
            if (e->getStringAttribute ("id") == sb.hpfSlope()) e->setAttribute ("value", 0.0);   // was 12
            if (e->getStringAttribute ("id") == md.lpfSlope()) e->setAttribute ("value", 1.0);   // was 24
        }
        juce::MemoryBlock mb;
        juce::AudioProcessor::copyXmlToBinary (*xml, mb);
        auto b = make (true);
        b->setStateInformation (mb.getData(), (int) mb.getSize());
        const int h = Params::slopeOrder (b->apvts.getRawParameterValue (sb.hpfSlope())->load());
        const int l = Params::slopeOrder (b->apvts.getRawParameterValue (md.lpfSlope())->load());
        check (h == 2 && l == 4, "old sessions keep their slopes (12 -> " + juce::String (h * 6) + ", 24 -> " + juce::String (l * 6) + " dB/oct)");

        juce::MemoryBlock mb2;                                // and a new session isn't converted again
        b->getStateInformation (mb2);
        auto c = make (true);
        c->setStateInformation (mb2.getData(), (int) mb2.getSize());
        check (Params::slopeOrder (c->apvts.getRawParameterValue (md.lpfSlope())->load()) == 4, "new sessions load their slopes unchanged");
    }

    // ---- graph: the drawn curve must match what the engine really does
    for (bool live : { true, false })
    {
        const juce::String mode = live ? "LIVE" : "STUDIO";
        auto p = make (live);
        Params::BandIds s (Params::sub), m (Params::mid);
        set (*p, s.hpfOn(), 1); set (*p, s.eqFreq (0), 49.0f); set (*p, s.eqGain (0), -9.0f); set (*p, s.eqQ (0), 6.0f);
        set (*p, s.harm(), 1);
        set (*p, m.eqFreq (0), 800.0f); set (*p, m.eqGain (0), 6.0f);
        set (*p, m.hpfOn(), 1); set (*p, m.hpfFreq(), 90.0f); set (*p, m.hpfSlope(), 5.0f);   // 72 dB/oct
        set (*p, s.level(), -3.0f);
        set (*p, Params::masterGain (3), -4.0f);

        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        auto* sed = dynamic_cast<SubStationAudioProcessorEditor*> (ed.get());
        ed->setSize (SubStationAudioProcessorEditor::baseWidth, SubStationAudioProcessorEditor::baseHeight);
        sed->tick();
        auto& graph = sed->getGraph();

        float worst = 0.0f; double worstF = 0;
        for (double f : { 35.0, 49.0, 70.0, 98.0, 120.0, 147.0, 300.0, 800.0, 3000.0, 5000.0 })
        {
            const float drawn = graph.responseDb (f);
            const float real  = sineGainDb (*p, f, 0.05f, 1.0);
            if (std::abs (drawn - real) > worst) { worst = std::abs (drawn - real); worstF = f; }
        }
        check (worst < 0.35f, mode + ": graph curve matches the engine (worst " + juce::String (worst, 2) + " dB at " + juce::String (worstF) + " Hz)");

        // dragging a node writes the parameters
        int n1 = -1;
        for (int i = 0; i < graph.numNodes(); ++i) if (graph.getNode (i).tag == "B2") n1 = i;
        graph.moveNodeTo (n1, { graph.xForFreq (1500.0), graph.yForGain (-5.0f) });
        const float f = p->apvts.getRawParameterValue (m.eqFreq (1))->load();
        const float gn = p->apvts.getRawParameterValue (m.eqGain (1))->load();
        check (std::abs (f - 1500.0f) < 15.0f && std::abs (gn + 5.0f) < 0.2f,
               mode + ": dragging B2 sets " + juce::String (f, 0) + " Hz / " + juce::String (gn, 1) + " dB");
        check (graph.nodeAt (graph.nodePosition (n1)) == n1, mode + ": node hit-testing finds B2 under the mouse");
    }

    // ---- analyser + peak note: play a low G (49 Hz) with some harmonics, then render the editor
    {
        auto p = make (true);
        Params::BandIds s (Params::sub), m (Params::mid);
        set (*p, s.hpfOn(), 1);
        set (*p, s.eqFreq (1), 73.4f); set (*p, s.eqGain (1), -8.0f); set (*p, s.eqQ (1), 10.0f); set (*p, s.harm(), 1);
        set (*p, m.lpfOn(), 1);
        set (*p, m.eqFreq (0), 900.0f); set (*p, m.eqGain (0), 5.0f); set (*p, m.eqQ (0), 1.4f);
        set (*p, Params::masterGain (0), 2.5f); set (*p, Params::masterLowShelf, 1);

        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        juce::Random rng (7);
        double ph = 0.0;
        for (int pos = 0; pos < (int) fs; pos += block)
        {
            for (int i = 0; i < block; ++i)
            {
                double x = 0.0;
                for (int h = 1; h <= 12; ++h) x += std::sin (ph * h) * 0.3 / std::pow (h, 1.1);
                x += (rng.nextFloat() - 0.5f) * 0.002;
                ph += 2.0 * juce::MathConstants<double>::pi * 49.0 / fs;
                buf.setSample (0, i, (float) x); buf.setSample (1, i, (float) x);
            }
            p->processBlock (buf, midi);
        }

        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        auto* sed = dynamic_cast<SubStationAudioProcessorEditor*> (ed.get());
        ed->setSize (SubStationAudioProcessorEditor::baseWidth, SubStationAudioProcessorEditor::baseHeight);
        for (int i = 0; i < 12; ++i) sed->tick();

        check (! sed->getGraph().getTotalCurve().isEmpty(), "graph has an EQ curve to draw");
        const float peak = sed->getGraph().getPeakFrequency();
        check (std::abs (peak - 49.0f) < 1.0f, "peak note readout finds G1 (" + juce::String (peak, 2) + " Hz)");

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
