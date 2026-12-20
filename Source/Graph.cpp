#include "Graph.h"
#include "PluginEditor.h"

namespace ui
{
    using namespace sjam;
    using cd = std::complex<double>;

    namespace
    {
        cd evalBiquad (const BiquadCoeffs& c, double w)
        {
            const cd z1 = std::polar (1.0, -w), z2 = z1 * z1;
            return (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
        }

        void addPass (std::vector<BiquadCoeffs>& v, double fs, double f, bool high, bool steep)
        {
            const auto shape = high ? Shape::highPass : Shape::lowPass;
            if (steep)
            {
                v.push_back (makeBiquad (shape, fs, f, 0.54119610));
                v.push_back (makeBiquad (shape, fs, f, 1.30656296));
            }
            else
            {
                v.push_back (makeBiquad (shape, fs, f, 0.70710678));
            }
        }

        juce::String freqText (double f)
        {
            juce::String s = f >= 1000.0 ? juce::String (f / 1000.0, 2) + " kHz"
                                         : juce::String (f, f < 100.0 ? 1 : 0) + " Hz";
            if (f < 2000.0)
            {
                char n[8];
                noteName (f, n);
                s << "  " << n;
            }
            return s;
        }

        // open strings of a 5-string bass, marked along the top of the graph
        struct OpenString { const char* name; double freq; };
        const OpenString openStrings[] = { { "B0", 30.87 }, { "E1", 41.20 }, { "A1", 55.00 }, { "D2", 73.42 }, { "G2", 98.00 } };
    }

    //==========================================================================
    Graph::Graph (SubStationAudioProcessor& p)
        : proc (p), state (p.apvts),
          fftData ((size_t) fftSize * 2, 0.0f),
          preDb ((size_t) fftSize / 2 + 1, floorDb),
          postDb ((size_t) fftSize / 2 + 1, floorDb)
    {
        const Params::BandIds sub (Params::sub), mid (Params::mid);

        for (int i = 0; i < Params::numBandEqs; ++i)
            nodes.push_back ({ Kind::note, "NOTE " + juce::String (i + 1), "N" + juce::String (i + 1),
                               sub.eqFreq (i), sub.eqGain (i), sub.eqQ (i), {}, colours::sub });

        for (int i = 0; i < Params::numBandEqs; ++i)
            nodes.push_back ({ Kind::bell, "BELL " + juce::String (i + 1), "B" + juce::String (i + 1),
                               mid.eqFreq (i), mid.eqGain (i), mid.eqQ (i), {}, colours::mid });

        for (int i = 0; i < Params::numMasterBands; ++i)
            nodes.push_back ({ Kind::master, "MASTER " + juce::String (i + 1), juce::String (i + 1),
                               Params::masterFreq (i), Params::masterGain (i), Params::masterQ (i), Params::masterOn, colours::master });

        nodes.push_back ({ Kind::hpf, "SUB HPF", "HP", sub.hpfFreq(), {}, {}, sub.hpfOn(), colours::sub });
        nodes.push_back ({ Kind::lpf, "SUB LPF", "LP", sub.lpfFreq(), {}, {}, sub.lpfOn(), colours::sub });
        nodes.push_back ({ Kind::hpf, "MID HPF", "HP", mid.hpfFreq(), {}, {}, mid.hpfOn(), colours::mid });
        nodes.push_back ({ Kind::lpf, "MID LPF", "LP", mid.lpfFreq(), {}, {}, mid.lpfOn(), colours::mid });
        nodes.push_back ({ Kind::xover, "CROSSOVER", "X", Params::xover, {}, {}, {}, colours::text });

        setRepaintsOnMouseActivity (false);
    }

    float Graph::param (const juce::String& id) const
    {
        if (auto* v = state.getRawParameterValue (id))
            return v->load();
        return 0.0f;
    }

    void Graph::setParam (const juce::String& id, float value)
    {
        if (auto* p = state.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (p->getNormalisableRange().snapToLegalValue (value)));
    }

    //==========================================================================
    void Graph::resized()
    {
        plot = getLocalBounds().toFloat().reduced (10.0f, 8.0f).withTrimmedTop (16.0f).withTrimmedBottom (14.0f).withTrimmedRight (26.0f);
    }

