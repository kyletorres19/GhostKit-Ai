#pragma once

#include <JuceHeader.h>

namespace ghostkit
{
    constexpr int numPads   = 14;
    constexpr int numVoices = 16;
    constexpr int ghostNote = 40;                               // default ghost-note trigger (E1, GM numbering)

    constexpr int padNotes[numPads] = { 36, 38, 42, 46, 44, 50, 47, 41, 49, 51, 55, 39, 57, 35 };   // default notes: kick, snare, closed hat, open hat, ride hat, high tom, mid tom, floor tom, crash, ride, splash, low snare, crash 2, kick 2
    inline const char* const padIds[numPads]   = { "kick", "snare", "chat", "ohat", "rhat", "htom", "mtom", "ftom", "crash", "ride", "splash", "lsnare", "crash2", "kick2" };
    inline const char* const padNames[numPads] = { "KICK", "SNARE", "CLOSED HAT", "OPEN HAT", "RIDE HI-HAT", "HIGH TOM", "MID TOM", "FLOOR TOM", "CRASH", "RIDE", "SPLASH", "LOW SNARE", "CRASH 2", "KICK 2" };

    // ---- MIDI CC mapping: 4 global targets + 5 per pad (volume, pan, tune, decay, mute) ----
    constexpr int numCcTargets = 4 + numPads * 5;
    constexpr int ccLearnBase  = 1000;      // learn-target ids >= this mean "learn CC for target (id - base)"

    // Middle C = C3, so 36 = C1 and 40 = E1 (GM numbering)
    inline juce::String midiNoteName (int note)
    {
        static const char* const names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        note = juce::jlimit (0, 127, note);
        return juce::String (names[note % 12]) + juce::String (note / 12 - 2);
    }

    inline juce::String ccTargetId (int k)
    {
        static const char* const globals[4] = { "humanize", "ghostLevel", "ghostFreq", "bypass" };
        static const char* const suffix[5]  = { "_vol", "_pan", "_tune", "_decay", "_mute" };

        if (k < 4)
            return globals[k];

        const int p = (k - 4) / 5, j = (k - 4) % 5;
        return juce::String (padIds[p]) + suffix[j];
    }

    inline juce::String ccTargetName (int k)
    {
        static const char* const globals[4] = { "HUMANIZE", "GHOST LEVEL", "GHOST FREQUENCY", "BYPASS (on / off)" };
        static const char* const suffix[5]  = { "VOLUME", "PAN", "TUNE", "DECAY", "MUTE (on / off)" };

        if (k < 4)
            return globals[k];

        const int p = (k - 4) / 5, j = (k - 4) % 5;
        return juce::String (padNames[p]) + " " + suffix[j];
    }
}

//==============================================================================
struct SampleData
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0;
};

// Everything a voice needs to know about one hit (computed once, at trigger time)
struct HitParams
{
    int   pad       = 0;
    float gain      = 1.0f;
    float cutoffHz  = 18000.0f;
    float semitones = 0.0f;
    float satDrive  = 0.0f;
    float decayAmt  = 1.0f;     // 1 = natural tail, lower = shorter
    float startFrac = 0.0f;     // 0..0.9 of the sample skipped at the start (samples only)
};

//==============================================================================
class DrumVoice
{
public:
    void prepare (double sampleRate) { sr = sampleRate; }

    bool isActive() const noexcept       { return active; }
    bool hasPendingHit() const noexcept  { return hasPending; }
    int  getPad() const noexcept         { return pad; }
    juce::uint32 getOrder() const noexcept { return order; }

    void start (const HitParams& hp, std::shared_ptr<const SampleData> smp, juce::uint32 newOrder);

    // Voice stealing without clicks: fade the old sound out quickly, then start the new hit
    void stealWith (const HitParams& hp, std::shared_ptr<const SampleData> smp, juce::uint32 newOrder);

    // Choke (hi-hats etc.) / bypass: short fade to silence
    void fadeOut (double seconds);

    void render (float& outL, float& outR);

private:
    void  initSynth (float ratio);
    float noise() noexcept;
    float hpCoefFor (float hz) const noexcept;

