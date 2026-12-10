#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <map>

#ifndef GHOSTKIT_HAS_COOLVETICA
 #define GHOSTKIT_HAS_COOLVETICA 0
#endif
#if GHOSTKIT_HAS_COOLVETICA
 #include <BinaryData.h>
#endif

// Coolvetica Regular if the font file was bundled at build time, otherwise the default font
inline juce::Font uiFont (float height)
{
   #if GHOSTKIT_HAS_COOLVETICA
    static const juce::Typeface::Ptr typeface =
        juce::Typeface::createSystemTypefaceFor (GHOSTKIT_FONT_DATA, (size_t) GHOSTKIT_FONT_SIZE);
    if (typeface != nullptr)
        return juce::Font (juce::FontOptions (typeface).withHeight (height));
   #endif
    return juce::Font (juce::FontOptions (height));
}

class GhostKitLookAndFeel : public juce::LookAndFeel_V4
{
public:
    GhostKitLookAndFeel()
    {
        using namespace juce;
        const Colour bg (0xff1c2119), panel (0xff2c3526), line (0xff475239),
                     matcha (0xffa9c46c), text (0xffe6efd2);

        setColour (ComboBox::backgroundColourId, panel);
        setColour (ComboBox::outlineColourId, line);
        setColour (ComboBox::textColourId, text);
        setColour (ComboBox::arrowColourId, matcha);
        setColour (PopupMenu::backgroundColourId, panel);
        setColour (PopupMenu::textColourId, text);
        setColour (PopupMenu::highlightedBackgroundColourId, matcha);
        setColour (PopupMenu::highlightedTextColourId, bg);
        setColour (TextButton::buttonColourId, panel);
        setColour (TextButton::textColourOffId, text);
        setColour (TextButton::textColourOnId, text);
        setColour (Slider::rotarySliderFillColourId, matcha);
        setColour (Slider::rotarySliderOutlineColourId, line);
        setColour (Slider::thumbColourId, Colour (0xffd6e4a8));
        setColour (Label::textColourId, text);
    }

    juce::Font getLabelFont (juce::Label& l) override        { return uiFont (l.getFont().getHeight()); }
    juce::Font getComboBoxFont (juce::ComboBox& b) override  { return uiFont (juce::jmin (16.0f, (float) b.getHeight() * 0.85f)); }
    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return uiFont (juce::jmin (16.0f, (float) h * 0.6f)); }
    juce::Font getPopupMenuFont() override                   { return uiFont (16.0f); }
};

//==============================================================================
// Clickable pad: click the centre for a hard hit, the edge for a soft/ghost hit
class DrumPadComponent : public juce::Component
{
public:
    explicit DrumPadComponent (const juce::String& padName) : name (padName) {}

    std::function<void (float velocity)> onPress;
    std::function<void()> onRelease;

    void setFlash (float newFlash)
    {
        if (newFlash != flash)
        {
            flash = newFlash;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (2.0f);
        const auto base = juce::Colour (0xff2c3526);
        const auto hot  = juce::Colour (0xffa9c46c);

        g.setColour (base.interpolatedWith (hot, flash));
        g.fillRoundedRectangle (b, 12.0f);

        g.setColour (juce::Colour (0xff475239));
        g.drawRoundedRectangle (b, 12.0f, 1.5f);

        g.setColour (flash > 0.5f ? juce::Colours::black : juce::Colour (0xffe6efd2));
        g.setFont (uiFont (16.0f));
        g.drawText (name, getLocalBounds().removeFromTop (getHeight() / 2 + 10), juce::Justification::centred);

        g.setColour (juce::Colour (0xff8a9577));
        g.setFont (uiFont (11.0f));
        g.drawText ("centre = hard  |  edge = ghost",
                    getLocalBounds().removeFromBottom (24), juce::Justification::centred);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto centre = getLocalBounds().toFloat().getCentre();
        const float radius = 0.5f * (float) juce::jmin (getWidth(), getHeight());
        const float t = juce::jlimit (0.0f, 1.0f, e.position.getDistanceFrom (centre) / radius);
        const float velocity = juce::jmap (1.0f - t, 18.0f, 127.0f);

        if (onPress)
            onPress (velocity);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (onRelease)
            onRelease();
    }

private:
    juce::String name;
    float flash = 0.0f;
};

//==============================================================================
// Advanced settings overlay: Ghosts / Rudiments and Floor Tom tabs
class AdvancedPanel : public juce::Component
{
public:
    explicit AdvancedPanel (juce::AudioProcessorValueTreeState& state);

    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override;

private:
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void resetDefaults();
    void showPage (int newPage);                      // 0 = ghosts / rudiments, 1 = floor tom

    int page = 0;
    juce::TextButton tabButtons[2];

    juce::AudioProcessorValueTreeState& apvts;

    // floor tom page
    juce::Label floorLabels[11];
    juce::ToggleButton floorEnable { "Enable floor expression" }, floorProtect { "Protect fills" };
    juce::ComboBox floorPattern, floorRud, floorFeel, floorSpeed;
    juce::Slider floorExpr, floorAccMin, floorAccMax, floorSoftMin, floorSoftMax, floorRudPct, floorPulse;
    std::unique_ptr<BA> floorEnableAtt, floorProtectAtt;
    std::unique_ptr<CA> floorPatternAtt, floorRudAtt, floorFeelAtt, floorSpeedAtt;
    std::unique_ptr<SA> floorExprAtt, floorAccMinAtt, floorAccMaxAtt, floorSoftMinAtt, floorSoftMaxAtt, floorRudPctAtt, floorPulseAtt;

