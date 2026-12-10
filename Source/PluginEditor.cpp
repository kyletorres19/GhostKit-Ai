#include "PluginEditor.h"

using namespace ghostkit;

namespace
{
    bool isAudioFile (const juce::String& path)
    {
        const auto ext = juce::File (path).getFileExtension().toLowerCase();
        return ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac";
    }
}

GhostKitAudioProcessorEditor::GhostKitAudioProcessorEditor (GhostKitAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), advanced (p.apvts), padPanel (p.apvts), midiPanel (p)
{
    setLookAndFeel (&lookAndFeel);

    for (int i = 0; i < numPads; ++i)
    {
        const juce::String id (padIds[i]);

        // On-screen pads talk to the engine directly (channel 16, note = pad index), so they
        // keep working whatever MIDI notes the pads are mapped to.
        pads[(size_t) i] = std::make_unique<DrumPadComponent> (padNames[i]);
        pads[(size_t) i]->onPress = [this, i] (float velocity)
        {
            audioProcessor.keyboardState.noteOn (16, i, velocity / 127.0f);
        };
        pads[(size_t) i]->onRelease = [this, i]
        {
            audioProcessor.keyboardState.noteOff (16, i, 0.0f);
        };
        addAndMakeVisible (*pads[(size_t) i]);

        setupKnob (padKnobs[i][0], "VOL",  id + "_vol");
        setupKnob (padKnobs[i][1], "PAN",  id + "_pan");
        setupKnob (padKnobs[i][2], "TUNE", id + "_tune");

        loadButtons[i].setButtonText ("Load WAV");
        loadButtons[i].onClick = [this, i] { chooseSampleFor (i); };
        addAndMakeVisible (loadButtons[i]);

        clearButtons[i].setButtonText ("Clear");
        clearButtons[i].onClick = [this, i]
        {
            audioProcessor.clearSample (i);
            refreshSampleLabels();
        };
        addAndMakeVisible (clearButtons[i]);

        sampleLabels[i].setJustificationType (juce::Justification::centred);
        sampleLabels[i].setFont (uiFont (12.0f));
        sampleLabels[i].setColour (juce::Label::textColourId, juce::Colour (0xff8a9577));
        addAndMakeVisible (sampleLabels[i]);
    }

    setupKnob (humanizeKnob,   "HUMANIZE",    "humanize");
    setupKnob (ghostLevelKnob, "GHOST LEVEL", "ghostLevel");

    dynamicsBox.addItemList (juce::StringArray { "Linear", "Soft / Expressive", "Punchy" }, 1);
    addAndMakeVisible (dynamicsBox);
    dynamicsAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        audioProcessor.apvts, "dynamics", dynamicsBox);

    dynamicsLabel.setText ("DYNAMICS CURVE", juce::dontSendNotification);
    dynamicsLabel.setJustificationType (juce::Justification::centred);
    dynamicsLabel.setFont (uiFont (13.0f));
    dynamicsLabel.setColour (juce::Label::textColourId, juce::Colour (0xffb8c4a0));
    addAndMakeVisible (dynamicsLabel);

    ghostButton.setTriggeredOnMouseDown (true);
    ghostButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff3f4d33));
    ghostButton.onClick = [this]
    {
        audioProcessor.keyboardState.noteOn (16, numPads, 0.3f);    // velocity is randomised by the engine
        audioProcessor.keyboardState.noteOff (16, numPads, 0.0f);
    };
    addAndMakeVisible (ghostButton);

    // ---- bypass: on/off, same switch as the host's own bypass button ----
    bypassButton.setClickingTogglesState (true);
    bypassButton.setColour (juce::TextButton::buttonColourId,   juce::Colour (0xff2c3526));
    bypassButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffb5523b));
    bypassButton.setColour (juce::TextButton::textColourOnId,   juce::Colours::white);
    addAndMakeVisible (bypassButton);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        audioProcessor.apvts, "bypass", bypassButton);

    // ---- three separate menus: ADVANCED (ghosts / rudiments), SAMPLES (per-pad), MIDI (mapping) ----
    for (auto* b : { &advancedButton, &samplesButton, &midiButton })
    {
        b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2c3526));
        addAndMakeVisible (*b);
    }

    advancedButton.onClick = [this] { togglePanel (advanced); };
    samplesButton.onClick  = [this] { togglePanel (padPanel); };
    midiButton.onClick     = [this] { togglePanel (midiPanel); };

    advanced.onClose   = [this] { advanced.setVisible (false); };
    padPanel.onClose   = [this] { padPanel.setVisible (false); };
    midiPanel.onClose  = [this] { midiPanel.setVisible (false); };

    addChildComponent (advanced);                       // hidden until their button is pressed
    addChildComponent (padPanel);
    addChildComponent (midiPanel);

    refreshSampleLabels();
    setSize (1240, 680);      // 7 columns x 2 rows = 14 pads
    startTimerHz (30);
}

GhostKitAudioProcessorEditor::~GhostKitAudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

void GhostKitAudioProcessorEditor::togglePanel (juce::Component& panel)
{
    const bool show = ! panel.isVisible();

    advanced.setVisible (false);
    padPanel.setVisible (false);
    midiPanel.setVisible (false);

    if (show)
    {
        panel.setVisible (true);
        panel.toFront (false);
    }
}

