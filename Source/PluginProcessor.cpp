#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace ghostkit;

//==============================================================================
// DrumVoice
//==============================================================================
float DrumVoice::noise() noexcept
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (float) (rng & 0xFFFFFFu) / 8388608.0f - 1.0f;
}

float DrumVoice::hpCoefFor (float hz) const noexcept
{
    const float fc = juce::jmin (hz, (float) (sr * 0.45));
    return 1.0f - std::exp (-juce::MathConstants<float>::twoPi * fc / (float) sr);
}

void DrumVoice::start (const HitParams& hp, std::shared_ptr<const SampleData> smp, juce::uint32 newOrder)
{
    active  = true;
    fading  = false;
    fadeGain = 1.0f;
    hasPending = false;
    pendingSample.reset();

    pad   = hp.pad;
    order = newOrder;
    amp   = hp.gain;

    attackGain = 0.0f;                                         // 0.6 ms declick ramp
    attackStep = (float) (1.0 / juce::jmax (1.0, sr * 0.0006));

    const float ratio  = std::pow (2.0f, hp.semitones / 12.0f);
    const float cutoff = juce::jlimit (200.0f, (float) (sr * 0.45), hp.cutoffHz);
    lpCoef = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * cutoff / (float) sr);
    lpZ[0] = lpZ[1] = 0.0f;

    useSat = hp.satDrive > 0.001f;
    satG   = 1.0f + hp.satDrive;

    rng = (0x9E3779B9u ^ (newOrder * 2654435761u)) | 1u;

    sample = std::move (smp);
    if (sample != nullptr)
    {
        const int len = sample->buffer.getNumSamples();
        pos = juce::jmin ((double) hp.startFrac * (double) len, (double) juce::jmax (0, len - 3));
        inc = (double) ratio * sample->sampleRate / sr;
    }
    else
    {
        initSynth (ratio);
    }

    useDecay = hp.decayAmt < 0.995f;                           // per-pad DECAY control
    dEnv = 1.0f;
    if (useDecay)
    {
        const double tau = 0.02 * std::pow (150.0, (double) juce::jmax (0.0f, hp.decayAmt));   // 20 ms .. 3 s
        dCoef = (float) std::exp (-1.0 / (tau * sr));
    }
}

void DrumVoice::stealWith (const HitParams& hp, std::shared_ptr<const SampleData> smp, juce::uint32 newOrder)
{
    pendingParams = hp;
    pendingSample = std::move (smp);
    pendingOrder  = newOrder;
    hasPending    = true;

    const float steps = (float) juce::jmax (1.0, sr * 0.003);   // 3 ms fade
    fadeStep = juce::jmax (fadeStep, 1.0f / steps);
    fading   = true;
}

void DrumVoice::fadeOut (double seconds)
{
    if (! active)
        return;

    hasPending = false;                     // a pending steal-hit must not restart after a choke / bypass
    pendingSample.reset();

    if (fading)
        return;

    fadeStep = (float) (1.0 / juce::jmax (1.0, sr * seconds));
    fading   = true;
}

void DrumVoice::initSynth (float ratio)
{
    const float srf = (float) sr;
    auto coefFor = [srf] (float tau) { return std::exp (-1.0f / (tau * srf)); };

    env1 = env2 = 1.0f;
    hpZ  = 0.0f;
    for (auto& p : ph) p = 0.0;

    clickAmt = 0.35f;  sqAmt = 0.6f;  noiseAmt = 0.35f;  pingAmt = 0.0f;  pingPhase = 0.0;

    switch (pad)
    {
        case 0:  // kick: sine with fast pitch sweep + tiny click
        case 13: // kick 2: deeper, longer "boom" kick
        {
            const bool k2 = (pad == 13);
            coef1 = coefFor (k2 ? 0.16f : 0.10f);
            pitchEnv = 1.0f;  pitchCoef = coefFor (k2 ? 0.040f : 0.028f);
            clickEnv = 1.0f;  clickCoef = coefFor (0.0025f);
            f0 = (k2 ? 40.0f : 48.0f) * ratio;
            f1 = (k2 ? 140.0f : 165.0f) * ratio;
            break;
        }

        case 1:  // snare: two tuned sines + high-passed noise
        case 11: // low snare: lower tuned, longer body, darker noise
        {
            const bool low = (pad == 11);
            coef1 = coefFor (low ? 0.075f : 0.05f);
            coef2 = coefFor (low ? 0.10f : 0.075f);
            phaseInc[0] = (low ? 140.0 : 185.0) * ratio / sr;
            phaseInc[1] = (low ? 250.0 : 330.0) * ratio / sr;
            hpCoef = hpCoefFor ((low ? 1300.0f : 1800.0f) * ratio);
            break;
        }

        case 5: // high tom
        case 6: // mid tom
        case 7: // floor tom
        {
            static const float base[3]  = { 190.0f, 140.0f, 95.0f };
            static const float decay[3] = { 0.22f, 0.28f, 0.36f };
            const int t = pad - 5;

            coef1 = coefFor (decay[t]);
            pitchEnv = 1.0f;  pitchCoef = coefFor (0.035f);
            clickEnv = 1.0f;  clickCoef = coefFor (0.003f);
            clickAmt = 0.2f;
            f0 = base[t] * ratio;
            f1 = base[t] * 1.7f * ratio;
            break;
        }

        case 8:  // crash
        case 9:  // ride cymbal (with a bell-like ping)
        case 10: // splash: small, bright, short
        case 12: // crash 2: bigger, darker, longer
        {
            static const float cymF[4][6] = {
                { 245.0f, 332.0f, 468.0f, 589.0f, 733.0f,  918.0f },   // crash
                { 310.0f, 417.0f, 523.0f, 668.0f, 820.0f, 1010.0f },   // ride
                { 420.0f, 560.0f, 710.0f, 880.0f, 1090.0f, 1330.0f },  // splash
                { 270.0f, 361.0f, 505.0f, 641.0f, 795.0f,  980.0f } }; // crash 2
            static const float cymDecay[4] = { 0.55f, 0.45f, 0.22f, 0.75f };
            static const float cymHp[4]    = { 3500.0f, 5000.0f, 6500.0f, 3000.0f };
            static const float cymSq[4]    = { 0.4f, 0.5f, 0.45f, 0.4f };
            static const float cymNoise[4] = { 0.55f, 0.2f, 0.5f, 0.55f };

            const int v = pad == 8 ? 0 : pad == 9 ? 1 : pad == 10 ? 2 : 3;

            for (int i = 0; i < 6; ++i)
                phaseInc[i] = (double) (cymF[v][i] * ratio) / sr;

            coef1    = coefFor (cymDecay[v]);
            hpCoef   = hpCoefFor (cymHp[v] * ratio);
            sqAmt    = cymSq[v];
            noiseAmt = cymNoise[v];

            if (pad == 9)
            {
                pingAmt = 0.25f;
                pingInc = 1870.0 * ratio / sr;
                coef2   = coefFor (0.12f);
            }
            break;
        }

        default: // hats: 2 closed, 3 open, 4 ride hat
        {
            static const float freqs[6] = { 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f };
            for (int i = 0; i < 6; ++i)
                phaseInc[i] = (double) (freqs[i] * ratio) / sr;

            coef1  = coefFor (pad == 2 ? 0.025f : pad == 3 ? 0.17f : 0.07f);
            hpCoef = hpCoefFor (6500.0f * ratio);
            break;
        }
    }
}

