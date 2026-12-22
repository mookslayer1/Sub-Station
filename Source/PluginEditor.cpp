#include "PluginEditor.h"

// ---------------------------------------------------------------------------
// Version shown in the window, taken from the project VERSION in CMakeLists.txt,
// so it can never go out of date (e.g. "1.6.0" is shown as "v1.6").
#ifndef JucePlugin_VersionString
 #define JucePlugin_VersionString "0.0.0"
#endif
static juce::String sjamVersionText()
{
    auto v = juce::String (JucePlugin_VersionString);
    if (v.retainCharacters (".").length() == 2 && v.endsWith (".0"))
        v = v.dropLastCharacters (2);
    return "v" + v;
}


namespace ui
{
    juce::Font font (float height, bool bold)
    {
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
    }

    static float paramValue (const APVTS& s, const juce::String& id)
    {
        if (auto* p = s.getRawParameterValue (id))
            return p->load();
        return 0.0f;
    }

    //==========================================================================
    LookAndFeel::LookAndFeel()
    {
        setColour (juce::Slider::textBoxTextColourId, colours::text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::Label::textColourId, colours::dimText);
        setColour (juce::TextButton::buttonColourId, colours::well);
        setColour (juce::TextButton::textColourOffId, colours::dimText);
        setColour (juce::TextButton::textColourOnId, colours::background);
    }

