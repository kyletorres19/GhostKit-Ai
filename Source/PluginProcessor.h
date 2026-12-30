#pragma once
#include <JuceHeader.h>

namespace ghostkit
{
    struct Pad { const char* id; const char* name; int note; int kind; float freq; float decay; float volDb; float pan; };
    // kind: 0 kick, 1 snare, 2 hat, 3 tom, 4 cymbal
    inline const Pad pads[] = {
        { "kick",   "KICK",          36, 0, 48.0f,  0.10f,   0.0f,  0.0f },
        { "kick2",  "KICK 2",        35, 0, 42.0f,  0.16f,   0.0f,  0.0f },
        { "snare",  "SNARE",         38, 1, 185.0f, 0.05f,  -1.0f,  0.0f },
        { "lsnare", "LOW SNARE",     40, 1, 145.0f, 0.07f,  -1.0f,  0.0f },
        { "chat",   "CLOSED HI-HAT", 42, 2, 1.0f,   0.025f, -5.0f, -0.25f },
        { "ohat",   "OPEN HI-HAT",   46, 2, 1.0f,   0.17f,  -5.0f, -0.25f },
        { "ohat2",  "OPEN HI-HAT 2", 44, 2, 1.0f,   0.30f,  -6.0f, -0.25f },
        { "ride",   "RIDE",          51, 4, 1.27f,  0.45f,  -7.0f,  0.45f },
        { "crash",  "CRASH",         49, 4, 1.0f,   0.55f,  -7.0f, -0.45f },
        { "crash2", "CRASH 2",       57, 4, 1.15f,  0.70f,  -7.0f,  0.35f },
        { "splash", "SPLASH",        55, 4, 1.45f,  0.22f,  -7.0f, -0.2f },
        { "ftom",   "FLOOR TOM",     41, 3, 80.0f,  0.38f,  -3.0f,  0.4f },
        { "ltom",   "LOW TOM",       45, 3, 110.0f, 0.32f,  -3.0f,  0.25f },
        { "mtom",   "MID TOM",       47, 3, 145.0f, 0.27f,  -3.0f,  0.0f },
        { "htom",   "HIGH TOM",      50, 3, 190.0f, 0.22f,  -3.0f, -0.3f },
        // appended last so existing pad order and saved projects stay the same
        { "rim",    "RIM",           37, 1, 420.0f, 0.015f, -3.0f,  0.0f },
        { "tom",    "TOM",           48, 3, 168.0f, 0.25f,  -3.0f, -0.15f } };
    constexpr int numPads = 17;
    constexpr int numVoices = 24;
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
// Listens to a metronome click (audio), finds the tempo and the accented beat.
struct MetronomeDetector
{
    void prepare (double s) { sr = s; reset(); }
    void reset()
    {
        fast = slow = prevIn = peak = avgPeak = 0.0f;
        since = 1000000000; measuring = 0; count = 0; period = 0.0; beat = 0; locked = false;
    }
    void process (float in);
    double phase() const { return period > 0.0 ? (double) since / period : 0.0; }   // beats since last click

    double sr = 44100.0, period = 0.0;
    bool locked = false;
    int beat = 0;                          // 0 = downbeat
private:
    float fast = 0, slow = 0, prevIn = 0, peak = 0, avgPeak = 0;
    juce::int64 since = 0;
    int measuring = 0, count = 0;
    std::array<double, 8> gaps {};
};

//==============================================================================
class GhostKitAudioProcessor : public juce::AudioProcessor
{
public:
    GhostKitAudioProcessor();

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    bool loadSample (int pad, const juce::File&);
    void clearSample (int pad);
    void hitFromUi (int pad) { uiHits.fetch_or (1 << pad); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    juce::AudioProcessorValueTreeState apvts;

    std::atomic<int>   clockSource { 0 };   // 0 none, 1 metronome click, 2 host tempo
    std::atomic<float> clockBpm { 0.0f };

private:
    void trigger (int pad, int velocity);
    int  shapeVelocity (int pad, int velocity, double barBeats, float amount) const;

    MetronomeDetector metronome;
    std::atomic<float>* params[ghostkit::numPads][4] = {};    // vol, pan, tune, decay
    std::atomic<float>* aiParam = nullptr;
    std::array<DrumVoice, ghostkit::numVoices> voices;
    std::array<std::shared_ptr<const SampleData>, ghostkit::numPads> samples;
    juce::SpinLock sampleLock;
    juce::AudioFormatManager formatManager;
    juce::uint32 voiceCounter = 0;
    std::atomic<int> uiHits { 0 };
    double sampleRate = 44100.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GhostKitAudioProcessor)
};