    double sr = 44100.0;
    bool   active = false;
    int    pad = 0;
    juce::uint32 order = 0;

    // fade (steal / choke) and attack (declick)
    bool  fading = false;
    float fadeGain = 1.0f, fadeStep = 0.0f;
    float attackGain = 0.0f, attackStep = 0.01f;

    bool hasPending = false;
    HitParams pendingParams;
    std::shared_ptr<const SampleData> pendingSample;
    juce::uint32 pendingOrder = 0;

    // common
    float amp = 1.0f;
    float lpCoef = 1.0f, lpZ[2] = { 0.0f, 0.0f };
    bool  useSat = false;
    float satG = 1.0f;
    juce::uint32 rng = 12345u;

    // per-pad decay shaping
    bool  useDecay = false;
    float dEnv = 1.0f, dCoef = 1.0f;

    // sample playback
    std::shared_ptr<const SampleData> sample;
    double pos = 0.0, inc = 1.0;

    // synth
    double ph[6] = {}, phaseInc[6] = {};
    float env1 = 0, env2 = 0, coef1 = 0, coef2 = 0;
    float pitchEnv = 0, pitchCoef = 0, clickEnv = 0, clickCoef = 0;
    float f0 = 50.0f, f1 = 150.0f;
    float hpCoef = 0.5f, hpZ = 0.0f;
    float clickAmt = 0.35f, sqAmt = 0.6f, noiseAmt = 0.35f, pingAmt = 0.0f;
    double pingPhase = 0.0, pingInc = 0.0;
};