    void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                        float startAngle, float endAngle, juce::Slider& s)
    {
        const auto accent = s.findColour (juce::Slider::rotarySliderFillColourId);
        const bool bipolar = (bool) s.getProperties()["bipolar"];

        auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (3.0f);
        const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
        auto r = bounds.withSizeKeepingCentre (size, size);
        const auto c = r.getCentre();
        const float radius = size * 0.5f;
        const float arcRadius = radius - 2.0f;
        const float angle = startAngle + pos * (endAngle - startAngle);

        // track
        juce::Path track;
        track.addCentredArc (c.x, c.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
        g.setColour (colours::well.brighter (0.15f));
        g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // value arc
        const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, arcRadius, arcRadius, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (s.isEnabled() ? accent : accent.withAlpha (0.3f));
        g.strokePath (arc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // knob body
        const auto body = r.reduced (radius * 0.28f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3d44), body.getX(), body.getY(),
                                                 juce::Colour (0xff1c1d21), body.getRight(), body.getBottom(), false));
        g.fillEllipse (body);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawEllipse (body, 1.0f);

        // pointer
        const float pr = body.getWidth() * 0.5f;
        juce::Line<float> pointer (c.getPointOnCircumference (pr * 0.25f, angle), c.getPointOnCircumference (pr * 0.9f, angle));
        g.setColour (colours::text);
        g.drawLine (pointer, 2.0f);
    }

    void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool highlighted, bool down)
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const auto accent = b.findColour (juce::TextButton::buttonOnColourId);
        auto fill = b.getToggleState() ? accent : colours::well;
        if (highlighted) fill = fill.brighter (0.08f);
        if (down)        fill = fill.darker (0.15f);

        g.setColour (fill);
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (b.getToggleState() ? accent.brighter (0.3f) : colours::panelEdge);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
    }

    juce::Font LookAndFeel::getTextButtonFont (juce::TextButton&, int height)
    {
        return font (juce::jmin (12.0f, height * 0.6f), true);
    }

    juce::Label* LookAndFeel::createSliderTextBox (juce::Slider& s)
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (font (11.0f));
        l->setJustificationType (juce::Justification::centred);
        return l;
    }

    juce::Font LookAndFeel::getLabelFont (juce::Label& l)
    {
        return l.getFont();
    }

    //==========================================================================
    Knob::Knob (APVTS& s, const juce::String& id, const juce::String& name, juce::Colour accent, bool bipolar)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 15);
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        slider.setColour (juce::Slider::textBoxTextColourId, colours::text);
        slider.getProperties().set ("bipolar", bipolar);
        slider.setPopupDisplayEnabled (false, false, nullptr);
        addAndMakeVisible (slider);

        caption.setText (name, juce::dontSendNotification);
        caption.setFont (font (10.5f, true));
        caption.setJustificationType (juce::Justification::centred);
        caption.setColour (juce::Label::textColourId, colours::dimText);
        caption.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (caption);

        attachment = std::make_unique<APVTS::SliderAttachment> (s, id, slider);
    }

    void Knob::resized()
    {
        auto r = getLocalBounds();
        caption.setBounds (r.removeFromTop (13));
        slider.setBounds (r);
    }

    //==========================================================================
    Toggle::Toggle (APVTS& s, const juce::String& id, const juce::String& buttonText, juce::Colour accent)
        : juce::TextButton (buttonText)
    {
        setClickingTogglesState (true);
        setColour (juce::TextButton::buttonOnColourId, accent);
        attachment = std::make_unique<APVTS::ButtonAttachment> (s, id, *this);
    }

    //==========================================================================
    Segmented::Segmented (APVTS& s, const juce::String& id, juce::StringArray l, juce::Colour a)
        : labels (std::move (l)), accent (a)
    {
        auto* param = s.getParameter (id);
        jassert (param != nullptr);
        attachment = std::make_unique<juce::ParameterAttachment> (*param, [this] (float v)
        {
            index = juce::roundToInt (v);
            repaint();
            if (onChange) onChange();
        });
        attachment->sendInitialUpdate();
    }

    void Segmented::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        const float segW = r.getWidth() / (float) labels.size();

        g.setColour (colours::well);
        g.fillRoundedRectangle (r, 3.0f);

        for (int i = 0; i < labels.size(); ++i)
        {
            auto seg = juce::Rectangle<float> (r.getX() + segW * i, r.getY(), segW, r.getHeight()).reduced (1.0f);
            const bool sel = i == index;
            if (sel)
            {
                g.setColour (isEnabled() ? accent : accent.withAlpha (0.35f));
                g.fillRoundedRectangle (seg, 2.5f);
            }
            g.setColour (sel ? colours::background : colours::dimText);
            g.setFont (font (juce::jmin (11.0f, r.getHeight() * 0.62f), true));
            g.drawText (labels[i], seg, juce::Justification::centred);
        }

        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
    }

    void Segmented::mouseDown (const juce::MouseEvent& e)
    {
        const int i = juce::jlimit (0, labels.size() - 1, (int) (e.position.x / (getWidth() / (float) labels.size())));
        attachment->setValueAsCompleteGesture ((float) i);
    }

    //==========================================================================
    OnAirButton::OnAirButton (APVTS& s)
    {
        auto* param = s.getParameter (Params::onAir);
        jassert (param != nullptr);
        attachment = std::make_unique<juce::ParameterAttachment> (*param, [this] (float v)
        {
            lit = v > 0.5f;
            startTimerHz (60);
        });
        attachment->sendInitialUpdate();
        glow = lit ? 1.0f : 0.0f;
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("ON AIR: low-latency live engine. Off: studio quality (linear-phase crossover, 8x oversampling).");
    }

    void OnAirButton::timerCallback()
    {
        const float target = lit ? 1.0f : 0.0f;
        glow += (target - glow) * (lit ? 0.22f : 0.12f);   // lamps warm up fast, cool down slowly
        if (std::abs (target - glow) < 0.005f) { glow = target; stopTimer(); }
        repaint();
    }

    void OnAirButton::mouseDown (const juce::MouseEvent&)
    {
        attachment->setValueAsCompleteGesture (lit ? 0.0f : 1.0f);
    }

    void OnAirButton::paint (juce::Graphics& g)
    {
        auto housing = getLocalBounds().toFloat().reduced (10.0f, 8.0f);
        auto face = housing.reduced (5.0f);

        // bloom around the housing when lit
        for (int k = 6; k > 0; --k)
        {
            g.setColour (colours::onAir.withAlpha (0.045f * glow));
            g.fillRoundedRectangle (housing.expanded ((float) k * 1.6f), 9.0f + k * 1.6f);
        }

        // metal housing
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2b2f), housing.getX(), housing.getY(),
                                                 juce::Colour (0xff0b0b0d), housing.getX(), housing.getBottom(), false));
        g.fillRoundedRectangle (housing, 8.0f);
        g.setColour (juce::Colours::black);
        g.drawRoundedRectangle (housing, 8.0f, 1.2f);

        // lamp face: dark ruby glass when off, blazing red when on
        const auto offTop = juce::Colour (0xff3b1311), offBottom = juce::Colour (0xff1f0908);
        const auto onTop  = juce::Colour (0xffff5a40), onBottom  = juce::Colour (0xffc1120c);
        g.setGradientFill (juce::ColourGradient (offTop.interpolatedWith (onTop, glow), face.getX(), face.getY(),
                                                 offBottom.interpolatedWith (onBottom, glow), face.getX(), face.getBottom(), false));
        g.fillRoundedRectangle (face, 5.0f);

        // hot centre of the bulb
        if (glow > 0.01f)
        {
            juce::ColourGradient hot (juce::Colour (0xffffb08a).withAlpha (0.55f * glow), face.getCentreX(), face.getCentreY(),
                                      juce::Colours::transparentBlack, face.getCentreX(), face.getY() - face.getHeight() * 0.2f, true);
            g.setGradientFill (hot);
            g.fillRoundedRectangle (face, 5.0f);
        }

        // lettering
        const auto letters = juce::Colour (0xff5e2622).interpolatedWith (juce::Colour (0xfffff4e6), glow);
        g.setFont (font (face.getHeight() * 0.56f, true).withExtraKerningFactor (0.12f));
        if (glow > 0.01f)
        {
            g.setColour (juce::Colour (0xffffd0b0).withAlpha (0.35f * glow));
            for (auto off : { juce::Point<float> (-1, 0), { 1, 0 }, { 0, -1 }, { 0, 1 } })
                g.drawText ("ON AIR", face.translated (off.x, off.y), juce::Justification::centred);
        }
        g.setColour (letters);
        g.drawText ("ON AIR", face, juce::Justification::centred);

        // glass highlight
        g.setColour (juce::Colours::white.withAlpha (hover ? 0.12f : 0.07f));
        g.fillRoundedRectangle (face.withHeight (face.getHeight() * 0.42f).reduced (3.0f, 2.0f), 4.0f);
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.drawRoundedRectangle (face, 5.0f, 1.5f);
    }

    //==========================================================================
    void Meter::setValue (float v)
    {
        if (std::abs (v - value) > 0.01f) { value = v; repaint(); }
    }

    void Meter::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::well);
        g.fillRoundedRectangle (r, 2.0f);

        auto inner = r.reduced (2.0f);
        if (mode == gainReduction)
        {
            const float frac = juce::jlimit (0.0f, 1.0f, value / 20.0f);
            g.setColour (colour);
            g.fillRect (inner.withHeight (inner.getHeight() * frac));
        }
        else
        {
            const float db = sjam::gainToDb (value);
            const float frac = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f);
            auto bar = inner.withTrimmedTop (inner.getHeight() * (1.0f - frac));
            g.setColour (db > -0.5f ? colours::onAir : colour);
            g.fillRect (bar);
        }
    }

    //==========================================================================
    void Section::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (colours::panelEdge);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);

        g.setColour (active ? accent : colours::dimText);
        g.setFont (font (12.0f, true).withExtraKerningFactor (0.1f));
        g.drawText (title, r.reduced (10.0f, 6.0f).withHeight (16.0f), juce::Justification::centredLeft);
    }

    //==========================================================================
    BandStrip::BandStrip (APVTS& s, Params::Band b)
        : state (s), which (b), ids (b),
          accent (b == Params::sub ? colours::sub : colours::mid),
          channel (b == Params::sub ? "SUB" : "MID", accent),
          filters ("FILTERS", accent),
          eq (b == Params::sub ? "NOTES" : "OVERTONES", accent),
          comp ("COMP", accent),
          drive ("DRIVE", accent)
    {
        for (auto* sec : { &channel, &filters, &eq, &comp, &drive })
            addAndMakeVisible (sec);

        const bool isSub = b == Params::sub;

        // channel
        level     = &make<Knob> (channel, s, ids.level(), "LEVEL", accent, true);
        polarity  = &make<Toggle> (channel, s, ids.polarity(), juce::String::fromUTF8 ("\xc3\x98"), accent);
        solo      = &make<Toggle> (channel, s, ids.solo(), "S", juce::Colour (0xffe8c547));
        mute      = &make<Toggle> (channel, s, ids.mute(), "M", juce::Colour (0xffd94a4a));
        bandMeter = &make<Meter> (channel, Meter::level, accent);
        polarity->setTooltip ("Polarity invert");

        // filters
        hpfOn    = &make<Toggle> (filters, s, ids.hpfOn(), "HPF", accent);
        hpfFreq  = &make<Knob> (filters, s, ids.hpfFreq(), "FREQ", accent);
        hpfSlope = &make<Knob> (filters, s, ids.hpfSlope(), "dB/OCT", accent);   // stepped: 6 12 18 24 48 72
        lpfOn    = &make<Toggle> (filters, s, ids.lpfOn(), "LPF", accent);
        lpfFreq  = &make<Knob> (filters, s, ids.lpfFreq(), "FREQ", accent);
        lpfSlope = &make<Knob> (filters, s, ids.lpfSlope(), "dB/OCT", accent);

        // EQ
        for (int i = 0; i < Params::numBandEqs; ++i)
        {
            eqFreq[i] = &make<Knob> (eq, s, ids.eqFreq (i), (isSub ? "NOTE " : "BELL ") + juce::String (i + 1), accent);
            eqGain[i] = &make<Knob> (eq, s, ids.eqGain (i), "GAIN", accent, true);
            eqQ[i]    = &make<Knob> (eq, s, ids.eqQ (i), "Q", accent);

            if (isSub)
            {
                eqThr[i] = &make<Knob> (eq, s, ids.eqThr (i), "THRESH", accent);
                eqDyn[i] = &make<Toggle> (eq, s, ids.eqDyn (i), "DYN", accent);
                eqDyn[i]->setTooltip ("Dynamic: only cut when this note rings over the threshold");
                eqLive[i] = &make<juce::Label> (eq);
                eqLive[i]->setFont (font (10.5f));
                eqLive[i]->setJustificationType (juce::Justification::centred);
                eqLive[i]->setColour (juce::Label::textColourId, accent);
            }
        }

        if (isSub)
        {
            snap = &make<Toggle> (eq, s, ids.snap(), "SNAP", accent);
            snap->setTooltip ("Snap the note frequencies to the nearest musical pitch");
            harm = &make<Toggle> (eq, s, ids.harm(), "HARM", accent);
            harm->setTooltip ("Apply each note's move to its 2nd and 3rd harmonics too (70% / 50% depth) - "
                              "the part of a bass note you actually hear on headphones and small speakers");
        }

        // comp
        compOn      = &make<Toggle> (comp, s, ids.compOn(), "ON", accent);
        compType    = &make<Segmented> (comp, s, ids.compType(), Params::compTypeNames, accent);
        compAmount  = &make<Knob> (comp, s, ids.compAmount(), "PEAK RED", accent);
        compGain    = &make<Knob> (comp, s, ids.compGain(), "GAIN", accent, false);
        compMix     = &make<Knob> (comp, s, ids.compMix(), "MIX", accent);
        compAttack  = &make<Knob> (comp, s, ids.compAttack(), "ATTACK", accent);
        compRelease = &make<Knob> (comp, s, ids.compRelease(), "RELEASE", accent);
        compRatio   = &make<Segmented> (comp, s, ids.compRatio(), Params::ratioNames, accent);
        compLimit   = &make<Toggle> (comp, s, ids.compLimit(), "LIMIT", accent);
        grMeter     = &make<Meter> (comp, Meter::gainReduction, accent);
        compType->onChange = [this] { resized(); };

        // drive
        satOn    = &make<Toggle> (drive, s, ids.satOn(), "ON", accent);
        satType  = &make<Segmented> (drive, s, ids.satType(), Params::satTypeNames, accent);
        satDrive = &make<Knob> (drive, s, ids.satDrive(), "DRIVE", accent);
        satMix   = &make<Knob> (drive, s, ids.satMix(), "MIX", accent);
    }

    void BandStrip::paint (juce::Graphics&) {}

    void BandStrip::resized()
    {
        auto r = getLocalBounds();
        const int gap = 6;
        const bool isSub = which == Params::sub;

        channel.setBounds (r.removeFromLeft (112)); r.removeFromLeft (gap);
        filters.setBounds (r.removeFromLeft (196)); r.removeFromLeft (gap);
        drive.setBounds   (r.removeFromRight (168)); r.removeFromRight (gap);
        comp.setBounds    (r.removeFromRight (352)); r.removeFromRight (gap);
        eq.setBounds      (r);

        const int knobW = 60, knobH = 86;

        auto rows = [] (juce::Rectangle<int> c, int& h) { h = c.getHeight() / 2; return c; };

        // ---- channel
        {
            auto c = channel.content();
            bandMeter->setBounds (c.removeFromRight (8));
            c.removeFromRight (4);
            int h; rows (c, h);
            level->setBounds (c.removeFromTop (h).withSizeKeepingCentre (knobW + 10, knobH));
            auto buttons = c.withSizeKeepingCentre (c.getWidth(), 24);
            const int bw = (buttons.getWidth() - 8) / 3;
            polarity->setBounds (buttons.removeFromLeft (bw)); buttons.removeFromLeft (4);
            solo->setBounds (buttons.removeFromLeft (bw));     buttons.removeFromLeft (4);
            mute->setBounds (buttons);
        }

        // ---- filters
        {
            auto c = filters.content();
            int h; rows (c, h);
            auto layoutRow = [&] (juce::Rectangle<int> row, Toggle* t, Knob* k, Knob* sg)
            {
                t->setBounds (row.removeFromLeft (44).withSizeKeepingCentre (44, 22));
                row.removeFromLeft (4);
                k->setBounds (row.removeFromLeft (knobW + 10).withSizeKeepingCentre (knobW + 10, knobH));
                row.removeFromLeft (4);
                sg->setBounds (row.withSizeKeepingCentre (row.getWidth(), knobH));
            };
            layoutRow (c.removeFromTop (h), hpfOn, hpfFreq, hpfSlope);
            layoutRow (c, lpfOn, lpfFreq, lpfSlope);
        }

        // ---- EQ
        {
            if (snap != nullptr)
            {
                snap->setBounds (eq.getWidth() - 8 - 50, 6, 50, 18);
                harm->setBounds (eq.getWidth() - 8 - 50 - 6 - 50, 6, 50, 18);
            }

            auto c = eq.content();
            int h; rows (c, h);

            for (int i = 0; i < Params::numBandEqs; ++i)
            {
                auto row = (i == 0 ? c.removeFromTop (h) : c);
                if (! isSub)
                    row = row.withSizeKeepingCentre (3 * (knobW + 22), row.getHeight());

                eqFreq[i]->setBounds (row.removeFromLeft (knobW + 22).withSizeKeepingCentre (knobW + 22, knobH));
                eqGain[i]->setBounds (row.removeFromLeft (knobW + (isSub ? 4 : 22)).withSizeKeepingCentre (knobW, knobH));
                eqQ[i]->setBounds    (row.removeFromLeft (knobW + (isSub ? 4 : 22)).withSizeKeepingCentre (knobW, knobH));

                if (isSub)
                {
                    eqThr[i]->setBounds (row.removeFromLeft (knobW + 4).withSizeKeepingCentre (knobW, knobH));
                    auto dynArea = row.withSizeKeepingCentre (juce::jmin (row.getWidth(), 56), 44);
                    eqDyn[i]->setBounds (dynArea.removeFromTop (22));
                    eqLive[i]->setBounds (dynArea);
                }
            }
        }

        // ---- comp
        {
            const bool fet = compType->getIndex() == Params::fet;
            compOn->setBounds (comp.getWidth() - 8 - 40 - 6 - 96, 6, 40, 18);
            compType->setBounds (comp.getWidth() - 8 - 96, 6, 96, 18);

            auto c = comp.content();
            grMeter->setBounds (c.removeFromRight (12));
            c.removeFromRight (6);
            int h; rows (c, h);

            auto top = c.removeFromTop (h);
            const int third = top.getWidth() / 3;
            compAmount->setBounds (top.removeFromLeft (third).withSizeKeepingCentre (knobW + 10, knobH));
            compGain->setBounds   (top.removeFromLeft (third).withSizeKeepingCentre (knobW + 10, knobH));
            compMix->setBounds    (top.withSizeKeepingCentre (knobW + 10, knobH));

            compAttack->setVisible (fet);
            compRelease->setVisible (fet);
            compRatio->setVisible (fet);
            compLimit->setVisible (! fet);

            if (fet)
            {
                auto bottom = c;
                compAttack->setBounds  (bottom.removeFromLeft (78).withSizeKeepingCentre (knobW + 10, knobH));
                compRelease->setBounds (bottom.removeFromLeft (78).withSizeKeepingCentre (knobW + 10, knobH));
                bottom.removeFromLeft (6);
                compRatio->setBounds   (bottom.withSizeKeepingCentre (bottom.getWidth(), 24));
            }
            else
            {
                compLimit->setBounds (c.withSizeKeepingCentre (90, 24));
            }

            compAmount->setCaption (fet ? "INPUT" : "PEAK RED");
            compGain->setCaption (fet ? "OUTPUT" : "GAIN");
        }

        // ---- drive
        {
            satOn->setBounds (drive.getWidth() - 8 - 40, 6, 40, 18);
            auto c = drive.content();
            int h; rows (c, h);
            auto top = c.removeFromTop (h);
            satDrive->setBounds (top.removeFromLeft (top.getWidth() / 2).withSizeKeepingCentre (knobW + 6, knobH));
            satMix->setBounds   (top.withSizeKeepingCentre (knobW + 6, knobH));
            satType->setBounds  (c.withSizeKeepingCentre (c.getWidth() - 10, 24));
        }
    }

    void BandStrip::refresh (const SubStationAudioProcessor& p)
    {
        grMeter->setValue (p.gainReductionDb[which].load());
        bandMeter->setValue (p.bandPeak[which].load());

        filters.setActive (paramValue (state, ids.hpfOn()) > 0.5f || paramValue (state, ids.lpfOn()) > 0.5f);
        comp.setActive (paramValue (state, ids.compOn()) > 0.5f);
        drive.setActive (paramValue (state, ids.satOn()) > 0.5f);

        hpfFreq->setEnabled (paramValue (state, ids.hpfOn()) > 0.5f);
        lpfFreq->setEnabled (paramValue (state, ids.lpfOn()) > 0.5f);
        hpfSlope->setEnabled (paramValue (state, ids.hpfOn()) > 0.5f);
        lpfSlope->setEnabled (paramValue (state, ids.lpfOn()) > 0.5f);

        if (which == Params::sub)
        {
            for (int i = 0; i < Params::numBandEqs; ++i)
            {
                const bool dyn = paramValue (state, ids.eqDyn (i)) > 0.5f;
                eqThr[i]->setEnabled (dyn);
                eqLive[i]->setText (dyn ? juce::String (p.noteGainDb[i].load(), 1) + " dB" : juce::String(),
                                    juce::dontSendNotification);
            }
        }
    }

    //==========================================================================
    MasterStrip::MasterStrip (APVTS& s)
        : state (s), eqSection ("MASTER EQ", colours::master), outSection ("OUT", colours::master)
    {
        addAndMakeVisible (eqSection);
        addAndMakeVisible (outSection);

        on = &make<Toggle> (eqSection, s, Params::masterOn, "ON", colours::master);

        for (int i = 0; i < Params::numMasterBands; ++i)
        {
            freq[i] = &make<Knob> (eqSection, s, Params::masterFreq (i), "FREQ " + juce::String (i + 1), colours::master);
            gain[i] = &make<Knob> (eqSection, s, Params::masterGain (i), "GAIN", colours::master, true);
            q[i]    = &make<Knob> (eqSection, s, Params::masterQ (i), "Q", colours::master);
        }

        lowShelf  = &make<Toggle> (eqSection, s, Params::masterLowShelf, "SHELF", colours::master);
        highShelf = &make<Toggle> (eqSection, s, Params::masterHighShelf, "SHELF", colours::master);

        outMeter = &make<Meter> (outSection, Meter::level, colours::master);
    }

    void MasterStrip::paint (juce::Graphics&) {}

    void MasterStrip::resized()
    {
        auto r = getLocalBounds();
        outSection.setBounds (r.removeFromRight (60));
        r.removeFromRight (6);
        eqSection.setBounds (r);

        on->setBounds (eqSection.getWidth() - 8 - 40, 6, 40, 18);

        auto c = eqSection.content();
        const int bandW = c.getWidth() / Params::numMasterBands;

        for (int i = 0; i < Params::numMasterBands; ++i)
        {
            auto band = c.removeFromLeft (bandW).reduced (6, 0);
            const bool hasShelf = i == 0 || i == Params::numMasterBands - 1;
            if (hasShelf)
            {
                auto shelf = band.removeFromLeft (50).withSizeKeepingCentre (50, 22);
                (i == 0 ? lowShelf : highShelf)->setBounds (shelf);
            }
            const int w = band.getWidth() / 3;
            freq[i]->setBounds (band.removeFromLeft (w).withSizeKeepingCentre (juce::jmin (w, 72), 86));
            gain[i]->setBounds (band.removeFromLeft (w).withSizeKeepingCentre (juce::jmin (w, 64), 86));
            q[i]->setBounds    (band.withSizeKeepingCentre (juce::jmin (w, 64), 86));
        }

        outMeter->setBounds (outSection.content().withSizeKeepingCentre (14, outSection.content().getHeight()));
    }

    void MasterStrip::refresh (const SubStationAudioProcessor& p)
    {
        eqSection.setActive (paramValue (state, Params::masterOn) > 0.5f);
        outMeter->setValue (p.outputPeak.load());
    }
}