void DrumVoice::render (float& outL, float& outR)
{
    outL = outR = 0.0f;
    if (! active)
        return;

    float l = 0.0f, r = 0.0f;
    bool done = false;

    if (sample != nullptr)
    {
        const int len = sample->buffer.getNumSamples();
        const int i0  = (int) pos;

        if (i0 >= len - 1)
        {
            done = true;
        }
        else
        {
            const float frac = (float) (pos - (double) i0);
            const float* d0 = sample->buffer.getReadPointer (0);
            l = d0[i0] + frac * (d0[i0 + 1] - d0[i0]);

            if (sample->buffer.getNumChannels() > 1)
            {
                const float* d1 = sample->buffer.getReadPointer (1);
                r = d1[i0] + frac * (d1[i0 + 1] - d1[i0]);
            }
            else
            {
                r = l;
            }

            const float remaining = (float) ((double) (len - 1) - pos);   // tail fade, last 64 samples
            if (remaining < 64.0f)
            {
                const float g = remaining / 64.0f;
                l *= g;
                r *= g;
            }

            pos += inc;
        }
    }
    else
    {
        float x = 0.0f;
        const float twoPi = juce::MathConstants<float>::twoPi;

        switch (pad)
        {
            case 0: case 13: case 5: case 6: case 7:     // kicks and toms
            {
                const float f = f0 + (f1 - f0) * pitchEnv;
                pitchEnv *= pitchCoef;
                ph[0] += (double) f / sr;
                if (ph[0] >= 1.0) ph[0] -= 1.0;

                const float body  = std::sin (twoPi * (float) ph[0]) * env1;
                const float click = noise() * clickEnv * clickAmt;
                env1 *= coef1;
                clickEnv *= clickCoef;

                x = body * 0.95f + click;
                done = env1 < 0.0008f;
                break;
            }

            case 1: case 11:                    // snare, low snare
            {
                ph[0] += phaseInc[0]; if (ph[0] >= 1.0) ph[0] -= 1.0;
                ph[1] += phaseInc[1]; if (ph[1] >= 1.0) ph[1] -= 1.0;

                const float body = (std::sin (twoPi * (float) ph[0]) * 0.6f
                                  + std::sin (twoPi * (float) ph[1]) * 0.4f) * env1;

                const float n = noise();
                hpZ += hpCoef * (n - hpZ);
                const float hissy = (n - hpZ) * env2;

                env1 *= coef1;
                env2 *= coef2;

                x = body * 0.55f + hissy * 0.7f;
                done = env1 < 0.001f && env2 < 0.001f;
                break;
            }

            default:                            // hats, crash, ride
            {
                float sq = 0.0f;
                for (int i = 0; i < 6; ++i)
                {
                    ph[i] += phaseInc[i];
                    if (ph[i] >= 1.0) ph[i] -= 1.0;
                    sq += ph[i] < 0.5 ? 1.0f : -1.0f;
                }

                const float raw = (sq / 6.0f) * sqAmt + noise() * noiseAmt;
                hpZ += hpCoef * (raw - hpZ);
                x = (raw - hpZ) * env1 * 0.8f;

                if (pingAmt > 0.0f)
                {
                    pingPhase += pingInc;
                    if (pingPhase >= 1.0) pingPhase -= 1.0;
                    x += std::sin (twoPi * (float) pingPhase) * env2 * pingAmt;
                    env2 *= coef2;
                }

                env1 *= coef1;
                done = env1 < 0.001f;
                break;
            }
        }

        l = r = x;
    }

    if (done)
    {
        active = false;
        sample.reset();
        return;
    }

    if (useDecay)
    {
        l *= dEnv;
        r *= dEnv;
        dEnv *= dCoef;

        if (dEnv < 0.0008f)
        {
            active = false;
            sample.reset();
            return;
        }
    }

    // velocity-shaped brightness (darker for ghost notes, brighter for hard hits)
    lpZ[0] += lpCoef * (l - lpZ[0]);
    lpZ[1] += lpCoef * (r - lpZ[1]);
    l = lpZ[0];
    r = lpZ[1];

    // subtle saturation on accents (unity small-signal gain)
    if (useSat)
    {
        l = std::tanh (satG * l) / satG;
        r = std::tanh (satG * r) / satG;
    }

    const float g = amp * attackGain * fadeGain;
    if (attackGain < 1.0f)
        attackGain = juce::jmin (1.0f, attackGain + attackStep);

    outL = l * g;
    outR = r * g;

    if (fading)
    {
        fadeGain -= fadeStep;

        if (fadeGain <= 0.0f)
        {
            fadeGain = 0.0f;

            if (hasPending)
            {
                const HitParams hp = pendingParams;
                auto sp = std::move (pendingSample);
                const auto ord = pendingOrder;
                start (hp, std::move (sp), ord);
            }
            else
            {
                active = false;
                sample.reset();
            }
        }
    }
}

//==============================================================================
// Processor
//==============================================================================
namespace
{
    const char* const linkedParamIds[] = { "ghostFreq", "maxGhosts", "rudiment", "feel", "speed", "ghostVelMin", "ghostVelMax" };
}

GhostKitAudioProcessor::~GhostKitAudioProcessor()
{
    cancelPendingUpdate();
    for (auto* id : linkedParamIds)
        apvts.removeParameterListener (id, this);
    apvts.removeParameterListener ("drummerStyle", this);
}