void GhostKitAudioProcessorEditor::setupKnob (Knob& knob, const juce::String& text, const juce::String& paramID)
{
    knob.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    knob.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 18);
    knob.slider.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xffa9c46c));
    knob.slider.setColour (juce::Slider::thumbColourId,            juce::Colour (0xffd6e4a8));
    knob.slider.setColour (juce::Slider::textBoxTextColourId,      juce::Colours::white);
    knob.slider.setColour (juce::Slider::textBoxOutlineColourId,   juce::Colours::transparentBlack);
    addAndMakeVisible (knob.slider);

    knob.label.setText (text, juce::dontSendNotification);
    knob.label.setJustificationType (juce::Justification::centred);
    knob.label.setFont (uiFont (12.0f));
    knob.label.setColour (juce::Label::textColourId, juce::Colour (0xffb8c4a0));
    addAndMakeVisible (knob.label);

    knob.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        audioProcessor.apvts, paramID, knob.slider);
}

void GhostKitAudioProcessorEditor::layoutKnob (Knob& knob, juce::Rectangle<int> area)
{
    knob.label.setBounds (area.removeFromTop (18));
    knob.slider.setBounds (area);
}

void GhostKitAudioProcessorEditor::timerCallback()
{
    for (size_t i = 0; i < (size_t) numPads; ++i)
    {
        const auto count = audioProcessor.padHitCounter[i].load();

        if (count != lastHit[i])
        {
            lastHit[i] = count;
            flash[i] = 1.0f;
        }
        else
        {
            flash[i] *= 0.82f;
            if (flash[i] < 0.01f)
                flash[i] = 0.0f;
        }

        pads[i]->setFlash (flash[i]);
    }

    const bool bypassed = audioProcessor.apvts.getRawParameterValue ("bypass")->load() > 0.5f;
    if (bypassed != lastBypass)                         // also follows the host's bypass button
    {
        lastBypass = bypassed;
        repaint();
    }
}

void GhostKitAudioProcessorEditor::chooseSampleFor (int pad)
{
    chooser = std::make_unique<juce::FileChooser> (juce::String ("Load a sample for ") + padNames[pad],
                                                   juce::File(), "*.wav;*.aif;*.aiff;*.flac");

    juce::Component::SafePointer<GhostKitAudioProcessorEditor> safeThis (this);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safeThis, pad] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();

        if (safeThis != nullptr && file.existsAsFile())
        {
            safeThis->audioProcessor.loadSample (pad, file);
            safeThis->refreshSampleLabels();
        }
    });
}

void GhostKitAudioProcessorEditor::refreshSampleLabels()
{
    for (int i = 0; i < numPads; ++i)
    {
        const auto path = audioProcessor.getSamplePath (i);
        sampleLabels[i].setText (path.isEmpty() ? juce::String ("Built-in synth")
                                                : juce::File (path).getFileName(),
                                 juce::dontSendNotification);
    }
}

bool GhostKitAudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (isAudioFile (f))
            return true;

    return false;
}

void GhostKitAudioProcessorEditor::filesDropped (const juce::StringArray& files, int x, int y)
{
    if (files.isEmpty() || columnsBounds.isEmpty() || ! isAudioFile (files[0]))
        return;

    const int cols = 7, rows = 2;
    const int colW = juce::jmax (1, columnsBounds.getWidth() / cols);
    const int rowH = juce::jmax (1, columnsBounds.getHeight() / rows);
    const int c = juce::jlimit (0, cols - 1, (x - columnsBounds.getX()) / colW);
    const int r = juce::jlimit (0, rows - 1, (y - columnsBounds.getY()) / rowH);
    const int pad = juce::jlimit (0, numPads - 1, r * cols + c);

    if (audioProcessor.loadSample (pad, juce::File (files[0])))
        refreshSampleLabels();
}

void GhostKitAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1c2119));

    g.setColour (lastBypass ? juce::Colour (0xff6b7260) : juce::Colour (0xffa9c46c));
    g.setFont (uiFont (28.0f));
    g.drawText (lastBypass ? "GHOSTKIT  (BYPASSED)" : "GHOSTKIT",
                juce::Rectangle<int> (16, 16, 300, 40), juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xff8a9577));
    g.setFont (uiFont (12.0f));
    g.drawText ("Drag a WAV onto a pad column to load it", juce::Rectangle<int> (16, 56, 230, 20),
                juce::Justification::centredLeft);
}

void GhostKitAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (16);

    auto header = area.removeFromTop (120);
    auto titleArea = header.removeFromLeft (230);
    bypassButton.setBounds (titleArea.getX(), titleArea.getY() + 76, 104, 30);

    layoutKnob (humanizeKnob,   header.removeFromLeft (110));
    layoutKnob (ghostLevelKnob, header.removeFromLeft (110));

    auto dyn = header.removeFromLeft (190).reduced (8, 22);
    dynamicsLabel.setBounds (dyn.removeFromTop (22));
    dyn.removeFromTop (6);
    dynamicsBox.setBounds (dyn.removeFromTop (28));

    // 2 x 2 button grid: GHOST NOTE | ADVANCED  /  SAMPLES | MIDI
    auto colA = header.removeFromLeft (header.getWidth() / 2);
    auto colB = header;
    ghostButton.setBounds    (colA.removeFromTop (60).reduced (6, 14));
    samplesButton.setBounds  (colA.reduced (6, 14));
    advancedButton.setBounds (colB.removeFromTop (60).reduced (6, 14));
    midiButton.setBounds     (colB.reduced (6, 14));

    area.removeFromTop (8);
    columnsBounds = area;
    auto panelArea = area.withWidth (juce::jmin (area.getWidth(), 928));   // overlay panels keep their 928 px design width
    advanced.setBounds (panelArea);
    padPanel.setBounds (panelArea);
    midiPanel.setBounds (panelArea);

    const int cols = 7, rows = 2;
    const int colW = area.getWidth() / cols;
    const int rowH = area.getHeight() / rows;

    for (int i = 0; i < numPads; ++i)
    {
        const int r = i / cols, c = i % cols;
        auto cell = juce::Rectangle<int> (area.getX() + c * colW, area.getY() + r * rowH, colW, rowH).reduced (6);

        pads[(size_t) i]->setBounds (cell.removeFromTop (84));
        cell.removeFromTop (6);

        auto knobRow = cell.removeFromTop (104);
        const int kw = knobRow.getWidth() / 3;
        for (int k = 0; k < 3; ++k)
            layoutKnob (padKnobs[i][k], knobRow.removeFromLeft (kw));

        cell.removeFromTop (6);

        auto buttons = cell.removeFromTop (26);
        loadButtons[i].setBounds (buttons.removeFromLeft (buttons.getWidth() * 2 / 3).reduced (2));
        clearButtons[i].setBounds (buttons.reduced (2));

        sampleLabels[i].setBounds (cell.removeFromTop (20));
    }
}