//==============================================================================
SubStationAudioProcessorEditor::Content::Content (SubStationAudioProcessor& p)
    : graph (p),
      proc (p),
      presetBar (p, "Sub Station"),
      input     (p.apvts, Params::inGain,  "INPUT",     ui::colours::master, true),
      crossover (p.apvts, Params::xover,   "CROSSOVER", ui::colours::sub),
      output    (p.apvts, Params::outGain, "OUTPUT",    ui::colours::master, true),
      onAir     (p.apvts),
      subStrip  (p.apvts, Params::sub),
      midStrip  (p.apvts, Params::mid),
      master    (p.apvts)
{
    addAndMakeVisible (presetBar);
    for (auto* c : std::initializer_list<juce::Component*> { &graph, &input, &crossover, &output, &onAir, &latency, &subStrip, &midStrip, &master })
        addAndMakeVisible (c);

    latency.setFont (ui::font (11.0f, true));
    latency.setJustificationType (juce::Justification::centred);
    latency.setColour (juce::Label::textColourId, ui::colours::dimText);
}

void SubStationAudioProcessorEditor::Content::paint (juce::Graphics& g)
{
    g.fillAll (ui::colours::background);

    // header
    auto header = getLocalBounds().removeFromTop (92).reduced (18, 10);
    g.setColour (ui::colours::text);
    g.setFont (ui::font (34.0f, true).withExtraKerningFactor (0.06f));
    g.drawText ("SUB STATION", header.removeFromTop (44), juce::Justification::bottomLeft);
    g.setColour (ui::colours::dimText);
    g.setFont (ui::font (11.5f, true).withExtraKerningFactor (0.2f));
    g.drawText ("SJAM AUDIO  -  TWO-BAND BASS STRIP  -  " + sjamVersionText(), header.removeFromTop (20), juce::Justification::centredLeft);

    // a hairline under the header
    g.setColour (ui::colours::panelEdge);
    g.drawHorizontalLine (92, 12.0f, (float) getWidth() - 12.0f);
}