GhostKitAudioProcessor::GhostKitAudioProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    for (int p = 0; p < numPads; ++p)
    {
        const auto i = (size_t) p;
        const juce::String id (padIds[p]);
        volParams[i]   = apvts.getRawParameterValue (id + "_vol");
        panParams[i]   = apvts.getRawParameterValue (id + "_pan");
        tuneParams[i]  = apvts.getRawParameterValue (id + "_tune");
        muteParams[i]  = apvts.getRawParameterValue (id + "_mute");
        soloParams[i]  = apvts.getRawParameterValue (id + "_solo");
        decayParams[i] = apvts.getRawParameterValue (id + "_decay");
        startParams[i] = apvts.getRawParameterValue (id + "_start");
        toneParams[i]  = apvts.getRawParameterValue (id + "_tone");
        vsensParams[i] = apvts.getRawParameterValue (id + "_vsens");
        chokeParams[i] = apvts.getRawParameterValue (id + "_choke");
        noteParams[i]  = apvts.getRawParameterValue (id + "_note");
        padHitCounter[i].store (0);
    }

    humanizeParam   = apvts.getRawParameterValue ("humanize");
    dynamicsParam   = apvts.getRawParameterValue ("dynamics");
    ghostLevelParam = apvts.getRawParameterValue ("ghostLevel");

    ghostEnabledParam = apvts.getRawParameterValue ("ghostEnabled");
    ghostFreqParam    = apvts.getRawParameterValue ("ghostFreq");
    maxGhostsParam    = apvts.getRawParameterValue ("maxGhosts");
    rudimentParam     = apvts.getRawParameterValue ("rudiment");
    feelParam         = apvts.getRawParameterValue ("feel");
    speedParam        = apvts.getRawParameterValue ("speed");
    ghostVelMinParam  = apvts.getRawParameterValue ("ghostVelMin");
    ghostVelMaxParam  = apvts.getRawParameterValue ("ghostVelMax");
    styleParam        = apvts.getRawParameterValue ("drummerStyle");

    floorEnabledParam = apvts.getRawParameterValue ("floorEnabled");
    floorProtectParam = apvts.getRawParameterValue ("floorProtect");
    floorPatternParam = apvts.getRawParameterValue ("floorPattern");
    floorExprParam    = apvts.getRawParameterValue ("floorExpr");
    floorAccMinParam  = apvts.getRawParameterValue ("floorAccMin");
    floorAccMaxParam  = apvts.getRawParameterValue ("floorAccMax");
    floorSoftMinParam = apvts.getRawParameterValue ("floorSoftMin");
    floorSoftMaxParam = apvts.getRawParameterValue ("floorSoftMax");
    floorRudParam     = apvts.getRawParameterValue ("floorRud");
    floorFeelParam    = apvts.getRawParameterValue ("floorFeel");
    floorSpeedParam   = apvts.getRawParameterValue ("floorSpeed");
    floorRudPctParam  = apvts.getRawParameterValue ("floorRudPct");
    floorPulseParam   = apvts.getRawParameterValue ("floorPulse");

    bypassParam       = apvts.getRawParameterValue ("bypass");
    ghostNoteParam    = apvts.getRawParameterValue ("ghostNoteNum");
    midiChannelParam  = apvts.getRawParameterValue ("midiChannel");

    for (int k = 0; k < numCcTargets; ++k)
    {
        ccMap[(size_t) k].store (-1);
        ccPending[(size_t) k].store (-1.0f);
    }

    for (auto* id : linkedParamIds)
        apvts.addParameterListener (id, this);
    apvts.addParameterListener ("drummerStyle", this);

    formatManager.registerBasicFormats();
}

juce::AudioProcessorParameter* GhostKitAudioProcessor::getBypassParameter() const
{
    return apvts.getParameter ("bypass");
}

void GhostKitAudioProcessor::parameterChanged (const juce::String& parameterID, float newValue)
{
    if (applyingStyle.load())
        return;

    if (parameterID == "drummerStyle")
        pendingStyle.store ((int) newValue);
    else
        pendingCustom.store (true);

    triggerAsyncUpdate();
}

void GhostKitAudioProcessor::handleAsyncUpdate()
{
    struct Preset { float freq; int maxG, rud, feel, speed, vmin, vmax; };
    //                          freq maxG rud feel speed vmin vmax
    static const Preset presets[] = { { 40, 3, 1, 0, 0, 16, 44 },     // Natural
                                      { 25, 2, 0, 1, 2, 20, 40 },     // Tight
                                      { 55, 4, 1, 2, 0, 14, 50 },     // Loose
                                      { 75, 6, 1, 0, 3, 18, 56 } };   // Busy

    auto setPlain = [this] (const juce::String& id, float v)
    {
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (v));
    };

    // 1) a MIDI-learn result from the audio thread
    const int learned = learnedTarget.exchange (-1);
    if (learned >= 0)
    {
        const int v = learnedValue.load();

        if (learned >= ccLearnBase)
            setCcMapping (learned - ccLearnBase, v);
        else if (learned < numPads)
            setPlain (juce::String (padIds[learned]) + "_note", (float) v);
        else if (learned == numPads)
            setPlain ("ghostNoteNum", (float) v);
    }

    // 2) incoming CC values -> mapped parameters
    for (int k = 0; k < numCcTargets; ++k)
    {
        const float v = ccPending[(size_t) k].exchange (-1.0f);
        if (v < 0.0f)
            continue;

        if (auto* p = apvts.getParameter (ccTargetId (k)))
        {
            const float nv = dynamic_cast<juce::AudioParameterBool*> (p) != nullptr ? (v >= 0.5f ? 1.0f : 0.0f) : v;
            p->beginChangeGesture();
            p->setValueNotifyingHost (nv);
            p->endChangeGesture();
        }
    }

    // 3) Drummer Style presets
    const int style = pendingStyle.exchange (-1);
    const bool custom = pendingCustom.exchange (false);

    applyingStyle.store (true);

    if (style >= 0 && style < 4)
    {
        const auto& pr = presets[style];
        setPlain ("ghostFreq",   pr.freq);
        setPlain ("maxGhosts",   (float) pr.maxG);
        setPlain ("rudiment",    (float) pr.rud);
        setPlain ("feel",        (float) pr.feel);
        setPlain ("speed",       (float) pr.speed);
        setPlain ("ghostVelMin", (float) pr.vmin);
        setPlain ("ghostVelMax", (float) pr.vmax);
    }
    else if (custom && (int) styleParam->load() != 4)
    {
        setPlain ("drummerStyle", 4.0f);
    }

    applyingStyle.store (false);
}