//==============================================================================
// Advanced settings overlay
//==============================================================================
AdvancedPanel::AdvancedPanel (juce::AudioProcessorValueTreeState& state) : apvts (state)
{
    const juce::Colour matcha (0xffa9c46c), line (0xff475239), text (0xffe6efd2), label (0xffb8c4a0);

    const char* names[8] = { "GHOST NOTES", "GHOST FREQUENCY", "RUDIMENT SELECTION", "RUDIMENT FEEL",
                             "RUDIMENT SPEED", "MAX GHOSTS / BEAT", "GHOST VELOCITY MIN", "GHOST VELOCITY MAX" };
    for (int i = 0; i < 8; ++i)
    {
        rowLabels[i].setText (names[i], juce::dontSendNotification);
        rowLabels[i].setFont (uiFont (15.0f));
        rowLabels[i].setColour (juce::Label::textColourId, label);
        addAndMakeVisible (rowLabels[i]);
    }

    auto setupSlider = [&] (juce::Slider& sl)
    {
        sl.setSliderStyle (juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 24);
        sl.setColour (juce::Slider::trackColourId, matcha);
        sl.setColour (juce::Slider::backgroundColourId, line);
        sl.setColour (juce::Slider::thumbColourId, juce::Colour (0xffd6e4a8));
        sl.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        sl.setColour (juce::Slider::textBoxOutlineColourId, line);
        addAndMakeVisible (sl);
    };
    setupSlider (freq);  setupSlider (maxGhosts);  setupSlider (velMin);  setupSlider (velMax);

    ghostEnabled.setColour (juce::ToggleButton::tickColourId, matcha);
    ghostEnabled.setColour (juce::ToggleButton::tickDisabledColourId, line);
    addAndMakeVisible (ghostEnabled);

    rudiment.addItemList (juce::StringArray { "Off", "Smart Rudiment", "Flam", "Drag", "Double Stroke", "Paradiddle" }, 1);
    feel.addItemList     (juce::StringArray { "Natural", "Tight", "Loose", "Swung" }, 1);
    speed.addItemList    (juce::StringArray { "Auto", "Slow", "Medium", "Fast" }, 1);
    style.addItemList    (juce::StringArray { "Natural", "Tight", "Loose", "Busy", "Custom" }, 1);
    for (auto* cb : { &rudiment, &feel, &speed, &style })
        addAndMakeVisible (*cb);

    ghostEnabledAtt = std::make_unique<BA> (apvts, "ghostEnabled", ghostEnabled);
    freqAtt      = std::make_unique<SA> (apvts, "ghostFreq", freq);
    maxGhostsAtt = std::make_unique<SA> (apvts, "maxGhosts", maxGhosts);
    velMinAtt    = std::make_unique<SA> (apvts, "ghostVelMin", velMin);
    velMaxAtt    = std::make_unique<SA> (apvts, "ghostVelMax", velMax);
    rudimentAtt  = std::make_unique<CA> (apvts, "rudiment", rudiment);
    feelAtt      = std::make_unique<CA> (apvts, "feel", feel);
    speedAtt     = std::make_unique<CA> (apvts, "speed", speed);
    styleAtt     = std::make_unique<CA> (apvts, "drummerStyle", style);

    styleLabel.setText ("DRUMMER STYLE", juce::dontSendNotification);
    styleLabel.setJustificationType (juce::Justification::centredRight);
    styleLabel.setFont (uiFont (13.0f));
    styleLabel.setColour (juce::Label::textColourId, label);
    addAndMakeVisible (styleLabel);

    resetButton.onClick = [this] { resetDefaults(); };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (resetButton);
    addAndMakeVisible (closeButton);

    infoLabel.setText ("Hover a control to see what it does.", juce::dontSendNotification);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    infoLabel.setFont (uiFont (13.0f));
    infoLabel.setColour (juce::Label::textColourId, juce::Colour (0xffb8c4a0));
    addAndMakeVisible (infoLabel);

    info[&ghostEnabled] = "Adds quiet ghost notes after your snare hits. The GHOST NOTE button and MIDI note 40 keep working either way.";
    info[&freq]         = "How often ghost notes and rudiments are added after a snare hit. 0 = never, 100 = as often as possible.";
    info[&rudiment]     = "Off = ghost notes only. Smart picks a flam, drag, double stroke or paradiddle from how hard you hit. Flams and drags delay the main hit by a few milliseconds.";
    info[&feel]         = "Natural = slight human timing. Tight = precise. Loose = relaxed and sloppy. Swung = shuffled off-beat ghosts.";
    info[&speed]        = "Spacing of rudiment strokes. Auto follows the host tempo; Slow, Medium and Fast use 1/8, 1/16 and 1/32 notes.";
    info[&maxGhosts]    = "Most ghost notes that can be added in one beat after a snare hit.";
    info[&velMin]       = "Quietest ghost note velocity (1-127). Also used by the GHOST NOTE button.";
    info[&velMax]       = "Loudest ghost note velocity (1-127). Also used by the GHOST NOTE button.";
    info[&style]        = "Sets all linked values at once. Editing a linked value switches the style to Custom.";

    // ---- tabs + Floor Tom page ----
    const juce::Colour tabOn (0xff5d7a35);
    const char* tabNames[2] = { "GHOSTS / RUDIMENTS", "FLOOR TOM" };
    for (int i = 0; i < 2; ++i)
    {
        tabButtons[i].setButtonText (tabNames[i]);
        tabButtons[i].setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2c3526));
        tabButtons[i].setColour (juce::TextButton::buttonOnColourId, tabOn);
        tabButtons[i].onClick = [this, i] { showPage (i); };
        addAndMakeVisible (tabButtons[i]);
    }

    const char* fNames[11] = { "PATTERN", "EXPRESSION %", "ACCENT MIN", "ACCENT MAX", "SOFT MIN", "SOFT MAX",
                               "RUDIMENT", "FEEL", "SPEED", "RUDIMENT %", "PULSE STRENGTH" };
    for (int i = 0; i < 11; ++i)
    {
        floorLabels[i].setText (fNames[i], juce::dontSendNotification);
        floorLabels[i].setFont (uiFont (15.0f));
        floorLabels[i].setColour (juce::Label::textColourId, label);
        addAndMakeVisible (floorLabels[i]);
    }

    for (auto* sl : { &floorExpr, &floorAccMin, &floorAccMax, &floorSoftMin, &floorSoftMax, &floorRudPct, &floorPulse })
        setupSlider (*sl);

    for (auto* t : { &floorEnable, &floorProtect })
    {
        t->setColour (juce::ToggleButton::tickColourId, matcha);
        t->setColour (juce::ToggleButton::tickDisabledColourId, line);
        t->setColour (juce::ToggleButton::textColourId, text);
        addAndMakeVisible (*t);
    }

    floorPattern.addItemList (juce::StringArray { "Auto", "Every Hit", "Every 2nd Hit", "Every 4th Hit" }, 1);
    floorRud.addItemList     (juce::StringArray { "None", "Flam", "Drag", "Double Stroke" }, 1);
    floorFeel.addItemList    (juce::StringArray { "Natural", "Tight", "Loose", "Swung" }, 1);
    floorSpeed.addItemList   (juce::StringArray { "Auto", "Slow", "Medium", "Fast" }, 1);
    for (auto* cb : { &floorPattern, &floorRud, &floorFeel, &floorSpeed })
        addAndMakeVisible (*cb);

    floorEnableAtt  = std::make_unique<BA> (apvts, "floorEnabled", floorEnable);
    floorProtectAtt = std::make_unique<BA> (apvts, "floorProtect", floorProtect);
    floorPatternAtt = std::make_unique<CA> (apvts, "floorPattern", floorPattern);
    floorRudAtt     = std::make_unique<CA> (apvts, "floorRud", floorRud);
    floorFeelAtt    = std::make_unique<CA> (apvts, "floorFeel", floorFeel);
    floorSpeedAtt   = std::make_unique<CA> (apvts, "floorSpeed", floorSpeed);
    floorExprAtt    = std::make_unique<SA> (apvts, "floorExpr", floorExpr);
    floorAccMinAtt  = std::make_unique<SA> (apvts, "floorAccMin", floorAccMin);
    floorAccMaxAtt  = std::make_unique<SA> (apvts, "floorAccMax", floorAccMax);
    floorSoftMinAtt = std::make_unique<SA> (apvts, "floorSoftMin", floorSoftMin);
    floorSoftMaxAtt = std::make_unique<SA> (apvts, "floorSoftMax", floorSoftMax);
    floorRudPctAtt  = std::make_unique<SA> (apvts, "floorRudPct", floorRudPct);
    floorPulseAtt   = std::make_unique<SA> (apvts, "floorPulse", floorPulse);

    info[&floorEnable]  = "Turns floor tom expression on. Off = the floor tom plays exactly as you play it.";
    info[&floorProtect] = "Leaves fills alone: no rudiments are added when another tom was hit within half a beat.";
    info[&floorPattern] = "Which floor tom hits may get a rudiment. Auto = any hit (limited by RUDIMENT %), or every hit / 2nd / 4th hit.";
    info[&floorExpr]    = "How strongly the accent and soft ranges below are applied. 0 = off, 100 = full.";
    info[&floorAccMin]  = "Hard hits (velocity 96+) are lifted by at least this much of the way to full velocity.";
    info[&floorAccMax]  = "Hard hits are lifted by at most this much of the way to full velocity.";
    info[&floorSoftMin] = "Soft hits (velocity 64 and below) are pulled down by at least this much (scaled by 50 %).";
    info[&floorSoftMax] = "Soft hits are pulled down by at most this much (scaled by 50 %).";
    info[&floorRud]     = "Adds a flam, drag or double stroke to the floor tom. Flams and drags delay the main hit by a few milliseconds.";
    info[&floorFeel]    = "Natural = slight human timing. Tight = precise. Loose = relaxed. Swung = delayed second stroke.";
    info[&floorSpeed]   = "Spacing of the rudiment strokes. Auto follows the host tempo; Slow, Medium and Fast use 1/8, 1/16 and 1/32 notes.";
    info[&floorRudPct]  = "Chance that an eligible floor tom hit gets the rudiment. 100 = always.";
    info[&floorPulse]   = "How loud the added grace notes and second strokes are compared with the main hit.";

    for (auto& kv : info)
        kv.first->addMouseListener (this, true);

    showPage (0);
}