    juce::Label rowLabels[8], styleLabel, infoLabel;
    juce::ToggleButton ghostEnabled;
    juce::Slider freq, maxGhosts, velMin, velMax;
    juce::ComboBox rudiment, feel, speed, style;
    juce::TextButton resetButton { "RESET DEFAULTS" }, closeButton { "CLOSE SETTINGS" };
    std::map<juce::Component*, juce::String> info;

    std::unique_ptr<BA> ghostEnabledAtt;
    std::unique_ptr<SA> freqAtt, maxGhostsAtt, velMinAtt, velMaxAtt;
    std::unique_ptr<CA> rudimentAtt, feelAtt, speedAtt, styleAtt;
};

//==============================================================================
// SAMPLES menu: individual controls for every drum sample / pad
class PadControlsPanel : public juce::Component
{
public:
    explicit PadControlsPanel (juce::AudioProcessorValueTreeState& state);

    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void resetDefaults();

    juce::AudioProcessorValueTreeState& apvts;

    juce::TextButton muteButtons[ghostkit::numPads], soloButtons[ghostkit::numPads];
    juce::Slider decay[ghostkit::numPads], start[ghostkit::numPads], tone[ghostkit::numPads], vsens[ghostkit::numPads];
    juce::ComboBox choke[ghostkit::numPads];
    juce::TextButton resetButton { "RESET SAMPLE CONTROLS" }, closeButton { "CLOSE" };

    std::unique_ptr<BA> muteAtt[ghostkit::numPads], soloAtt[ghostkit::numPads];
    std::unique_ptr<SA> decayAtt[ghostkit::numPads], startAtt[ghostkit::numPads], toneAtt[ghostkit::numPads], vsensAtt[ghostkit::numPads];
    std::unique_ptr<CA> chokeAtt[ghostkit::numPads];
};

//==============================================================================
// MIDI menu: note map (with MIDI learn), channel filter and CC map
class MidiPanel : public juce::Component,
                  private juce::Timer
{
public:
    explicit MidiPanel (GhostKitAudioProcessor& p);
    ~MidiPanel() override;

    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

private:
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    void timerCallback() override;
    void showPage (int newPage);
    void toggleLearn (int target);

    GhostKitAudioProcessor& proc;
    int page = 0;                                     // 0 = note map, 1 = CC map

    juce::TextButton notesTab { "NOTE MAP" }, ccTab { "CC MAP" };
    juce::TextButton resetButton { "RESET NOTES" }, closeButton { "CLOSE" };
    juce::Label channelLabel;
    juce::ComboBox channelBox;

    // note page: one row per pad + the ghost note
    juce::Label noteLabels[ghostkit::numPads + 1];
    juce::Slider noteSliders[ghostkit::numPads + 1];
    juce::TextButton noteLearn[ghostkit::numPads + 1];

    // CC page: one row per target, scrollable
    juce::Viewport ccView;
    juce::Component ccContent;
    juce::Label ccNames[ghostkit::numCcTargets], ccValues[ghostkit::numCcTargets];
    juce::TextButton ccLearn[ghostkit::numCcTargets], ccClear[ghostkit::numCcTargets];

    std::unique_ptr<CA> channelAtt;
    std::unique_ptr<SA> noteAtt[ghostkit::numPads + 1];
};

//==============================================================================
class GhostKitAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     public juce::FileDragAndDropTarget,
                                     private juce::Timer
{
public:
    explicit GhostKitAudioProcessorEditor (GhostKitAudioProcessor&);
    ~GhostKitAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    struct Knob
    {
        juce::Slider slider;
        juce::Label  label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void setupKnob (Knob& knob, const juce::String& text, const juce::String& paramID);
    void layoutKnob (Knob& knob, juce::Rectangle<int> area);
    void timerCallback() override;
    void chooseSampleFor (int pad);
    void refreshSampleLabels();
    void togglePanel (juce::Component& panel);

    GhostKitLookAndFeel lookAndFeel;
    GhostKitAudioProcessor& audioProcessor;
    AdvancedPanel advanced;
    PadControlsPanel padPanel;
    MidiPanel midiPanel;

    std::array<std::unique_ptr<DrumPadComponent>, ghostkit::numPads> pads;
    Knob padKnobs[ghostkit::numPads][3];          // volume, pan, tune
    juce::TextButton loadButtons[ghostkit::numPads], clearButtons[ghostkit::numPads];
    juce::Label sampleLabels[ghostkit::numPads];

    Knob humanizeKnob, ghostLevelKnob;
    juce::ComboBox dynamicsBox;
    juce::Label dynamicsLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> dynamicsAttachment;
    juce::TextButton ghostButton { "GHOST NOTE" };
    juce::TextButton advancedButton { "ADVANCED" };
    juce::TextButton samplesButton { "SAMPLES" };
    juce::TextButton midiButton { "MIDI" };
    juce::TextButton bypassButton { "BYPASS" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;
    bool lastBypass = false;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> columnsBounds;

    std::array<juce::uint32, ghostkit::numPads> lastHit {};
    std::array<float, ghostkit::numPads> flash {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GhostKitAudioProcessorEditor)
};