juce::AudioProcessorValueTreeState::ParameterLayout GhostKitAudioProcessor::createParameterLayout()
{
    using namespace juce;
    using Attr = AudioParameterFloatAttributes;

    std::vector<std::unique_ptr<RangedAudioParameter>> params;

    const float defaultVolDb[numPads] = { 0.0f, -1.0f, -5.0f, -5.0f, -6.0f, -3.0f, -3.0f, -3.0f, -7.0f, -7.0f, -6.0f, -2.0f, -7.0f, -1.0f };
    const float defaultPan[numPads]   = { 0.0f, 0.0f, -0.25f, -0.25f, -0.25f, -0.3f, 0.1f, 0.4f, -0.45f, 0.45f, -0.2f, -0.1f, 0.3f, 0.0f };

    for (int p = 0; p < numPads; ++p)
    {
        const String id (padIds[p]);
        const String name (padNames[p]);

        params.push_back (std::make_unique<AudioParameterFloat> (
            ParameterID { id + "_vol", 1 }, name + " Volume",
            NormalisableRange<float> (-48.0f, 6.0f, 0.1f), defaultVolDb[p],
            Attr().withStringFromValueFunction ([] (float v, int) -> String
            {
                return v <= -47.9f ? String ("-inf") : String (v, 1) + " dB";
            })));

        params.push_back (std::make_unique<AudioParameterFloat> (
            ParameterID { id + "_pan", 1 }, name + " Pan",
            NormalisableRange<float> (-1.0f, 1.0f, 0.01f), defaultPan[p],
            Attr().withStringFromValueFunction ([] (float v, int) -> String
            {
                if (v < -0.005f) return "L" + String (roundToInt (-v * 100.0f));
                if (v >  0.005f) return "R" + String (roundToInt ( v * 100.0f));
                return String ("C");
            })));

        params.push_back (std::make_unique<AudioParameterFloat> (
            ParameterID { id + "_tune", 1 }, name + " Tune",
            NormalisableRange<float> (-12.0f, 12.0f, 0.01f), 0.0f,
            Attr().withStringFromValueFunction ([] (float v, int) -> String
            {
                return String (v, 2) + " st";
            })));

        // ---- individual sample controls (SAMPLES menu) ----
        params.push_back (std::make_unique<AudioParameterBool> (ParameterID { id + "_mute", 1 }, name + " Mute", false));
        params.push_back (std::make_unique<AudioParameterBool> (ParameterID { id + "_solo", 1 }, name + " Solo", false));

        params.push_back (std::make_unique<AudioParameterFloat> (
            ParameterID { id + "_decay", 1 }, name + " Decay",
            NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
            Attr().withStringFromValueFunction ([] (float v, int) -> String
            {
                return v >= 99.5f ? String ("Full") : String (roundToInt (v)) + " %";
            })));

        params.push_back (std::make_unique<AudioParameterFloat> (
            ParameterID { id + "_start", 1 }, name + " Sample Start",
            NormalisableRange<float> (0.0f, 90.0f, 0.1f), 0.0f,
            Attr().withStringFromValueFunction ([] (float v, int) -> String { return String (roundToInt (v)) + " %"; })));

        params.push_back (std::make_unique<AudioParameterFloat> (
            ParameterID { id + "_tone", 1 }, name + " Tone",
            NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f,
            Attr().withStringFromValueFunction ([] (float v, int) -> String { return String (roundToInt (v)) + " %"; })));

        params.push_back (std::make_unique<AudioParameterFloat> (
            ParameterID { id + "_vsens", 1 }, name + " Velocity Sensitivity",
            NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
            Attr().withStringFromValueFunction ([] (float v, int) -> String { return String (roundToInt (v)) + " %"; })));

        params.push_back (std::make_unique<AudioParameterChoice> (
            ParameterID { id + "_choke", 1 }, name + " Choke Group",
            StringArray { "Off", "A", "B", "C", "D" }, (p >= 2 && p <= 4) ? 1 : 0));        // hi-hats share group A

        // ---- MIDI note this pad answers to (MIDI menu) ----
        params.push_back (std::make_unique<AudioParameterInt> (
            ParameterID { id + "_note", 1 }, name + " MIDI Note", 0, 127, padNotes[p],
            AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) -> String
            {
                return String (v) + "  (" + midiNoteName (v) + ")";
            })));
    }

    auto percentText = [] (float v, int) -> String { return String (roundToInt (v)) + " %"; };

    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "humanize", 1 }, "Humanize",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 25.0f,
        Attr().withStringFromValueFunction (percentText)));

    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "ghostLevel", 1 }, "Ghost Level",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f,
        Attr().withStringFromValueFunction (percentText)));

    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "dynamics", 1 }, "Dynamics Curve",
        StringArray { "Linear", "Soft / Expressive", "Punchy" }, 0));

    // ---- Advanced settings: Ghosts / Rudiments ----
    params.push_back (std::make_unique<AudioParameterBool> (ParameterID { "ghostEnabled", 1 }, "Ghost Notes", true));

    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "ghostFreq", 1 }, "Ghost Frequency",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 40.0f,
        Attr().withStringFromValueFunction (percentText)));

    params.push_back (std::make_unique<AudioParameterInt> (ParameterID { "maxGhosts", 1 }, "Max Ghosts / Beat", 1, 8, 3));

    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "rudiment", 1 }, "Rudiment Selection",
        StringArray { "Off", "Smart Rudiment", "Flam", "Drag", "Double Stroke", "Paradiddle" }, 1));

    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "feel", 1 }, "Rudiment Feel",
        StringArray { "Natural", "Tight", "Loose", "Swung" }, 0));

    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "speed", 1 }, "Rudiment Speed",
        StringArray { "Auto", "Slow", "Medium", "Fast" }, 0));

    params.push_back (std::make_unique<AudioParameterInt> (ParameterID { "ghostVelMin", 1 }, "Ghost Velocity Min", 1, 60, 16));
    params.push_back (std::make_unique<AudioParameterInt> (ParameterID { "ghostVelMax", 1 }, "Ghost Velocity Max", 10, 90, 44));

    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "drummerStyle", 1 }, "Drummer Style",
        StringArray { "Natural", "Tight", "Loose", "Busy", "Custom" }, 0));

    // ---- Advanced settings: Floor Tom ----
    params.push_back (std::make_unique<AudioParameterBool> (ParameterID { "floorEnabled", 1 }, "Enable Floor Expression", true));
    params.push_back (std::make_unique<AudioParameterBool> (ParameterID { "floorProtect", 1 }, "Protect Fills", true));
    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "floorPattern", 1 }, "Floor Pattern",
        StringArray { "Auto", "Every Hit", "Every 2nd Hit", "Every 4th Hit" }, 0));
    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "floorExpr", 1 }, "Floor Expression %",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
        Attr().withStringFromValueFunction (percentText)));
    params.push_back (std::make_unique<AudioParameterInt> (ParameterID { "floorAccMin", 1 }, "Floor Accent Min", 0, 100, 25));
    params.push_back (std::make_unique<AudioParameterInt> (ParameterID { "floorAccMax", 1 }, "Floor Accent Max", 0, 100, 57));
    params.push_back (std::make_unique<AudioParameterInt> (ParameterID { "floorSoftMin", 1 }, "Floor Soft Min", 0, 100, 33));
    params.push_back (std::make_unique<AudioParameterInt> (ParameterID { "floorSoftMax", 1 }, "Floor Soft Max", 0, 100, 62));
    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "floorRud", 1 }, "Floor Rudiment",
        StringArray { "None", "Flam", "Drag", "Double Stroke" }, 0));
    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "floorFeel", 1 }, "Floor Feel",
        StringArray { "Natural", "Tight", "Loose", "Swung" }, 0));
    params.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "floorSpeed", 1 }, "Floor Speed",
        StringArray { "Auto", "Slow", "Medium", "Fast" }, 0));
    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "floorRudPct", 1 }, "Floor Rudiment %",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 73.0f,
        Attr().withStringFromValueFunction (percentText)));
    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "floorPulse", 1 }, "Floor Pulse Strength",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
        Attr().withStringFromValueFunction (percentText)));

    // ---- global: bypass + MIDI ----
    params.push_back (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));

    params.push_back (std::make_unique<AudioParameterInt> (
        ParameterID { "ghostNoteNum", 1 }, "Ghost Note MIDI Note", 0, 127, ghostNote,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) -> String
        {
            return String (v) + "  (" + midiNoteName (v) + ")";
        })));

    StringArray channels { "Omni" };
    for (int ch = 1; ch <= 16; ++ch)
        channels.add (String (ch));
    params.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "midiChannel", 1 }, "MIDI Channel", channels, 0));

    return { params.begin(), params.end() };
}