void AdvancedPanel::resetDefaults()
{
    const std::vector<const char*> ghostIds { "ghostEnabled", "ghostFreq", "maxGhosts", "rudiment", "feel", "speed",
                                              "ghostVelMin", "ghostVelMax", "drummerStyle" };
    const std::vector<const char*> floorIds { "floorEnabled", "floorProtect", "floorPattern", "floorExpr", "floorAccMin",
                                              "floorAccMax", "floorSoftMin", "floorSoftMax", "floorRud", "floorFeel",
                                              "floorSpeed", "floorRudPct", "floorPulse" };

    for (auto* id : (page == 0 ? ghostIds : floorIds))
    {
        if (auto* p = apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            p->endChangeGesture();
        }
    }
}

void AdvancedPanel::showPage (int newPage)
{
    page = newPage;

    for (int i = 0; i < 2; ++i)
        tabButtons[i].setToggleState (i == page, juce::dontSendNotification);

    const bool ghosts = (page == 0);

    for (auto* c : std::initializer_list<juce::Component*> { &ghostEnabled, &freq, &maxGhosts, &velMin, &velMax,
                                                             &rudiment, &feel, &speed })
        c->setVisible (ghosts);
    for (auto& l : rowLabels)
        l.setVisible (ghosts);

    for (auto* c : std::initializer_list<juce::Component*> { &floorEnable, &floorProtect, &floorPattern, &floorRud, &floorFeel,
                                                             &floorSpeed, &floorExpr, &floorAccMin, &floorAccMax,
                                                             &floorSoftMin, &floorSoftMax, &floorRudPct, &floorPulse })
        c->setVisible (! ghosts);
    for (auto& l : floorLabels)
        l.setVisible (! ghosts);

    infoLabel.setText ("Hover a control to see what it does.", juce::dontSendNotification);
    repaint();
}

void AdvancedPanel::mouseEnter (const juce::MouseEvent& e)
{
    auto it = info.find (e.eventComponent);
    if (it != info.end())
        infoLabel.setText (it->second, juce::dontSendNotification);
}

void AdvancedPanel::paint (juce::Graphics& g)
{
    const auto matcha = juce::Colour (0xffa9c46c);
    auto b = getLocalBounds().toFloat().reduced (1.0f);

    g.setColour (juce::Colour (0xff222a1d));
    g.fillRoundedRectangle (b, 12.0f);
    g.setColour (juce::Colour (0xff475239));
    g.drawRoundedRectangle (b, 12.0f, 1.5f);

    g.setColour (juce::Colour (0xffe6efd2));
    g.setFont (uiFont (20.0f));
    g.drawText ("ADVANCED SETTINGS", juce::Rectangle<int> (20, 14, 320, 30), juce::Justification::centredLeft);

    g.setColour (matcha);
    g.setFont (uiFont (12.0f));
    g.drawText ("CONTROL INFO", juce::Rectangle<int> (20, 94, 200, 18), juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xff8a9577));
    g.setFont (uiFont (11.0f));
    g.drawText ("Individual settings are preserved. Editing a linked value makes its macro Custom.",
                juce::Rectangle<int> (20, 488, 888, 20), juce::Justification::centredLeft);
}