    float Graph::xForFreq (double f) const noexcept
    {
        const double t = std::log (juce::jlimit (minFreq, maxFreq, f) / minFreq) / std::log (maxFreq / minFreq);
        return plot.getX() + (float) t * plot.getWidth();
    }

    double Graph::freqForX (float x) const noexcept
    {
        const double t = juce::jlimit (0.0, 1.0, (double) ((x - plot.getX()) / plot.getWidth()));
        return minFreq * std::pow (maxFreq / minFreq, t);
    }

    float Graph::yForGain (float db) const noexcept
    {
        return plot.getCentreY() - db / gainRange * plot.getHeight() * 0.5f;
    }

    float Graph::gainForY (float y) const noexcept
    {
        return (plot.getCentreY() - y) / (plot.getHeight() * 0.5f) * gainRange;
    }

    //==========================================================================
    double Graph::nodeFreq (const Node& n) const
    {
        double f = param (n.freqId);
        if (n.kind == Kind::note && param (Params::BandIds (Params::sub).snap()) > 0.5f)
            f = snapToNote (f);
        return f;
    }

    float Graph::nodeGain (int index) const
    {
        const auto& n = nodes[(size_t) index];
        if (n.kind == Kind::note)
        {
            // dynamic notes show where they actually are right now
            if (param (Params::BandIds (Params::sub).eqDyn (index)) > 0.5f)
                return proc.noteGainDb[index].load();
        }
        return n.gainId.isNotEmpty() ? param (n.gainId) : 0.0f;
    }

    juce::Point<float> Graph::nodePosition (int index) const
    {
        const auto& n = nodes[(size_t) index];
        const float x = xForFreq (nodeFreq (n));

        switch (n.kind)
        {
            case Kind::xover:                return { x, plot.getY() + 7.0f };
            case Kind::hpf: case Kind::lpf:  return { x, yForGain (-3.0f) };
            case Kind::note: case Kind::bell: case Kind::master: break;
        }
        return { x, yForGain (nodeGain (index)) };
    }

    int Graph::nodeAt (juce::Point<float> pos) const
    {
        int best = -1;
        float bestDist = 11.0f;

        for (int i = 0; i < numNodes(); ++i)
        {
            const auto& n = nodes[(size_t) i];
            if (n.enableId.isNotEmpty() && n.kind != Kind::master && param (n.enableId) < 0.5f)
                continue;   // hidden filter handles can't be grabbed

            const float d = nodePosition (i).getDistanceFrom (pos);
            if (d < bestDist) { bestDist = d; best = i; }
        }
        return best;
    }

    void Graph::moveNodeTo (int index, juce::Point<float> pos)
    {
        const auto& n = nodes[(size_t) index];
        setParam (n.freqId, (float) freqForX (pos.x));
        if (n.gainId.isNotEmpty())
            setParam (n.gainId, gainForY (pos.y));
    }

    void Graph::beginGesture (int index)
    {
        endGesture();
        const auto& n = nodes[(size_t) index];
        for (auto& id : { n.freqId, n.gainId })
            if (id.isNotEmpty())
                if (auto* p = state.getParameter (id))
                {
                    p->beginChangeGesture();
                    gestureParams.add (p);
                }
    }

    void Graph::endGesture()
    {
        for (auto* p : gestureParams) p->endChangeGesture();
        gestureParams.clear();
    }

