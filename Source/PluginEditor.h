#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "SjamKeyNudge.h"
#include "SjamPresetBar.h"
#include "Graph.h"

namespace ui
{
    using APVTS = juce::AudioProcessorValueTreeState;

    namespace colours
    {
        const juce::Colour background { 0xff141518 };
        const juce::Colour panel      { 0xff1f2126 };
        const juce::Colour panelEdge  { 0xff2c2f36 };
        const juce::Colour well       { 0xff17181c };
        const juce::Colour text       { 0xffd8d6d0 };
        const juce::Colour dimText    { 0xff7d7f86 };
        const juce::Colour sub        { 0xffff8a2a };   // amber
        const juce::Colour mid        { 0xff35c9b5 };   // teal
        const juce::Colour master     { 0xffc9c3b6 };   // warm white
        const juce::Colour onAir      { 0xffff2a1f };
    }

    juce::Font font (float height, bool bold = false);

    class LookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel();
        void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                               float startAngle, float endAngle, juce::Slider&) override;
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
        juce::Font getTextButtonFont (juce::TextButton&, int height) override;
        juce::Label* createSliderTextBox (juce::Slider&) override;
        juce::Font getLabelFont (juce::Label&) override;
    };

    // ------------------------------------------------------------------ controls
    class Knob : public juce::Component
    {
    public:
        Knob (APVTS&, const juce::String& paramId, const juce::String& name, juce::Colour accent, bool bipolar = false);
        void setCaption (const juce::String& s) { caption.setText (s, juce::dontSendNotification); }
        void resized() override;
        juce::Slider slider;
        juce::Label caption;
    private:
        std::unique_ptr<APVTS::SliderAttachment> attachment;
    };

    /** Latching push button bound to a bool parameter. */
    class Toggle : public juce::TextButton
    {
    public:
        Toggle (APVTS&, const juce::String& paramId, const juce::String& buttonText, juce::Colour accent);
    private:
        std::unique_ptr<APVTS::ButtonAttachment> attachment;
    };

    /** Row of interlocked buttons bound to a choice parameter (think 1176 ratio buttons). */
    class Segmented : public juce::Component
    {
    public:
        Segmented (APVTS&, const juce::String& paramId, juce::StringArray labels, juce::Colour accent);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        int getIndex() const noexcept { return index; }
        std::function<void()> onChange;
    private:
        juce::StringArray labels;
        juce::Colour accent;
        int index = 0;
        std::unique_ptr<juce::ParameterAttachment> attachment;
    };

    /** The radio-station "ON AIR" lamp. Lit = LIVE (low latency); dark = studio quality. */
    class OnAirButton : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
    {
    public:
        explicit OnAirButton (APVTS&);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
        void mouseExit (const juce::MouseEvent&) override  { hover = false; repaint(); }
        bool isLit() const noexcept { return lit; }
    private:
        void timerCallback() override;
        std::unique_ptr<juce::ParameterAttachment> attachment;
        bool lit = true, hover = false;
        float glow = 1.0f;    // animated warm-up / cool-down of the lamp
    };

    class Meter : public juce::Component
    {
    public:
        enum Mode { gainReduction, level };
        Meter (Mode m, juce::Colour c) : mode (m), colour (c) {}
        void setValue (float v);
        void paint (juce::Graphics&) override;
    private:
        Mode mode;
        juce::Colour colour;
        float value = 0.0f;
    };

    // ------------------------------------------------------------------ containers
    /** A titled panel. Children are positioned by the owner. */
    class Section : public juce::Component
    {
    public:
        Section (const juce::String& t, juce::Colour a) : title (t), accent (a) {}
        void paint (juce::Graphics&) override;
        void setActive (bool a) { if (a != active) { active = a; repaint(); } }
        juce::Rectangle<int> content() const { return getLocalBounds().reduced (8).withTrimmedTop (22); }
        juce::String title;
        juce::Colour accent;
    private:
        bool active = true;
    };

    /** One complete band strip: Channel | Filters | EQ | Comp | Drive. */
    class BandStrip : public juce::Component
    {
    public:
        BandStrip (APVTS&, Params::Band);
        void paint (juce::Graphics&) override;
        void resized() override;
        void refresh (const SubStationAudioProcessor&);
    private:
        template <typename T, typename... Args> T& make (juce::Component& parent, Args&&... args)
        {
            auto c = std::make_unique<T> (std::forward<Args> (args)...);
            auto& r = *c; parent.addAndMakeVisible (r); owned.push_back (std::move (c)); return r;
        }

        APVTS& state;
        Params::Band which;
        Params::BandIds ids;
        juce::Colour accent;
        std::vector<std::unique_ptr<juce::Component>> owned;

        Section channel, filters, eq, comp, drive;

        Knob* level = nullptr;
        Toggle *polarity = nullptr, *solo = nullptr, *mute = nullptr;
        Meter* bandMeter = nullptr;

        Toggle *hpfOn = nullptr, *lpfOn = nullptr;
        Knob *hpfFreq = nullptr, *lpfFreq = nullptr;
        Segmented *hpfSlope = nullptr, *lpfSlope = nullptr;

        Knob *eqFreq[Params::numBandEqs] {}, *eqGain[Params::numBandEqs] {}, *eqQ[Params::numBandEqs] {}, *eqThr[Params::numBandEqs] {};
        Toggle *eqDyn[Params::numBandEqs] {}, *snap = nullptr, *harm = nullptr;
        juce::Label* eqLive[Params::numBandEqs] {};

        Toggle* compOn = nullptr;
        Segmented* compType = nullptr;
        Knob *compAmount = nullptr, *compGain = nullptr, *compMix = nullptr, *compAttack = nullptr, *compRelease = nullptr;
        Segmented* compRatio = nullptr;
        Toggle* compLimit = nullptr;
        Meter* grMeter = nullptr;

        Toggle* satOn = nullptr;
        Segmented* satType = nullptr;
        Knob *satDrive = nullptr, *satMix = nullptr;
    };

    class MasterStrip : public juce::Component
    {
    public:
        explicit MasterStrip (APVTS&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void refresh (const SubStationAudioProcessor&);
    private:
        APVTS& state;
        std::vector<std::unique_ptr<juce::Component>> owned;
        template <typename T, typename... Args> T& make (juce::Component& parent, Args&&... args)
        {
            auto c = std::make_unique<T> (std::forward<Args> (args)...);
            auto& r = *c; parent.addAndMakeVisible (r); owned.push_back (std::move (c)); return r;
        }

        Section eqSection;
        Toggle* on = nullptr;
        Toggle *lowShelf = nullptr, *highShelf = nullptr;
        Knob *freq[Params::numMasterBands] {}, *gain[Params::numMasterBands] {}, *q[Params::numMasterBands] {};
        Section outSection;
        Meter* outMeter = nullptr;
    };
}

class SubStationAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SubStationAudioProcessorEditor (SubStationAudioProcessor&);
    ~SubStationAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int baseWidth = 1240, baseHeight = 1024;

    /** Runs one UI refresh (meters, analyser, curves) - the timer does this 30x a second. */
    void tick() { content.refresh(); }
    ui::Graph& getGraph() { return content.graph; }

private:
    void timerCallback() override;

    /** Everything lives in here at a fixed base size and is scaled as one. */
    class Content : public juce::Component
    {
    public:
        explicit Content (SubStationAudioProcessor&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void refresh();
        ui::Graph graph;
    private:
        SubStationAudioProcessor& proc;
        sjam::PresetBar presetBar;
        ui::Knob input, crossover, output;
        ui::OnAirButton onAir;
        juce::Label latency;
        ui::BandStrip subStrip, midStrip;
        ui::MasterStrip master;
    };

    SubStationAudioProcessor& proc;
    ui::LookAndFeel lnf;
    Content content;
    juce::TooltipWindow tooltips { this, 600 };

    // Click a control, then Up / Down nudges it (see SjamKeyNudge.h). Keep this member last.
    sjam::KeyNudge keyNudge;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SubStationAudioProcessorEditor)
};