void AdvancedPanel::resized()
{
    styleLabel.setBounds (480, 16, 180, 24);
    style.setBounds (670, 14, 238, 28);
    tabButtons[0].setBounds (20, 56, 210, 28);
    tabButtons[1].setBounds (238, 56, 150, 28);

    // floor tom page: two columns
    floorEnable.setBounds  (20, 170, 430, 28);
    floorProtect.setBounds (20, 208, 430, 28);
    {
        juce::Component* left[6] = { &floorPattern, &floorExpr, &floorAccMin, &floorAccMax, &floorSoftMin, &floorSoftMax };
        int ly = 246;
        for (int i = 0; i < 6; ++i)
        {
            floorLabels[i].setBounds (20, ly, 150, 28);
            left[i]->setBounds (175, ly, 275, 28);
            ly += 38;
        }

        juce::Component* right[5] = { &floorRud, &floorFeel, &floorSpeed, &floorRudPct, &floorPulse };
        int ry = 170;
        for (int i = 0; i < 5; ++i)
        {
            floorLabels[6 + i].setBounds (480, ry, 150, 28);
            right[i]->setBounds (635, ry, 273, 28);
            ry += 38;
        }
    }

    resetButton.setBounds (580, 56, 155, 28);
    closeButton.setBounds (745, 56, 163, 28);
    infoLabel.setBounds (20, 114, 888, 40);

    juce::Component* controls[8] = { &ghostEnabled, &freq, &rudiment, &feel, &speed, &maxGhosts, &velMin, &velMax };
    int y = 170;
    for (int i = 0; i < 8; ++i)
    {
        rowLabels[i].setBounds (20, y, 210, 28);
        controls[i]->setBounds (240, y, i == 0 ? 28 : 430, 28);
        y += 38;
    }
}

//==============================================================================
// SAMPLES menu: individual controls per drum sample
//==============================================================================
namespace
{
    // column x positions inside the SAMPLES panel
    constexpr int colMute = 140, colSolo = 198, colDecay = 262, colStart = 408, colTone = 554, colVsens = 700, colChoke = 846;
    constexpr int sliderW = 140, rowsTop = 82, rowStep = 27;
}

PadControlsPanel::PadControlsPanel (juce::AudioProcessorValueTreeState& state) : apvts (state)
{
    const juce::Colour matcha (0xffa9c46c), line (0xff475239), dark (0xff1c2119);

    auto setupSlider = [&] (juce::Slider& sl)
    {
        sl.setSliderStyle (juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 22);
        sl.setColour (juce::Slider::trackColourId, matcha);
        sl.setColour (juce::Slider::backgroundColourId, line);
        sl.setColour (juce::Slider::thumbColourId, juce::Colour (0xffd6e4a8));
        sl.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        sl.setColour (juce::Slider::textBoxOutlineColourId, line);
        addAndMakeVisible (sl);
    };

    for (int i = 0; i < numPads; ++i)
    {
        const juce::String id (padIds[i]);

        muteButtons[i].setButtonText ("MUTE");
        soloButtons[i].setButtonText ("SOLO");
        muteButtons[i].setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffc98a2b));
        soloButtons[i].setColour (juce::TextButton::buttonOnColourId, matcha);

        for (auto* b : { &muteButtons[i], &soloButtons[i] })
        {
            b->setClickingTogglesState (true);
            b->setColour (juce::TextButton::textColourOnId, dark);
            addAndMakeVisible (*b);
        }

        setupSlider (decay[i]);
        setupSlider (start[i]);
        setupSlider (tone[i]);
        setupSlider (vsens[i]);

        choke[i].addItemList (juce::StringArray { "Off", "A", "B", "C", "D" }, 1);
        addAndMakeVisible (choke[i]);

        muteAtt[i]  = std::make_unique<BA> (apvts, id + "_mute",  muteButtons[i]);
        soloAtt[i]  = std::make_unique<BA> (apvts, id + "_solo",  soloButtons[i]);
        decayAtt[i] = std::make_unique<SA> (apvts, id + "_decay", decay[i]);
        startAtt[i] = std::make_unique<SA> (apvts, id + "_start", start[i]);
        toneAtt[i]  = std::make_unique<SA> (apvts, id + "_tone",  tone[i]);
        vsensAtt[i] = std::make_unique<SA> (apvts, id + "_vsens", vsens[i]);
        chokeAtt[i] = std::make_unique<CA> (apvts, id + "_choke", choke[i]);
    }

    resetButton.onClick = [this] { resetDefaults(); };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (resetButton);
    addAndMakeVisible (closeButton);
}

void PadControlsPanel::resetDefaults()
{
    for (int i = 0; i < numPads; ++i)
    {
        const juce::String id (padIds[i]);

        for (auto* suffix : { "_mute", "_solo", "_decay", "_start", "_tone", "_vsens", "_choke" })
        {
            if (auto* p = apvts.getParameter (id + suffix))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->getDefaultValue());
                p->endChangeGesture();
            }
        }
    }
}