void SubStationAudioProcessorEditor::Content::resized()
{
    auto r = getLocalBounds();
    auto header = r.removeFromTop (92);

    // presets: their own row just under the header line
    {
        auto row = r.removeFromTop (36).reduced (12, 0).withTrimmedTop (7);
        presetBar.setBounds (row.removeFromLeft (380));
    }

    auto lamp = header.removeFromRight (250).reduced (10, 0);
    onAir.setBounds (lamp.removeFromTop (70).withSizeKeepingCentre (220, 70));
    latency.setBounds (lamp.removeFromTop (18));

    auto knobs = header.withSizeKeepingCentre (3 * 86, 86).translated (40, 0);
    input.setBounds (knobs.removeFromLeft (86).reduced (6, 0));
    crossover.setBounds (knobs.removeFromLeft (86).reduced (2, 0));
    output.setBounds (knobs.reduced (6, 0));

    r = r.reduced (12, 0);
    r.removeFromTop (10);
    graph.setBounds (r.removeFromTop (240));
    r.removeFromTop (8);
    subStrip.setBounds (r.removeFromTop (232));
    r.removeFromTop (8);
    midStrip.setBounds (r.removeFromTop (232));
    r.removeFromTop (8);
    master.setBounds (r.removeFromTop (150));
}