    //==========================================================================
    void Graph::mouseMove (const juce::MouseEvent& e)
    {
        const int h = nodeAt (e.position);
        if (h != hovered) { hovered = h; repaint(); }
        setMouseCursor (h >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void Graph::mouseExit (const juce::MouseEvent&)
    {
        if (dragging < 0 && hovered >= 0) { hovered = -1; repaint(); }
    }

    void Graph::mouseDown (const juce::MouseEvent& e)
    {
        dragging = nodeAt (e.position);
        hovered = dragging;
        selected = dragging;
        if (dragging >= 0)
        {
            beginGesture (dragging);
            moveNodeTo (dragging, e.position);
        }
    }

    juce::RangedAudioParameter* Graph::getNudgeParameter()
    {
        if (selected < 0 || selected >= numNodes()) return nullptr;
        const auto& n = nodes[(size_t) selected];
        return state.getParameter (n.gainId.isNotEmpty() ? n.gainId : n.freqId);
    }

    void Graph::mouseDrag (const juce::MouseEvent& e)
    {
        if (dragging >= 0)
        {
            auto pos = e.position;
            if (e.mods.isShiftDown())   // shift: lock frequency, adjust gain only
                pos.x = nodePosition (dragging).x;
            moveNodeTo (dragging, pos);
            repaint();
        }
    }

    void Graph::mouseUp (const juce::MouseEvent& e)
    {
        dragging = -1;
        endGesture();
        hovered = nodeAt (e.position);
        repaint();
    }

    void Graph::mouseDoubleClick (const juce::MouseEvent& e)
    {
        const int i = nodeAt (e.position);
        if (i < 0) return;
        if (auto* p = state.getParameter (nodes[(size_t) i].gainId))
            p->setValueNotifyingHost (p->getDefaultValue());
    }

    void Graph::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
    {
        const int i = nodeAt (e.position);
        if (i < 0 || nodes[(size_t) i].qId.isEmpty()) return;
        const auto& id = nodes[(size_t) i].qId;
        setParam (id, param (id) * (float) std::exp (w.deltaY * 1.5));
        hovered = i;
        repaint();
    }

    //==========================================================================
    std::complex<double> Graph::evalChain (double f, int which) const
    {
        const double w = 2.0 * pi * f / sampleRate;
        if (w >= pi) return {};

        cd o = 1.0, s = 1.0, m = 1.0, eq = 1.0;
        for (auto& c : outer)    o  *= evalBiquad (c, w);
        for (auto& c : subOnly)  s  *= evalBiquad (c, w);
        for (auto& c : midOnly)  m  *= evalBiquad (c, w);
        for (auto& c : masterEq) eq *= evalBiquad (c, w);

        cd lo, hi;
        if (live)
        {
            const auto l = evalBiquad (makeBiquad (Shape::lowPass,  sampleRate, xover, 0.70710678), w);
            const auto h = evalBiquad (makeBiquad (Shape::highPass, sampleRate, xover, 0.70710678), w);
            lo = l * l; hi = h * h;
        }
        else
        {
            const double r = f / xover, L = 1.0 / (1.0 + r * r * r * r);   // linear-phase LR4
            lo = L; hi = 1.0 - L;
        }

        const cd subPath = o * lo * s * (double) gSub;
        const cd midPath = o * hi * m * (double) gMid;

        if (which == 1) return subPath;
        if (which == 2) return midPath;
        return (subPath + midPath) * eq;
    }

    float Graph::responseDb (double f) const
    {
        return (float) (20.0 * std::log10 (std::max (std::abs (evalChain (f, 0)), 1.0e-6)));
    }

    void Graph::computeSpectrum (bool post, std::vector<float>& smoothed, bool findPeak)
    {
        std::fill (fftData.begin(), fftData.end(), 0.0f);
        proc.copyScope (post, fftData.data(), fftSize);
        window.multiplyWithWindowingTable (fftData.data(), (size_t) fftSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data());

        const float norm = 4.0f / (float) fftSize;   // Hann coherent gain 0.5, one-sided
        const int bins = fftSize / 2 + 1;

        for (int k = 0; k < bins; ++k)
        {
            const float db = juce::jmax (floorDb - 6.0f, gainToDb (fftData[(size_t) k] * norm));
            float& s = smoothed[(size_t) k];
            s = db > s ? s + 0.7f * (db - s) : juce::jmax (db, s - 1.6f);   // fast up, ~48 dB/s fall
        }

        if (findPeak)
        {
            // strongest bass fundamental between 25 and 400 Hz, with parabolic interpolation
            const int k0 = (int) (25.0 * fftSize / sampleRate), k1 = (int) (400.0 * fftSize / sampleRate);
            int best = -1; float bestMag = 0.0f;
            for (int k = juce::jmax (2, k0); k < k1; ++k)
                if (fftData[(size_t) k] > bestMag) { bestMag = fftData[(size_t) k]; best = k; }

            peakLevel = gainToDb (bestMag * norm);
            if (best > 0 && peakLevel > -60.0f)
            {
                const double a = std::log (fftData[(size_t) best - 1] + 1e-12);
                const double b = std::log (fftData[(size_t) best] + 1e-12);
                const double c = std::log (fftData[(size_t) best + 1] + 1e-12);
                const double denom = a - 2.0 * b + c;
                const double delta = std::abs (denom) > 1e-12 ? 0.5 * (a - c) / denom : 0.0;
                peakFreq = (float) ((best + delta) * sampleRate / fftSize);
            }
            else
            {
                peakFreq = 0.0f;
            }
        }
    }

    void Graph::refresh()
    {
        sampleRate = proc.getCurrentSampleRate() > 0 ? proc.getCurrentSampleRate() : 48000.0;
        live = proc.isLiveMode();
        xover = param (Params::xover);

        // ---- rebuild the filter chain exactly as the engine runs it
        const Params::BandIds sub (Params::sub), mid (Params::mid);
        outer.clear(); subOnly.clear(); midOnly.clear(); masterEq.clear();

        if (param (sub.hpfOn()) > 0.5f) addPass (outer, sampleRate, param (sub.hpfFreq()), true,  param (sub.hpfSlope()) > 0.5f);
        if (param (mid.lpfOn()) > 0.5f) addPass (outer, sampleRate, param (mid.lpfFreq()), false, param (mid.lpfSlope()) > 0.5f);

        const bool harm = param (sub.harm()) > 0.5f;
        for (int i = 0; i < Params::numBandEqs; ++i)
        {
            const double f = nodeFreq (nodes[(size_t) i]);
            const double q = param (sub.eqQ (i));
            const float g = nodeGain (i);
            outer.push_back (makeBiquad (Shape::bell, sampleRate, f, q, g));
            if (harm)
            {
                outer.push_back (makeBiquad (Shape::bell, sampleRate, f * 2.0, q, g * 0.7f));
                outer.push_back (makeBiquad (Shape::bell, sampleRate, f * 3.0, q, g * 0.5f));
            }

            midOnly.push_back (makeBiquad (Shape::bell, sampleRate, param (mid.eqFreq (i)), param (mid.eqQ (i)), param (mid.eqGain (i))));
        }

        if (param (sub.lpfOn()) > 0.5f) addPass (subOnly, sampleRate, param (sub.lpfFreq()), false, param (sub.lpfSlope()) > 0.5f);
        if (param (mid.hpfOn()) > 0.5f) addPass (midOnly, sampleRate, param (mid.hpfFreq()), true,  param (mid.hpfSlope()) > 0.5f);

        if (param (Params::masterOn) > 0.5f)
        {
            for (int i = 0; i < Params::numMasterBands; ++i)
            {
                auto shape = Shape::bell;
                double q = param (Params::masterQ (i));
                if (i == 0 && param (Params::masterLowShelf) > 0.5f)                          { shape = Shape::lowShelf;  q = juce::jmin (q, 2.0); }
                if (i == Params::numMasterBands - 1 && param (Params::masterHighShelf) > 0.5f) { shape = Shape::highShelf; q = juce::jmin (q, 2.0); }
                masterEq.push_back (makeBiquad (shape, sampleRate, param (Params::masterFreq (i)), q, param (Params::masterGain (i))));
            }
        }

        const bool soloAny = param (sub.solo()) > 0.5f || param (mid.solo()) > 0.5f;
        auto bandGain = [&] (const Params::BandIds& ids)
        {
            float g = dbToGain (param (ids.level()));
            if (param (ids.polarity()) > 0.5f) g = -g;
            if (param (ids.mute()) > 0.5f || (soloAny && param (ids.solo()) < 0.5f)) g = 0.0f;
            return g;
        };
        gSub = bandGain (sub);
        gMid = bandGain (mid);

        // ---- curves
        auto build = [this] (int which)
        {
            juce::Path p;
            bool first = true;   // (Path::isEmpty() stays true until a line exists, so don't use it here)
            for (float x = plot.getX(); x <= plot.getRight(); x += 1.5f)
            {
                const double mag = std::abs (evalChain (freqForX (x), which));
                const float db = (float) (20.0 * std::log10 (std::max (mag, 1.0e-6)));
                const float y = juce::jlimit (plot.getY() - 2.0f, plot.getBottom() + 2.0f, yForGain (db));
                if (first) { p.startNewSubPath (x, y); first = false; } else p.lineTo (x, y);
            }
            return p;
        };
        totalCurve = build (0);
        subCurve = build (1);
        midCurve = build (2);

        // ---- analyser
        computeSpectrum (false, preDb, false);
        computeSpectrum (true, postDb, true);
        if (peakFreq > 0.0f)
            shownPeak = shownPeak > 0.0f && std::abs (std::log2 (peakFreq / shownPeak)) < 0.03f
                          ? shownPeak + 0.3f * (peakFreq - shownPeak) : peakFreq;
        else
            shownPeak = 0.0f;

        repaint();
    }

    juce::Path Graph::spectrumPath (const std::vector<float>& db, bool closed) const
    {
        juce::Path p;
        const double binHz = sampleRate / fftSize;
        const int lastBin = (int) db.size() - 1;
        auto yFor = [this] (float d) { return plot.getBottom() - juce::jlimit (0.0f, 1.0f, (d - floorDb) / -floorDb) * plot.getHeight(); };

        bool first = true;
        for (float x = plot.getX(); x <= plot.getRight(); x += 1.5f)
        {
            const double f0 = freqForX (x - 0.75f), f1 = freqForX (x + 0.75f);
            const double b0 = f0 / binHz, b1 = f1 / binHz;
            float d;

            if (b1 - b0 >= 1.0)   // several bins in this pixel: take the loudest
            {
                d = floorDb - 10.0f;
                for (int k = (int) std::ceil (b0); k <= juce::jmin (lastBin, (int) b1); ++k)
                    d = juce::jmax (d, db[(size_t) k]);
            }
            else                   // bins wider than pixels (the low end): interpolate
            {
                const double b = 0.5 * (b0 + b1);
                const int k = juce::jlimit (0, lastBin - 1, (int) b);
                const float t = (float) (b - k);
                d = db[(size_t) k] + t * (db[(size_t) k + 1] - db[(size_t) k]);
            }

            const float y = yFor (d);
            if (first) { p.startNewSubPath (x, closed ? plot.getBottom() : y); first = false; }
            p.lineTo (x, y);
        }

        if (closed)
        {
            p.lineTo (plot.getRight(), plot.getBottom());
            p.closeSubPath();
        }
        return p;
    }

    //==========================================================================
    void Graph::paint (juce::Graphics& g)
    {
        auto bounds = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (colours::well);
        g.fillRoundedRectangle (bounds, 6.0f);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (bounds, 6.0f, 1.0f);

        const float xx = xForFreq (xover);

        // sub territory
        g.setColour (colours::sub.withAlpha (0.035f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (plot.getX(), plot.getY(), xx, plot.getBottom()));

        // ---- grid
        g.setFont (font (10.0f));
        for (int decade = 10; decade <= 10000; decade *= 10)
            for (int mult = 1; mult <= 9; ++mult)
        {
            const int fi = decade * mult;
            if (fi < 20 || fi > 20000) continue;
            const double f = fi;
            const bool major = mult == 1 || mult == 2 || mult == 5;
            const float x = xForFreq (f);
            g.setColour (juce::Colours::white.withAlpha (major ? 0.07f : 0.03f));
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            if (major)
            {
                g.setColour (colours::dimText);
                const auto label = f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f);
                g.drawText (label, juce::Rectangle<float> (x - 20.0f, plot.getBottom() + 1.0f, 40.0f, 12.0f), juce::Justification::centred);
            }
        }

        for (float db : { -24.0f, -12.0f, 0.0f, 12.0f, 24.0f })
        {
            const float y = yForGain (db);
            g.setColour (juce::Colours::white.withAlpha (std::abs (db) < 0.1f ? 0.12f : 0.05f));
            g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
            g.setColour (colours::dimText);
            g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db),
                        juce::Rectangle<float> (plot.getRight() + 2.0f, y - 6.0f, 24.0f, 12.0f), juce::Justification::centredLeft);
        }

        // open-string markers
        g.setFont (font (9.5f, true));
        for (auto& s : openStrings)
        {
            const float x = xForFreq (s.freq);
            g.setColour (colours::sub.withAlpha (0.18f));
            g.drawVerticalLine ((int) x, plot.getY() + 14.0f, plot.getBottom());
            g.setColour (colours::sub.withAlpha (0.55f));
            g.drawText (s.name, juce::Rectangle<float> (x - 12.0f, plot.getY() - 14.0f, 24.0f, 12.0f), juce::Justification::centred);
        }

        // ---- spectrum: input (ghost) and output (filled, amber below the crossover, teal above)
        {
            juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (plot.toNearestInt());

            g.setColour (juce::Colours::white.withAlpha (0.16f));
            g.strokePath (spectrumPath (preDb, false), juce::PathStrokeType (1.0f));

            const auto post = spectrumPath (postDb, true);
            const float t = juce::jlimit (0.01f, 0.99f, (xx - plot.getX()) / plot.getWidth());
            juce::ColourGradient grad (colours::sub, plot.getX(), 0.0f, colours::mid, plot.getRight(), 0.0f, false);
            grad.clearColours();
            grad.addColour (0.0, colours::sub);
            grad.addColour (juce::jmax (0.0, t - 0.015), colours::sub);
            grad.addColour (juce::jmin (1.0, t + 0.015), colours::mid);
            grad.addColour (1.0, colours::mid);

            auto fillGrad = grad;
            fillGrad.multiplyOpacity (0.22f);
            g.setGradientFill (fillGrad);
            g.fillPath (post);
            auto lineGrad = grad;
            lineGrad.multiplyOpacity (0.7f);
            g.setGradientFill (lineGrad);
            g.strokePath (spectrumPath (postDb, false), juce::PathStrokeType (1.2f));

            // ---- EQ curves
            const float dash[] = { 3.0f, 3.0f };
            juce::Path dashed;
            juce::PathStrokeType thin (1.2f);
            thin.createDashedStroke (dashed, subCurve, dash, 2);
            g.setColour (colours::sub.withAlpha (0.65f));
            g.fillPath (dashed);
            dashed.clear();
            thin.createDashedStroke (dashed, midCurve, dash, 2);
            g.setColour (colours::mid.withAlpha (0.65f));
            g.fillPath (dashed);

            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.strokePath (totalCurve, juce::PathStrokeType (4.0f));
            g.setColour (colours::text);
            g.strokePath (totalCurve, juce::PathStrokeType (2.0f));
        }

        // ---- crossover line
        {
            const float dash[] = { 4.0f, 4.0f };
            g.setColour (colours::text.withAlpha (0.35f));
            g.drawDashedLine ({ xx, plot.getY() + 14.0f, xx, plot.getBottom() }, dash, 2, 1.0f);
        }

        // ---- nodes
        for (int i = 0; i < numNodes(); ++i)
        {
            const auto& n = nodes[(size_t) i];
            const bool enabled = n.enableId.isEmpty() || param (n.enableId) > 0.5f;
            if (! enabled && n.kind != Kind::master) continue;

            const auto pos = nodePosition (i);
            const bool hot = i == hovered || i == dragging || i == selected;
            const auto col = enabled ? n.colour : n.colour.withAlpha (0.35f);

            if (n.kind == Kind::xover)
            {
                auto tab = juce::Rectangle<float> (64.0f, 15.0f).withCentre (pos);
                g.setColour (hot ? colours::text : colours::panelEdge.brighter (0.3f));
                g.fillRoundedRectangle (tab, 3.0f);
                g.setColour (colours::background);
                g.setFont (font (10.0f, true));
                g.drawText ("X " + juce::String (juce::roundToInt (xover)) + " Hz", tab, juce::Justification::centred);
                continue;
            }

            if (n.kind == Kind::hpf || n.kind == Kind::lpf)
            {
                juce::Path tri;
                const float s = hot ? 7.0f : 6.0f;
                const float dir = n.kind == Kind::hpf ? 1.0f : -1.0f;
                tri.addTriangle (pos.x - dir * s, pos.y - s, pos.x - dir * s, pos.y + s, pos.x + dir * s, pos.y);
                g.setColour (col);
                g.fillPath (tri);
                continue;
            }

            // ghost of the set gain when a dynamic note is moving
            if (n.kind == Kind::note && std::abs (param (n.gainId) - nodeGain (i)) > 0.05f)
            {
                const auto ghost = juce::Point<float> (pos.x, yForGain (param (n.gainId)));
                g.setColour (col.withAlpha (0.35f));
                g.drawEllipse (juce::Rectangle<float> (14.0f, 14.0f).withCentre (ghost), 1.0f);
                g.drawLine ({ ghost, pos }, 1.0f);
            }

            const float r = hot ? 9.5f : 8.0f;
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.fillEllipse (juce::Rectangle<float> (r * 2.0f + 3.0f, r * 2.0f + 3.0f).withCentre (pos));
            g.setColour (col);
            g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (pos));
            g.setColour (colours::background);
            g.setFont (font (n.tag.length() > 1 ? 9.0f : 10.5f, true));
            g.drawText (n.tag, juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (pos), juce::Justification::centred);
        }

