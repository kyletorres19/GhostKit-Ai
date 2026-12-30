#include "PluginEditor.h"
#if GHOSTKIT_HAS_COOLVETICA
 #include <BinaryData.h>
#endif

static const juce::Colour bg (0xff121214), card (0xff1d1d21), accent (0xffff8a2a);

GkLook::GkLook()
{
   #if GHOSTKIT_HAS_COOLVETICA
    face = juce::Typeface::createSystemTypefaceFor (GHOSTKIT_FONT_DATA, (size_t) GHOSTKIT_FONT_SIZE);
   #endif
    setColour (juce::Slider::rotarySliderFillColourId, accent);
    setColour (juce::Slider::thumbColourId, juce::Colours::white);
    setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b31));
}

juce::Typeface::Ptr GkLook::getTypefaceForFont (const juce::Font& f)
{
    return face != nullptr ? face : LookAndFeel_V4::getTypefaceForFont (f);
}

PadStrip::PadStrip (GhostKitAudioProcessor& p, int index) : proc (p), pad (index), hit (ghostkit::pads[index].name)
{
    for (auto* b : { &hit, &load, &clear }) addAndMakeVisible (b);
    hit.onClick   = [this] { proc.hitFromUi (pad); };
    clear.onClick = [this] { proc.clearSample (pad); };
    load.onClick  = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load sample", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (fc.getResult().existsAsFile()) proc.loadSample (pad, fc.getResult());
                              });
    };

    const char* suffix[4] = { "_vol", "_pan", "_tune", "_decay" };
    for (int i = 0; i < 4; ++i)
    {
        knobs[i].setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knobs[i].setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        knobs[i].setPopupDisplayEnabled (true, true, nullptr);
        addAndMakeVisible (knobs[i]);
        links[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
                       proc.apvts, juce::String (ghostkit::pads[pad].id) + suffix[i], knobs[i]);
    }
}

void PadStrip::paint (juce::Graphics& g)
{
    g.setColour (card);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
    g.setColour (juce::Colours::grey);
    g.setFont (11.0f);
    const char* labels[4] = { "VOL", "PAN", "TUNE", "DECAY" };
    for (int i = 0; i < 4; ++i)
        g.drawText (labels[i], knobs[i].getX(), knobs[i].getBottom(), knobs[i].getWidth(), 12, juce::Justification::centred);
}

void PadStrip::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto top = r.removeFromTop (28);
    clear.setBounds (top.removeFromRight (26));
    load.setBounds (top.removeFromRight (50).reduced (2, 0));
    hit.setBounds (top);
    r.removeFromBottom (12);
    const int w = r.getWidth() / 4;
    for (auto& k : knobs) k.setBounds (r.removeFromLeft (w));
}

GhostKitAudioProcessorEditor::GhostKitAudioProcessorEditor (GhostKitAudioProcessor& p)
    : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&look);
    ai.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    ai.setTextBoxStyle (juce::Slider::TextBoxRight, false, 60, 22);
    addAndMakeVisible (ai);
    aiLink = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "aiDynamics", ai);
    ai.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + " %"; };
    ai.updateText();
    addAndMakeVisible (status);
    status.setJustificationType (juce::Justification::centredRight);

    for (int i = 0; i < ghostkit::numPads; ++i)
        addAndMakeVisible (strips.add (new PadStrip (proc, i)));

    setSize (1040, 640);
    startTimerHz (10);
}

GhostKitAudioProcessorEditor::~GhostKitAudioProcessorEditor() { setLookAndFeel (nullptr); }

void GhostKitAudioProcessorEditor::timerCallback()
{
    const int src = proc.clockSource.load();
    const juce::String bpm (juce::roundToInt (proc.clockBpm.load()));
    status.setText (src == 1 ? "METRONOME DETECTED  " + bpm + " BPM"
                  : src == 2 ? "HOST TEMPO  " + bpm + " BPM"
                             : juce::String ("WAITING FOR CLICK OR PLAY"), juce::dontSendNotification);
}

void GhostKitAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    g.setColour (juce::Colours::white);
    g.setFont (28.0f);
    g.drawText ("GhostKit", 16, 8, 150, 40, juce::Justification::centredLeft);
    g.setColour (accent);
    g.setFont (14.0f);
    g.drawText ("AI DYNAMICS", 170, 8, 100, 56, juce::Justification::centredRight);
}

void GhostKitAudioProcessorEditor::resized()
{
    ai.setBounds (278, 6, 130, 60);
    status.setBounds (420, 16, getWidth() - 436, 36);

    auto area = getLocalBounds().withTrimmedTop (72).reduced (8);
    const int w = area.getWidth() / 4, h = area.getHeight() / 5;
    for (int i = 0; i < strips.size(); ++i)
        strips[i]->setBounds (area.getX() + (i % 4) * w, area.getY() + (i / 4) * h, w - 6, h - 6);
}