void SubStationAudioProcessorEditor::Content::refresh()
{
    const bool live = onAir.isLit();
    latency.setText ((live ? "LIVE  -  " : "STUDIO  -  ") + juce::String (proc.latencyMs.load(), 1) + " ms latency",
                     juce::dontSendNotification);
    latency.setColour (juce::Label::textColourId, live ? ui::colours::onAir.brighter (0.3f) : ui::colours::dimText);

    subStrip.refresh (proc);
    midStrip.refresh (proc);
    master.refresh (proc);
    graph.refresh();
}

//==============================================================================
SubStationAudioProcessorEditor::SubStationAudioProcessorEditor (SubStationAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p), content (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (content);
    content.setSize (baseWidth, baseHeight);

    setResizable (true, true);
    setResizeLimits (baseWidth * 5 / 10, baseHeight * 5 / 10, baseWidth * 3 / 2, baseHeight * 3 / 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) baseWidth / baseHeight);

    setSize (baseWidth * 8 / 10, baseHeight * 8 / 10);
    startTimerHz (30);

    keyNudge.attachTo (*this);
}

SubStationAudioProcessorEditor::~SubStationAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void SubStationAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (ui::colours::background);
}

void SubStationAudioProcessorEditor::resized()
{
    const float scale = (float) getWidth() / (float) baseWidth;
    content.setTransform (juce::AffineTransform::scale (scale));
}

void SubStationAudioProcessorEditor::timerCallback()
{
    content.refresh();
}
