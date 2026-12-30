#pragma once
#include "PluginProcessor.h"

struct GkLook : juce::LookAndFeel_V4
{
    GkLook();
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    juce::Typeface::Ptr face;
};

struct PadStrip : juce::Component
{
    PadStrip (GhostKitAudioProcessor&, int pad);
    void resized() override;
    void paint (juce::Graphics&) override;

    GhostKitAudioProcessor& proc;
    const int pad;
    juce::TextButton hit, load { "LOAD" }, clear { "X" };
    juce::Slider knobs[4];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> links[4];
    std::unique_ptr<juce::FileChooser> chooser;
};

class GhostKitAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GhostKitAudioProcessorEditor (GhostKitAudioProcessor&);
    ~GhostKitAudioProcessorEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;
    GhostKitAudioProcessor& proc;
    GkLook look;
    juce::Slider ai;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aiLink;
    juce::Label status;
    juce::OwnedArray<PadStrip> strips;
};