void PadControlsPanel::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (1.0f);

    g.setColour (juce::Colour (0xff222a1d));
    g.fillRoundedRectangle (b, 12.0f);
    g.setColour (juce::Colour (0xff475239));
    g.drawRoundedRectangle (b, 12.0f, 1.5f);

    g.setColour (juce::Colour (0xffe6efd2));
    g.setFont (uiFont (20.0f));
    g.drawText ("SAMPLE CONTROLS", juce::Rectangle<int> (20, 14, 320, 30), juce::Justification::centredLeft);

    // column headings
    g.setColour (juce::Colour (0xffa9c46c));
    g.setFont (uiFont (12.0f));
    g.drawText ("PAD",       juce::Rectangle<int> (20, 58, 110, 20), juce::Justification::centredLeft);
    g.drawText ("MUTE / SOLO", juce::Rectangle<int> (colMute, 58, 110, 20), juce::Justification::centredLeft);
    g.drawText ("DECAY",     juce::Rectangle<int> (colDecay, 58, sliderW, 20), juce::Justification::centredLeft);
    g.drawText ("SAMPLE START", juce::Rectangle<int> (colStart, 58, sliderW, 20), juce::Justification::centredLeft);
    g.drawText ("TONE",      juce::Rectangle<int> (colTone, 58, sliderW, 20), juce::Justification::centredLeft);
    g.drawText ("VEL SENS",  juce::Rectangle<int> (colVsens, 58, sliderW, 20), juce::Justification::centredLeft);
    g.drawText ("CHOKE",     juce::Rectangle<int> (colChoke, 58, 62, 20), juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xffb8c4a0));
    g.setFont (uiFont (15.0f));
    for (int i = 0; i < numPads; ++i)
        g.drawText (padNames[i], juce::Rectangle<int> (20, rowsTop + i * rowStep, 118, 26), juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xff8a9577));
    g.setFont (uiFont (11.0f));
    g.drawFittedText ("DECAY shortens the hit (100% = natural tail).  SAMPLE START skips into a loaded WAV.  TONE darkens (below 50%) or brightens (above) the hit.  "
                      "VEL SENS = how much velocity changes level and brightness (0% = every hit plays the same).  "
                      "CHOKE: pads in the same group cut each other off (hi-hats start in group A).  Volume, pan and tune stay on the main screen.",
                      juce::Rectangle<int> (20, 470, 888, 42), juce::Justification::topLeft, 3);
}

void PadControlsPanel::resized()
{
    resetButton.setBounds (560, 14, 175, 28);
    closeButton.setBounds (745, 14, 163, 28);

    for (int i = 0; i < numPads; ++i)
    {
        const int y = rowsTop + i * rowStep;

        muteButtons[i].setBounds (colMute, y, 52, 26);
        soloButtons[i].setBounds (colSolo, y, 52, 26);
        decay[i].setBounds  (colDecay, y, sliderW, 26);
        start[i].setBounds  (colStart, y, sliderW, 26);
        tone[i].setBounds   (colTone,  y, sliderW, 26);
        vsens[i].setBounds  (colVsens, y, sliderW, 26);
        choke[i].setBounds  (colChoke, y, 62, 26);
    }
}

//==============================================================================
// MIDI menu: note map + MIDI learn, channel filter, CC map
//==============================================================================
MidiPanel::MidiPanel (GhostKitAudioProcessor& p) : proc (p)
{
    const juce::Colour matcha (0xffa9c46c), line (0xff475239), label (0xffb8c4a0), dark (0xff1c2119);
    const juce::Colour tabOn (0xff5d7a35), learnOn (0xffc98a2b);

    // ---- header controls ----
    channelLabel.setText ("MIDI CHANNEL", juce::dontSendNotification);
    channelLabel.setJustificationType (juce::Justification::centredRight);
    channelLabel.setFont (uiFont (13.0f));
    channelLabel.setColour (juce::Label::textColourId, label);
    addAndMakeVisible (channelLabel);

    channelBox.addItem ("Omni (all channels)", 1);
    for (int ch = 1; ch <= 16; ++ch)
        channelBox.addItem ("Channel " + juce::String (ch), ch + 1);
    addAndMakeVisible (channelBox);
    channelAtt = std::make_unique<CA> (proc.apvts, "midiChannel", channelBox);

    for (auto* t : { &notesTab, &ccTab })
    {
        t->setColour (juce::TextButton::buttonOnColourId, tabOn);
        t->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        addAndMakeVisible (*t);
    }
    notesTab.onClick = [this] { showPage (0); };
    ccTab.onClick    = [this] { showPage (1); };

    resetButton.onClick = [this]
    {
        if (page == 0) proc.resetNoteMap();
        else           proc.clearAllCcMappings();
    };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (resetButton);
    addAndMakeVisible (closeButton);

    auto setupLearn = [&] (juce::TextButton& b)
    {
        b.setButtonText ("LEARN");
        b.setColour (juce::TextButton::buttonOnColourId, learnOn);
        b.setColour (juce::TextButton::textColourOnId, dark);
    };

    // ---- note page: one row per pad, plus the ghost note ----
    for (int i = 0; i <= numPads; ++i)
    {
        const bool isGhost = (i == numPads);

        noteLabels[i].setText (isGhost ? "GHOST NOTE" : padNames[i], juce::dontSendNotification);
        noteLabels[i].setFont (uiFont (15.0f));
        noteLabels[i].setColour (juce::Label::textColourId, label);
        addAndMakeVisible (noteLabels[i]);

        noteSliders[i].setSliderStyle (juce::Slider::LinearHorizontal);
        noteSliders[i].setTextBoxStyle (juce::Slider::TextBoxRight, false, 96, 24);
        noteSliders[i].setColour (juce::Slider::trackColourId, matcha);
        noteSliders[i].setColour (juce::Slider::backgroundColourId, line);
        noteSliders[i].setColour (juce::Slider::thumbColourId, juce::Colour (0xffd6e4a8));
        noteSliders[i].setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        noteSliders[i].setColour (juce::Slider::textBoxOutlineColourId, line);
        addAndMakeVisible (noteSliders[i]);

        noteAtt[i] = std::make_unique<SA> (proc.apvts,
                                           isGhost ? juce::String ("ghostNoteNum") : juce::String (padIds[i]) + "_note",
                                           noteSliders[i]);

        setupLearn (noteLearn[i]);
        noteLearn[i].onClick = [this, i] { toggleLearn (i); };
        addAndMakeVisible (noteLearn[i]);
    }

    // ---- CC page: scrollable list of every mappable target ----
    for (int k = 0; k < numCcTargets; ++k)
    {
        ccNames[k].setText (ccTargetName (k), juce::dontSendNotification);
        ccNames[k].setFont (uiFont (14.0f));
        ccNames[k].setColour (juce::Label::textColourId, label);
        ccContent.addAndMakeVisible (ccNames[k]);

        ccValues[k].setFont (uiFont (14.0f));
        ccValues[k].setColour (juce::Label::textColourId, juce::Colours::white);
        ccValues[k].setJustificationType (juce::Justification::centred);
        ccContent.addAndMakeVisible (ccValues[k]);

        setupLearn (ccLearn[k]);
        ccLearn[k].onClick = [this, k] { toggleLearn (ccLearnBase + k); };
        ccContent.addAndMakeVisible (ccLearn[k]);

        ccClear[k].setButtonText ("CLEAR");
        ccClear[k].onClick = [this, k] { proc.setCcMapping (k, -1); };
        ccContent.addAndMakeVisible (ccClear[k]);
    }

    ccView.setViewedComponent (&ccContent, false);
    ccView.setScrollBarsShown (true, false);
    addAndMakeVisible (ccView);

    showPage (0);
}