void GhostKitAudioProcessor::prepareToPlay (double newSampleRate, int)
{
    sampleRate = newSampleRate;
    sampleCounter = 0;
    lastExtrasAt = -1000000000;

    for (auto& v : voices)
        v = DrumVoice();
    for (auto& v : voices)
        v.prepare (sampleRate);

    for (auto& q : queue)
        q.active = false;
    pendingCount = 0;
    wasBypassed = false;
    uiMidi.ensureSize (2048);

    for (int p = 0; p < numPads; ++p)
    {
        const auto i = (size_t) p;
        const float db = volParams[i]->load();

        padGain[i].reset (sampleRate, 0.03);
        padPan[i].reset (sampleRate, 0.03);
        padGain[i].setCurrentAndTargetValue (db <= -47.9f ? 0.0f : juce::Decibels::decibelsToGain (db));
        padPan[i].setCurrentAndTargetValue (panParams[i]->load());
    }
}

bool GhostKitAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

//==============================================================================
void GhostKitAudioProcessor::enqueue (int pad, int velocity, int delaySamples, bool ghost)
{
    for (auto& q : queue)
    {
        if (! q.active)
        {
            q.active = true;
            q.pad = pad;
            q.velocity = velocity;
            q.ghost = ghost;
            q.remaining = juce::jmax (0, delaySamples);
            ++pendingCount;
            return;
        }
    }
}

int GhostKitAudioProcessor::randomGhostVelocity()
{
    const int a = (int) ghostVelMinParam->load();
    const int b = (int) ghostVelMaxParam->load();
    const int lo = juce::jmin (a, b), hi = juce::jmax (a, b);
    return juce::jlimit (1, 127, lo + random.nextInt (hi - lo + 1));
}

void GhostKitAudioProcessor::scheduleGhostNote (int delaySamples)       // manual ghost: button or the ghost MIDI note
{
    enqueue (1, randomGhostVelocity(),
             delaySamples + (int) (sampleRate * (0.0005 + 0.006 * random.nextFloat())), true);
}

void GhostKitAudioProcessor::schedulePad (int pad, int velocity, int delaySamples)
{
    if (pad == 1 && ghostEnabledParam->load() > 0.5f)
        scheduleSnare (velocity, delaySamples);
    else if (pad == 7 && floorEnabledParam->load() > 0.5f)
        scheduleFloorTom (velocity, delaySamples);
    else
    {
        if (pad >= 5 && pad <= 7)                          // any tom hit counts for fill protection
            lastTomAt = sampleCounter + delaySamples;

        enqueue (pad, velocity, delaySamples, false);
    }
}

void GhostKitAudioProcessor::scheduleFromMidiNote (int note, int velocity, int delaySamples)
{
    if (note == getGhostNoteNumber())
    {
        scheduleGhostNote (delaySamples);
        return;
    }

    for (int p = 0; p < numPads; ++p)                      // several pads may share a note (layering)
        if (getPadNote (p) == note)
            schedulePad (p, velocity, delaySamples);
}

bool GhostKitAudioProcessor::tryLearnNote (int note)
{
    int t = learnTarget.load();
    if (t < 0 || t > numPads)                              // not waiting for a note
        return false;

    if (learnTarget.compare_exchange_strong (t, -1))
    {
        learnedValue.store (note);
        learnedTarget.store (t);
        triggerAsyncUpdate();
    }
    return true;                                           // the learning note itself is not played
}

bool GhostKitAudioProcessor::tryLearnCc (int cc)
{
    int t = learnTarget.load();
    if (t < ccLearnBase)                                   // not waiting for a CC
        return false;

    if (learnTarget.compare_exchange_strong (t, -1))
    {
        learnedValue.store (cc);
        learnedTarget.store (t);
        triggerAsyncUpdate();
    }
    return true;
}