        // ---- peak note readout (a tuner for the strongest bass fundamental)
        {
            auto box = juce::Rectangle<float> (plot.getRight() - 156.0f, plot.getY() + 6.0f, 150.0f, 38.0f);
            g.setColour (colours::panel.withAlpha (0.85f));
            g.fillRoundedRectangle (box, 4.0f);
            g.setColour (colours::dimText);
            g.setFont (font (9.5f, true));
            g.drawText ("PEAK NOTE", box.reduced (8.0f, 4.0f).removeFromTop (11.0f), juce::Justification::centredLeft);

            auto row = box.reduced (8.0f, 4.0f).withTrimmedTop (12.0f);
            if (shownPeak > 0.0f)
            {
                char name[8];
                noteName (shownPeak, name);
                const double cents = 1200.0 * std::log2 (shownPeak / snapToNote (shownPeak));
                g.setColour (colours::sub);
                g.setFont (font (18.0f, true));
                g.drawText (name, row.removeFromLeft (44.0f), juce::Justification::centredLeft);
                g.setColour (colours::text);
                g.setFont (font (11.0f));
                g.drawText (juce::String (shownPeak, 1) + " Hz  " + (cents >= 0 ? "+" : "") + juce::String (juce::roundToInt (cents)) + "c",
                            row, juce::Justification::centredLeft);
            }
            else
            {
                g.setColour (colours::dimText);
                g.setFont (font (16.0f, true));
                g.drawText ("--", row, juce::Justification::centredLeft);
            }
        }