//==============================================================================
class GhostKitAudioProcessor : public juce::AudioProcessor,
                               private juce::AudioProcessorValueTreeState::Listener,
                               private juce::AsyncUpdater
{
public:
    GhostKitAudioProcessor();
    ~GhostKitAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    // Makes the host's own bypass button and the BYPASS button in the plugin the same switch
    juce::AudioProcessorParameter* getBypassParameter() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Sample management (message thread only)
    bool loadSample (int pad, const juce::File& file);
    void clearSample (int pad);
    juce::String getSamplePath (int pad) const;

    // MIDI mapping (message thread)
    int  getPadNote (int pad) const noexcept        { return (int) noteParams[(size_t) pad]->load(); }
    int  getGhostNoteNumber() const noexcept        { return (int) ghostNoteParam->load(); }
    void setLearnTarget (int target) noexcept       { learnTarget.store (target); }   // -1 off, 0..numPads-1 pad note, numPads ghost note, ccLearnBase+k CC target
    int  getLearnTarget() const noexcept            { return learnTarget.load(); }
    int  getCcMapping (int k) const noexcept        { return ccMap[(size_t) k].load(); }   // -1 = unmapped
    void setCcMapping (int k, int cc);
    void clearAllCcMappings();
    void resetNoteMap();

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    juce::MidiKeyboardState keyboardState;          // UI pads inject notes through this (channel 16, note = pad index)
    juce::AudioProcessorValueTreeState apvts;
    std::array<std::atomic<juce::uint32>, ghostkit::numPads> padHitCounter;   // UI flash

private:
    struct Scheduled
    {
        bool active = false;
        int pad = 0, velocity = 0, remaining = 0;
        bool ghost = false;
    };

    void scheduleFromMidiNote (int note, int velocity, int delaySamples);   // host MIDI: note map -> pads
    void schedulePad (int pad, int velocity, int delaySamples);
    void scheduleGhostNote (int delaySamples);
    void enqueue (int pad, int velocity, int delaySamples, bool ghost);
    void scheduleSnare (int velocity, int delaySamples);     // snare hit + auto ghosts / rudiments
    void scheduleFloorTom (int velocity, int delaySamples);  // floor tom: expression + optional rudiment
    int  randomGhostVelocity();

    bool tryLearnNote (int note);
    bool tryLearnCc (int cc);
    void loadCcMapFromState();

    // Advanced settings: Drummer Style presets drive the linked values; editing a linked value -> Custom
    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void handleAsyncUpdate() override;
    std::atomic<int>  pendingStyle { -1 };
    std::atomic<bool> pendingCustom { false };
    std::atomic<bool> applyingStyle { false };
    void fire (const Scheduled& s);
    HitParams makeHitParams (int pad, int velocity, bool ghostTrigger);
    float bip() { return random.nextFloat() + random.nextFloat() - 1.0f; }   // triangular, -1..1

    std::array<Scheduled, 64> queue;
    int pendingCount = 0;

    std::array<DrumVoice, ghostkit::numVoices> voices;
    juce::uint32 voiceCounter = 0;

    std::array<std::shared_ptr<const SampleData>, ghostkit::numPads> samples;
    juce::SpinLock sampleLock;
    juce::AudioFormatManager formatManager;
    juce::Random random;

    std::array<juce::SmoothedValue<float>, ghostkit::numPads> padGain, padPan;
    std::array<std::atomic<float>*, ghostkit::numPads> volParams {}, panParams {}, tuneParams {};
    std::array<std::atomic<float>*, ghostkit::numPads> muteParams {}, soloParams {}, decayParams {}, startParams {},
                                                       toneParams {}, vsensParams {}, chokeParams {}, noteParams {};
    std::atomic<float>* humanizeParam   = nullptr;
    std::atomic<float>* dynamicsParam   = nullptr;
    std::atomic<float>* ghostLevelParam = nullptr;

    std::atomic<float>* ghostEnabledParam = nullptr;
    std::atomic<float>* ghostFreqParam    = nullptr;
    std::atomic<float>* maxGhostsParam    = nullptr;
    std::atomic<float>* rudimentParam     = nullptr;
    std::atomic<float>* feelParam         = nullptr;
    std::atomic<float>* speedParam        = nullptr;
    std::atomic<float>* ghostVelMinParam  = nullptr;
    std::atomic<float>* ghostVelMaxParam  = nullptr;
    std::atomic<float>* styleParam        = nullptr;

    // Advanced settings: Floor Tom
    std::atomic<float>* floorEnabledParam = nullptr;
    std::atomic<float>* floorProtectParam = nullptr;
    std::atomic<float>* floorPatternParam = nullptr;
    std::atomic<float>* floorExprParam    = nullptr;
    std::atomic<float>* floorAccMinParam  = nullptr;
    std::atomic<float>* floorAccMaxParam  = nullptr;
    std::atomic<float>* floorSoftMinParam = nullptr;
    std::atomic<float>* floorSoftMaxParam = nullptr;
    std::atomic<float>* floorRudParam     = nullptr;
    std::atomic<float>* floorFeelParam    = nullptr;
    std::atomic<float>* floorSpeedParam   = nullptr;
    std::atomic<float>* floorRudPctParam  = nullptr;
    std::atomic<float>* floorPulseParam   = nullptr;
    juce::int64 lastTomAt = -1000000000;      // when the last tom hit started (for fill protection)
    int floorHitCount = 0;

    std::atomic<float>* bypassParam       = nullptr;
    std::atomic<float>* ghostNoteParam    = nullptr;
    std::atomic<float>* midiChannelParam  = nullptr;

    bool wasBypassed = false;
    juce::MidiBuffer uiMidi;                              // notes from the on-screen pads

    // MIDI learn + CC map (audio thread only writes the atomics; the message thread applies them)
    std::atomic<int> learnTarget  { -1 };
    std::atomic<int> learnedTarget { -1 };
    std::atomic<int> learnedValue { 0 };
    std::array<std::atomic<int>,   ghostkit::numCcTargets> ccMap;
    std::array<std::atomic<float>, ghostkit::numCcTargets> ccPending;     // normalised 0..1, -1 = nothing waiting

    double sampleRate = 44100.0;
    double beatSeconds = 0.5;                 // from the host tempo, 120 bpm if unknown
    juce::int64 sampleCounter = 0;
    juce::int64 lastExtrasAt = -1000000000;   // when the last ghost/rudiment burst started

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GhostKitAudioProcessor)
};