// A snare hit, plus automatic ghost notes and rudiments around it
void GhostKitAudioProcessor::scheduleSnare (int velocity, int delaySamples)
{
    const float freq = ghostFreqParam->load() * 0.01f;
    const int maxPerBeat = juce::jlimit (1, 8, (int) std::lround (maxGhostsParam->load()));
    const int feel  = (int) feelParam->load();     // 0 natural, 1 tight, 2 loose, 3 swung
    const int speed = (int) speedParam->load();    // 0 auto, 1 slow, 2 medium, 3 fast
    int rud = (int) rudimentParam->load();         // 0 off, 1 smart, 2 flam, 3 drag, 4 double, 5 paradiddle

    // Skip extras when hits come in fast (rolls, busy patterns) so they don't pile up
    const bool cooledDown = (sampleCounter - lastExtrasAt) > (juce::int64) (sampleRate * beatSeconds * 0.75);
    if (freq <= 0.0f || ! cooledDown)
    {
        enqueue (1, velocity, delaySamples, false);
        return;
    }

    const double beat = beatSeconds;
    const double sixteenth = beat * 0.25;
    double step = speed == 1 ? beat * 0.5
                : speed == 2 ? beat * 0.25
                : speed == 3 ? beat * 0.125
                             : juce::jlimit (0.04, 0.12, beat * 0.25);
    step = juce::jlimit (0.03, 0.25, step);

    const double jitterAmt = feel == 1 ? 0.01 : feel == 2 ? 0.12 : 0.05;
    const double gapScale  = feel == 1 ? 0.85 : feel == 2 ? 1.2  : 1.0;
    const double graceGap  = juce::jmin (step * 0.5, 0.025) * gapScale;

    auto jit = [&] { return 1.0 + (double) bip() * jitterAmt; };
    auto at  = [&] (double seconds) { return delaySamples + (int) (sampleRate * juce::jmax (0.0, seconds)); };
    auto scaled = [] (int v, float f) { return juce::jlimit (1, 127, (int) ((float) v * f)); };

    if (rud == 1)                                          // Smart: pick by how hard the hit is
    {
        const float r = random.nextFloat();
        if (velocity >= 100)      rud = r < 0.6f  ? 2 : 0;
        else if (velocity >= 60)  rud = r < 0.25f ? 3 : r < 0.45f ? 4 : r < 0.6f ? 5 : 0;
        else                      rud = 0;
    }

    if (rud > 0 && random.nextFloat() >= freq)
        rud = 0;

    // Flam / drag: grace notes land just before the main hit, so the main hit is delayed a few ms
    double mainAt = 0.0;
    if (rud == 2)
    {
        enqueue (1, randomGhostVelocity(), at (0.0), true);
        mainAt = graceGap * jit();
    }
    else if (rud == 3)
    {
        const double g1 = graceGap * jit();
        enqueue (1, randomGhostVelocity(), at (0.0), true);
        enqueue (1, randomGhostVelocity(), at (g1), true);
        mainAt = g1 + graceGap * jit();
    }

    enqueue (1, velocity, at (mainAt), false);

    double after = mainAt;
    if (rud == 4)                                          // double stroke: second stroke right behind
    {
        enqueue (1, scaled (velocity, 0.75f), at (mainAt + step * jit()), false);
        after = mainAt + step;
    }
    else if (rud == 5)                                     // paradiddle: accent, tap, tap, accent
    {
        enqueue (1, randomGhostVelocity(), at (mainAt + step * jit()), true);
        enqueue (1, randomGhostVelocity(), at (mainAt + 2.0 * step * jit()), true);
        enqueue (1, scaled (velocity, 0.8f), at (mainAt + 3.0 * step * jit()), false);
        after = mainAt + 3.0 * step;
    }

    // Ghost fill on the 16th-note grid after the hit, at most "max ghosts / beat" per beat
    int perBeat[2] = { 0, 0 };
    for (int k = 1; k <= 7; ++k)
    {
        double t = after + (double) k * sixteenth;
        if (feel == 3 && (k & 1))
            t += sixteenth * 0.33;                         // swung off-beats
        t += (jit() - 1.0) * sixteenth;

        const int beatIdx = (k - 1) / 4;
        if (perBeat[beatIdx] >= maxPerBeat)
            continue;

        if (random.nextFloat() < freq * 0.4f)
        {
            ++perBeat[beatIdx];
            enqueue (1, randomGhostVelocity(), at (t), true);
        }
    }

    lastExtrasAt = sampleCounter + delaySamples;
}

// Floor tom: accent / soft expression on the velocity, plus an optional flam, drag or double stroke
void GhostKitAudioProcessor::scheduleFloorTom (int velocity, int delaySamples)
{
    constexpr int floorPad = 7;

    const double beat = beatSeconds;
    const juce::int64 now = sampleCounter + delaySamples;
    const bool inFill = (now - lastTomAt) < (juce::int64) (sampleRate * beat * 0.5);   // another tom just before = a fill
    lastTomAt = now;
    ++floorHitCount;

    // ---- expression: accents get lifted, soft hits get pulled down (random amount inside the min..max range) ----
    const float expr = floorExprParam->load() * 0.01f;
    auto pick = [this] (float a, float b)
    {
        const float lo = juce::jmin (a, b), hi = juce::jmax (a, b);
        return (lo + random.nextFloat() * (hi - lo)) * 0.01f;
    };

    float v = (float) velocity;
    if (expr > 0.0f)
    {
        if (velocity >= 96)
            v += (127.0f - v) * pick (floorAccMinParam->load(), floorAccMaxParam->load()) * expr;
        else if (velocity <= 64)
            v *= 1.0f - 0.5f * pick (floorSoftMinParam->load(), floorSoftMaxParam->load()) * expr;
    }
    const int vel = juce::jlimit (1, 127, (int) std::lround (v));

    // ---- optional rudiment ----
    int rud = (int) floorRudParam->load();                 // 0 none, 1 flam, 2 drag, 3 double stroke
    const int pattern = (int) floorPatternParam->load();   // 0 auto, 1 every hit, 2 every 2nd, 3 every 4th
    const bool onPattern = pattern == 0 || pattern == 1
                        || (pattern == 2 && floorHitCount % 2 == 0)
                        || (pattern == 3 && floorHitCount % 4 == 0);

    if (rud == 0 || ! onPattern || random.nextFloat() >= floorRudPctParam->load() * 0.01f
        || (floorProtectParam->load() > 0.5f && inFill))
    {
        enqueue (floorPad, vel, delaySamples, false);
        return;
    }

    const int feel  = (int) floorFeelParam->load();
    const int speed = (int) floorSpeedParam->load();
    const float pulse = floorPulseParam->load() * 0.01f;

    double step = speed == 1 ? beat * 0.5
                : speed == 2 ? beat * 0.25
                : speed == 3 ? beat * 0.125
                             : juce::jlimit (0.04, 0.12, beat * 0.25);
    step = juce::jlimit (0.03, 0.25, step);

    const double jitterAmt = feel == 1 ? 0.01 : feel == 2 ? 0.12 : 0.05;
    const double gapScale  = feel == 1 ? 0.85 : feel == 2 ? 1.2  : 1.0;
    const double graceGap  = juce::jmin (step * 0.5, 0.025) * gapScale;

    auto jit = [&] { return 1.0 + (double) bip() * jitterAmt; };
    auto at  = [&] (double seconds) { return delaySamples + (int) (sampleRate * juce::jmax (0.0, seconds)); };
    const int graceVel = juce::jlimit (1, 127, (int) ((float) vel * (0.25f + 0.35f * pulse)));
    const int strokeVel = juce::jlimit (1, 127, (int) ((float) vel * (0.5f + 0.35f * pulse)));

    double mainAt = 0.0;
    if (rud == 1)                                          // flam: one grace note just before the main hit
    {
        enqueue (floorPad, graceVel, at (0.0), true);
        mainAt = graceGap * jit();
    }
    else if (rud == 2)                                     // drag: two grace notes
    {
        const double g1 = graceGap * jit();
        enqueue (floorPad, graceVel, at (0.0), true);
        enqueue (floorPad, graceVel, at (g1), true);
        mainAt = g1 + graceGap * jit();
    }

    enqueue (floorPad, vel, at (mainAt), false);

    if (rud == 3)                                          // double stroke: second stroke right behind
    {
        double t = mainAt + step * jit();
        if (feel == 3)
            t += step * 0.33;                              // swung
        enqueue (floorPad, strokeVel, at (t), false);
    }
}