        // mode tag
        g.setColour (live ? colours::onAir.withAlpha (0.8f) : colours::dimText);
        g.setFont (font (9.5f, true));
        g.drawText (live ? "LIVE CURVE" : "STUDIO CURVE (LINEAR PHASE)",
                    juce::Rectangle<float> (plot.getRight() - 206.0f, plot.getY() + 47.0f, 200.0f, 12.0f), juce::Justification::centredRight);

        if (hovered >= 0)
            drawReadout (g, hovered);
        else if (selected >= 0)
            drawReadout (g, selected);
    }

    void Graph::drawReadout (juce::Graphics& g, int index)
    {
        const auto& n = nodes[(size_t) index];
        const auto pos = nodePosition (index);

        juce::StringArray lines;
        lines.add (n.name);
        lines.add (freqText (nodeFreq (n)));
        if (n.gainId.isNotEmpty())
        {
            const float gdb = nodeGain (index);
            lines.add ((gdb > 0 ? "+" : "") + juce::String (gdb, 1) + " dB   Q " + juce::String (param (n.qId), 1));
        }
        if (n.kind == Kind::note && param (Params::BandIds (Params::sub).harm()) > 0.5f)
            lines.add ("+ 2nd & 3rd harmonics");

        const float w = 150.0f, h = 8.0f + 14.0f * lines.size();
        auto box = juce::Rectangle<float> (w, h).withPosition (pos.x + 14.0f, pos.y - h - 6.0f);
        if (box.getRight() > plot.getRight()) box.setX (pos.x - w - 14.0f);
        if (box.getY() < plot.getY()) box.setY (pos.y + 14.0f);

        g.setColour (colours::background.withAlpha (0.92f));
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (n.colour.withAlpha (0.8f));
        g.drawRoundedRectangle (box, 4.0f, 1.0f);

        auto r = box.reduced (8.0f, 4.0f);
        for (int i = 0; i < lines.size(); ++i)
        {
            g.setColour (i == 0 ? n.colour : colours::text);
            g.setFont (font (i == 0 ? 10.5f : 11.0f, i == 0));
            g.drawText (lines[i], r.removeFromTop (14.0f), juce::Justification::centredLeft);
        }
    }
}