MidiPanel::~MidiPanel()
{
    proc.setLearnTarget (-1);
}

void MidiPanel::visibilityChanged()
{
    if (isVisible())
    {
        startTimerHz (15);
    }
    else
    {
        stopTimer();
        proc.setLearnTarget (-1);
    }
}

void MidiPanel::showPage (int newPage)
{
    page = newPage;
    proc.setLearnTarget (-1);

    notesTab.setToggleState (page == 0, juce::dontSendNotification);
    ccTab.setToggleState    (page == 1, juce::dontSendNotification);
    resetButton.setButtonText (page == 0 ? "RESET NOTES" : "CLEAR ALL CCs");

    for (int i = 0; i <= numPads; ++i)
    {
        noteLabels[i].setVisible (page == 0);
        noteSliders[i].setVisible (page == 0);
        noteLearn[i].setVisible (page == 0);
    }
    ccView.setVisible (page == 1);

    repaint();
}

void MidiPanel::toggleLearn (int target)
{
    proc.setLearnTarget (proc.getLearnTarget() == target ? -1 : target);
}

void MidiPanel::timerCallback()
{
    const int lt = proc.getLearnTarget();

    for (int i = 0; i <= numPads; ++i)
    {
        const bool on = (lt == i);
        noteLearn[i].setToggleState (on, juce::dontSendNotification);
        noteLearn[i].setButtonText (on ? "PLAY A NOTE..." : "LEARN");
    }

    if (page != 1)
        return;

    for (int k = 0; k < numCcTargets; ++k)
    {
        const bool on = (lt == ccLearnBase + k);
        ccLearn[k].setToggleState (on, juce::dontSendNotification);
        ccLearn[k].setButtonText (on ? "MOVE A KNOB..." : "LEARN");

        const int cc = proc.getCcMapping (k);
        ccValues[k].setText (cc < 0 ? juce::String ("-") : "CC " + juce::String (cc), juce::dontSendNotification);
    }
}

void MidiPanel::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (1.0f);

    g.setColour (juce::Colour (0xff222a1d));
    g.fillRoundedRectangle (b, 12.0f);
    g.setColour (juce::Colour (0xff475239));
    g.drawRoundedRectangle (b, 12.0f, 1.5f);

    g.setColour (juce::Colour (0xffe6efd2));
    g.setFont (uiFont (20.0f));
    g.drawText ("MIDI MAPPING", juce::Rectangle<int> (20, 14, 320, 30), juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xff8a9577));
    g.setFont (uiFont (12.0f));
    g.drawText (page == 0 ? "Press LEARN, then play a note on your MIDI keyboard / pads to assign it. The GHOST NOTE adds an automatic ghost hit on the snare."
                          : "Press LEARN, then move a knob or fader on your controller. Target values follow the CC; on / off targets switch on at 64 and above.",
                juce::Rectangle<int> (20, 92, 888, 20), juce::Justification::centredLeft);
}

void MidiPanel::resized()
{
    channelLabel.setBounds (390, 16, 150, 24);
    channelBox.setBounds (550, 14, 358, 28);

    notesTab.setBounds (20, 56, 150, 28);
    ccTab.setBounds (180, 56, 150, 28);
    resetButton.setBounds (560, 56, 175, 28);
    closeButton.setBounds (745, 56, 163, 28);

    const int top = 118, step = 26;
    for (int i = 0; i <= numPads; ++i)
    {
        const int y = top + i * step;
        noteLabels[i].setBounds (20, y, 200, 24);
        noteSliders[i].setBounds (230, y, 450, 24);
        noteLearn[i].setBounds (700, y, 150, 24);
    }

    ccView.setBounds (20, top - 2, 888, getHeight() - top - 12);

    const int rowH = 32, contentW = 870;
    ccContent.setSize (contentW, numCcTargets * rowH);
    for (int k = 0; k < numCcTargets; ++k)
    {
        const int y = k * rowH;
        ccNames[k].setBounds (0, y, 340, 28);
        ccValues[k].setBounds (350, y, 100, 28);
        ccLearn[k].setBounds (470, y, 150, 28);
        ccClear[k].setBounds (630, y, 100, 28);
    }
}