HitParams GhostKitAudioProcessor::makeHitParams (int pad, int velocity, bool ghostTrigger)
{
    const float vn = (float) juce::jlimit (1, 127, velocity) / 127.0f;
    const int curve = (int) dynamicsParam->load();

    // Dynamics curve: 0 linear, 1 soft/expressive (wide range), 2 punchy (hits get loud/bright fast)
    // Per-pad velocity sensitivity: 100 % = full dynamics, 0 % = every hit plays like velocity 100
    const float sens  = vsensParams[(size_t) pad]->load() * 0.01f;
    const float vnEff = juce::jmap (sens, 100.0f / 127.0f, vn);

    const float shaped = curve == 1 ? std::pow (vnEff, 1.8f)
                       : curve == 2 ? std::pow (vnEff, 0.6f)
                                    : vnEff;

    // Articulation zones: ghost <= 45 (fades out by 70), accent from 100 up
    const float ghostAmt = juce::jlimit (0.0f, 1.0f, (70.0f - (float) velocity) / 25.0f);
    const float accent   = juce::jlimit (0.0f, 1.0f, ((float) velocity - 100.0f) / 27.0f);

    const float human    = humanizeParam->load() * 0.01f;
    const float ghostLvl = ghostLevelParam->load() * 0.01f;

    float gain = juce::jmap (shaped, 0.06f, 1.0f);
    gain *= juce::jmap (ghostAmt, 1.0f, 2.0f * ghostLvl);               // 50% = neutral

    float cutoff = 1500.0f * std::pow (12.0f, shaped);                   // ~1.5 kHz .. 18 kHz
    cutoff *= juce::jmap (ghostAmt * ghostLvl, 1.0f, 0.45f);             // warmer ghosts
    cutoff *= std::pow (4.0f, (toneParams[(size_t) pad]->load() - 50.0f) / 50.0f);   // per-pad TONE: 0.25x .. 4x

    float semis = tuneParams[(size_t) pad]->load() - 0.3f * ghostAmt + 0.1f * accent;

    // Humanize: pitch, filter, gain
    semis  += bip() * 0.35f * human;
    cutoff *= std::exp (bip() * 0.35f * human);
    gain   *= juce::Decibels::decibelsToGain (bip() * 1.5f * human);

    // Ghost generator always varies, even with Humanize at 0
    if (ghostTrigger)
    {
        semis  += bip() * 0.4f;
        cutoff *= std::exp (bip() * 0.25f);
        gain   *= 0.85f + 0.3f * random.nextFloat();
    }

    HitParams hp;
    hp.pad       = pad;
    hp.gain      = gain;
    hp.cutoffHz  = cutoff;
    hp.semitones = semis;
    hp.satDrive  = accent * 1.5f;
    hp.decayAmt  = decayParams[(size_t) pad]->load() * 0.01f;
    hp.startFrac = startParams[(size_t) pad]->load() * 0.01f;
    return hp;
}

void GhostKitAudioProcessor::fire (const Scheduled& s)
{
    padHitCounter[(size_t) s.pad].fetch_add (1);

    const HitParams hp = makeHitParams (s.pad, s.velocity, s.ghost);

    std::shared_ptr<const SampleData> smp;
    {
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        smp = samples[(size_t) s.pad];
    }

    // Choke groups (A-D): a hit cuts every sounding voice in its group. Default: the three hi-hats share group A.
    const int chokeGroup = (int) chokeParams[(size_t) s.pad]->load();
    if (chokeGroup > 0)
        for (auto& v : voices)
            if (v.isActive() && ! v.hasPendingHit() && (int) chokeParams[(size_t) v.getPad()]->load() == chokeGroup)
                v.fadeOut (0.008);

    ++voiceCounter;

    for (auto& v : voices)
    {
        if (! v.isActive())
        {
            v.start (hp, smp, voiceCounter);
            return;
        }
    }

    // All voices busy: steal the oldest one (3 ms fade, then the new hit starts)
    DrumVoice* victim = nullptr;
    for (auto& v : voices)
        if (! v.hasPendingHit() && (victim == nullptr || v.getOrder() < victim->getOrder()))
            victim = &v;

    if (victim == nullptr)
        victim = &voices[0];

    victim->stealWith (hp, smp, voiceCounter);
}

void GhostKitAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    beatSeconds = 0.5;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm())
                if (*bpm > 20.0)
                    beatSeconds = 60.0 / *bpm;

    auto stopEverything = [this]
    {
        for (auto& q : queue) q.active = false;
        pendingCount = 0;
        for (auto& v : voices) v.fadeOut (0.01);
    };

    // Bypass: stop new hits, fade out whatever is ringing (10 ms, no click)
    const bool bypassed = bypassParam->load() > 0.5f;
    if (bypassed && ! wasBypassed)
        stopEverything();
    wasBypassed = bypassed;

    // notes clicked on the UI pads (channel 16, note number = pad index, 10 = ghost note)
    uiMidi.clear();
    keyboardState.processNextMidiBuffer (uiMidi, 0, numSamples, true);

    bool anySolo = false;
    for (int p = 0; p < numPads; ++p)
        if (soloParams[(size_t) p]->load() > 0.5f)
            anySolo = true;

    for (int p = 0; p < numPads; ++p)
    {
        const auto i = (size_t) p;
        const float db = volParams[i]->load();
        float target = db <= -47.9f ? 0.0f : juce::Decibels::decibelsToGain (db);

        if (muteParams[i]->load() > 0.5f || (anySolo && soloParams[i]->load() <= 0.5f))
            target = 0.0f;

        padGain[i].setTargetValue (target);
        padPan[i].setTargetValue (panParams[i]->load());
    }

    // MIDI from the host: channel filter, note map, CC map, MIDI learn
    const int channel = (int) midiChannelParam->load();      // 0 = omni
    bool ccChanged = false;

    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();

        if (channel != 0 && m.getChannel() != channel)
            continue;

        if (m.isAllNotesOff() || m.isAllSoundOff())
        {
            stopEverything();
        }
        else if (m.isNoteOn())
        {
            if (tryLearnNote (m.getNoteNumber()))
                continue;

            if (! bypassed)
                scheduleFromMidiNote (m.getNoteNumber(), m.getVelocity(), meta.samplePosition);
        }
        else if (m.isController())
        {
            const int cc = m.getControllerNumber();

            if (tryLearnCc (cc))
                continue;

            const float norm = (float) m.getControllerValue() / 127.0f;
            for (int k = 0; k < numCcTargets; ++k)
            {
                if (ccMap[(size_t) k].load() == cc)
                {
                    ccPending[(size_t) k].store (norm);
                    ccChanged = true;
                }
            }
        }
    }

    for (const auto meta : uiMidi)
    {
        const auto m = meta.getMessage();

        if (! m.isNoteOn() || bypassed)
            continue;

        const int idx = m.getNoteNumber();
        if (idx >= 0 && idx < numPads)
            schedulePad (idx, m.getVelocity(), meta.samplePosition);
        else if (idx == numPads)
            scheduleGhostNote (meta.samplePosition);
    }

    if (ccChanged)
        triggerAsyncUpdate();

    float* outL = buffer.getWritePointer (0);
    float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;

    for (int s = 0; s < numSamples; ++s)
    {
        if (pendingCount > 0)
        {
            for (auto& q : queue)
            {
                if (! q.active)
                    continue;

                if (q.remaining <= 0)
                {
                    fire (q);
                    q.active = false;
                    --pendingCount;
                }
                else
                {
                    --q.remaining;
                }
            }
        }

        float gl[numPads], gr[numPads];
        for (int p = 0; p < numPads; ++p)
        {
            const auto i = (size_t) p;
            const float g   = padGain[i].getNextValue();
            const float pan = padPan[i].getNextValue();
            const float angle = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;   // equal power, unity at centre
            gl[p] = std::cos (angle) * 1.41421356f * g;
            gr[p] = std::sin (angle) * 1.41421356f * g;
        }

        float sumL = 0.0f, sumR = 0.0f;
        for (auto& v : voices)
        {
            if (! v.isActive())
                continue;

            float l, r;
            v.render (l, r);
            const int p = v.getPad();
            sumL += l * gl[p];
            sumR += r * gr[p];
        }

        outL[s] = sumL * 0.8f;
        if (outR != nullptr)
            outR[s] = sumR * 0.8f;
    }

    sampleCounter += numSamples;
}

//==============================================================================
bool GhostKitAudioProcessor::loadSample (int pad, const juce::File& file)
{
    if (pad < 0 || pad >= numPads)
        return false;

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr)
        return false;

    const auto maxLen = (juce::int64) (reader->sampleRate * 15.0);          // cap at 15 s per pad
    const int length = (int) juce::jmin (reader->lengthInSamples, maxLen);
    if (length <= 1)
        return false;

    auto data = std::make_shared<SampleData>();
    data->buffer.setSize (juce::jmin (2, (int) reader->numChannels), length);
    reader->read (&data->buffer, 0, length, 0, true, true);
    data->sampleRate = reader->sampleRate;

    {
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        samples[(size_t) pad] = std::move (data);
    }

    apvts.state.setProperty ("sample_" + juce::String (pad), file.getFullPathName(), nullptr);
    return true;
}

void GhostKitAudioProcessor::clearSample (int pad)
{
    if (pad < 0 || pad >= numPads)
        return;

    {
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        samples[(size_t) pad].reset();
    }

    apvts.state.removeProperty ("sample_" + juce::String (pad), nullptr);
}

juce::String GhostKitAudioProcessor::getSamplePath (int pad) const
{
    return apvts.state.getProperty ("sample_" + juce::String (pad)).toString();
}

//==============================================================================
juce::AudioProcessorEditor* GhostKitAudioProcessor::createEditor()
{
    return new GhostKitAudioProcessorEditor (*this);
}

void GhostKitAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void GhostKitAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            loadCcMapFromState();

            for (int p = 0; p < numPads; ++p)
            {
                const juce::File f (getSamplePath (p));

                if (f.existsAsFile())
                    loadSample (p, f);
                else
                {
                    const juce::SpinLock::ScopedLockType sl (sampleLock);
                    samples[(size_t) p].reset();
                }
            }
        }
    }
}

//==============================================================================
void GhostKitAudioProcessor::setCcMapping (int k, int cc)
{
    if (k < 0 || k >= numCcTargets)
        return;

    ccMap[(size_t) k].store (cc);

    const juce::String key = "cc_" + juce::String (k);
    if (cc < 0)
        apvts.state.removeProperty (key, nullptr);
    else
        apvts.state.setProperty (key, cc, nullptr);
}

void GhostKitAudioProcessor::clearAllCcMappings()
{
    for (int k = 0; k < numCcTargets; ++k)
        setCcMapping (k, -1);
}

void GhostKitAudioProcessor::loadCcMapFromState()
{
    for (int k = 0; k < numCcTargets; ++k)
        ccMap[(size_t) k].store ((int) apvts.state.getProperty ("cc_" + juce::String (k), -1));
}

void GhostKitAudioProcessor::resetNoteMap()
{
    auto reset = [this] (const juce::String& id)
    {
        if (auto* p = apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            p->endChangeGesture();
        }
    };

    for (int p = 0; p < numPads; ++p)
        reset (juce::String (padIds[p]) + "_note");

    reset ("ghostNoteNum");
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GhostKitAudioProcessor();
}
