#include "PluginProcessor.h"
#include "PluginEditor.h"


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
    auto coefFor = [this] (float tau) { return std::exp (-1.0f / (tau * (float) sr)); };
    const auto& d = ghostkit::pads[pad];

    env1 = env2 = 1.0f;  hpZ = 0.0f;
    for (auto& p : ph) p = 0.0;
    clickAmt = 0.35f;  pingAmt = 0.0f;  pingPhase = 0.0;
    coef1 = coefFor (d.decay);

    switch (d.kind)
    {
        case 0: case 3:                                   // kicks and toms
            pitchEnv = 1.0f;  pitchCoef = coefFor (d.kind == 0 ? 0.028f : 0.035f);
            clickEnv = 1.0f;  clickCoef = coefFor (0.0028f);
            clickAmt = d.kind == 0 ? 0.35f : 0.2f;
            f0 = d.freq * ratio;
            f1 = d.freq * (d.kind == 0 ? 3.4f : 1.7f) * ratio;
            break;

        case 1:                                           // snares
            coef2 = coefFor (d.decay * 1.5f);
            phaseInc[0] = d.freq * ratio / sr;
            phaseInc[1] = d.freq * 1.78 * ratio / sr;
            hpCoef = hpCoefFor (d.freq * 10.0f * ratio);
            break;

        default:                                          // hats (2) and cymbals (4)
        {
            static const float hat[6] = { 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f };
            static const float cym[6] = { 245.0f, 332.0f, 468.0f, 589.0f, 733.0f, 918.0f };
            for (int i = 0; i < 6; ++i)
                phaseInc[i] = (double) ((d.kind == 2 ? hat[i] : cym[i] * d.freq) * ratio) / sr;

            hpCoef   = hpCoefFor ((d.kind == 2 ? 6500.0f : 3500.0f * d.freq) * ratio);
            sqAmt    = d.kind == 2 ? 0.6f : 0.4f;
            noiseAmt = d.kind == 2 ? 0.35f : 0.55f;

            if (juce::String (d.id) == "ride")
            {
                sqAmt = 0.5f;  noiseAmt = 0.2f;  pingAmt = 0.25f;
                pingInc = 1870.0 * ratio / sr;
                coef2 = coefFor (0.12f);
            }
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

        switch (ghostkit::pads[pad].kind)
        {
            case 0: case 3:                     // kick and toms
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

            case 1:                             // snare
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
void MetronomeDetector::process (float in)
{
    const float x = std::abs (in - prevIn);                 // favours sharp clicks
    prevIn = in;
    fast += (x > fast ? 0.3f : 0.005f) * (x - fast);
    slow += 0.0008f * (x - slow);
    ++since;

    if (measuring > 0)                                      // 10 ms window to find the click's peak
    {
        peak = juce::jmax (peak, std::abs (in));
        if (--measuring == 0)
        {
            beat = (avgPeak > 0.0f && peak > avgPeak * 1.2f) ? 0 : (beat + 1) % 4;
            avgPeak = avgPeak > 0.0f ? avgPeak * 0.8f + peak * 0.2f : peak;
        }
    }

    if (fast > 0.02f && fast > slow * 4.0f && since > (juce::int64) (sr * 0.2))
    {
        if (since < (juce::int64) (sr * 1.6))
        {
            gaps[(size_t) (count++ % 8)] = (double) since;
            auto sorted = gaps;
            const int n = juce::jmin (count, 8);
            std::sort (sorted.begin(), sorted.begin() + n);
            const double median = sorted[(size_t) (n / 2)];
            int close = 0;
            for (int i = 0; i < n; ++i)
                if (std::abs (sorted[(size_t) i] - median) < median * 0.04) ++close;

            locked = n >= 4 && close * 4 >= n * 3;          // 3 of 4 gaps must agree
            if (locked) period = median;
        }
        else { count = 0; locked = false; }

        since = 0;  peak = 0.0f;  measuring = (int) (sr * 0.01);
    }

    if (locked && (double) since > period * 2.5) { locked = false; count = 0; }
}

//==============================================================================
GhostKitAudioProcessor::GhostKitAudioProcessor()
    : AudioProcessor (BusesProperties().withInput ("Metronome", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    formatManager.registerBasicFormats();
    aiParam = apvts.getRawParameterValue ("aiDynamics");
    const char* suffix[4] = { "_vol", "_pan", "_tune", "_decay" };
    for (int p = 0; p < ghostkit::numPads; ++p)
        for (int i = 0; i < 4; ++i)
            params[p][i] = apvts.getRawParameterValue (juce::String (ghostkit::pads[p].id) + suffix[i]);
}

juce::AudioProcessorValueTreeState::ParameterLayout GhostKitAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    auto add = [&layout] (const juce::String& id, const juce::String& name, float lo, float hi, float def)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name,
                    juce::NormalisableRange<float> (lo, hi, 0.01f), def));
    };

    add ("aiDynamics", "AI Dynamics", 0.0f, 100.0f, 40.0f);

    for (const auto& p : ghostkit::pads)
    {
        const juce::String id (p.id), n (p.name);
        add (id + "_vol",   n + " Volume", -48.0f, 6.0f, p.volDb);
        add (id + "_pan",   n + " Pan",     -1.0f, 1.0f, p.pan);
        add (id + "_tune",  n + " Tune",   -12.0f, 12.0f, 0.0f);
        add (id + "_decay", n + " Decay",    0.0f, 100.0f, 100.0f);
    }
    return layout;
}

void GhostKitAudioProcessor::prepareToPlay (double s, int)
{
    sampleRate = s;
    for (auto& v : voices) { v = DrumVoice(); v.prepare (s); }
    metronome.prepare (s);
}

bool GhostKitAudioProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet();
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && (in.isDisabled() || in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

// The "AI": a rule-based drummer. It accents or softens a hit by where it lands in the bar.
int GhostKitAudioProcessor::shapeVelocity (int pad, int velocity, double barBeats, float amount) const
{
    if (barBeats < 0.0 || amount <= 0.0f)
        return velocity;

    const double pos = std::fmod (barBeats + 0.06, 4.0);      // small early-hit tolerance
    const int beat = (int) pos;
    const double frac = pos - beat;
    const int kind = ghostkit::pads[pad].kind;

    float w = frac < 0.13 ? 0.12f : (frac >= 0.5 && frac < 0.63) ? -0.18f : -0.35f;
    if (frac < 0.13)
    {
        if (kind == 0 && (beat == 0 || beat == 2)) w += 0.12f;   // kick leads 1 and 3
        if (kind == 1 && (beat == 1 || beat == 3)) w += 0.15f;   // snare backbeat 2 and 4
        if (kind >= 2 && beat == 0)                w += 0.10f;   // downbeat
    }
    if (kind == 2) w *= 1.3f;                                    // hats breathe the most

    return juce::jlimit (1, 127, juce::roundToInt ((float) velocity * (1.0f + w * amount)));
}

void GhostKitAudioProcessor::trigger (int pad, int velocity)
{
    const float vn = (float) velocity / 127.0f;

    HitParams hp;
    hp.pad       = pad;
    hp.gain      = juce::jmap (vn, 0.06f, 1.0f);
    hp.cutoffHz  = 1500.0f * std::pow (12.0f, vn);
    hp.semitones = params[pad][2]->load();
    hp.satDrive  = juce::jlimit (0.0f, 1.0f, ((float) velocity - 100.0f) / 27.0f) * 1.5f;
    hp.decayAmt  = params[pad][3]->load() * 0.01f;

    std::shared_ptr<const SampleData> smp;
    {
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        smp = samples[(size_t) pad];
    }

    if (ghostkit::pads[pad].kind == 2)                        // hi-hats choke each other
        for (auto& v : voices)
            if (v.isActive() && ! v.hasPendingHit() && ghostkit::pads[v.getPad()].kind == 2)
                v.fadeOut (0.008);

    ++voiceCounter;
    DrumVoice* victim = &voices[0];
    for (auto& v : voices)
    {
        if (! v.isActive()) { v.start (hp, smp, voiceCounter); return; }
        if (v.getOrder() < victim->getOrder()) victim = &v;
    }
    victim->stealWith (hp, smp, voiceCounter);
}

void GhostKitAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int num = buffer.getNumSamples();
    const int numIn = getMainBusNumInputChannels();
    const float amount = aiParam->load() * 0.01f;

    double hostBpm = 0.0, hostPpq = -1.0;
    if (auto* head = getPlayHead())
        if (auto pos = head->getPosition())
            if (pos->getIsPlaying() && pos->getBpm() && pos->getPpqPosition())
            {
                hostBpm = *pos->getBpm();
                hostPpq = *pos->getPpqPosition();
            }

    float gl[ghostkit::numPads], gr[ghostkit::numPads];
    for (int p = 0; p < ghostkit::numPads; ++p)
    {
        const float db = params[p][0]->load();
        const float g = db <= -47.9f ? 0.0f : juce::Decibels::decibelsToGain (db);
        const float a = (params[p][1]->load() + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        gl[p] = std::cos (a) * 1.41421356f * g;
        gr[p] = std::sin (a) * 1.41421356f * g;
    }

    // Position in the bar: a locked metronome click wins, otherwise the host transport
    auto barAt = [&] (int s) -> double
    {
        if (metronome.locked) return metronome.beat + juce::jmin (metronome.phase(), 0.999);
        if (hostPpq >= 0.0)   return juce::jmax (0.0, hostPpq + s * hostBpm / (60.0 * sampleRate));
        return -1.0;
    };

    const int ui = uiHits.exchange (0);
    auto it = midi.begin();
    float* outL = buffer.getWritePointer (0);
    float* outR = buffer.getWritePointer (1);

    for (int s = 0; s < num; ++s)
    {
        float click = 0.0f;                                   // read input before overwriting it
        for (int c = 0; c < numIn; ++c)
            click += buffer.getSample (c, s) / (float) numIn;
        metronome.process (click);

        if (s == 0)
            for (int p = 0; p < ghostkit::numPads; ++p)
                if (ui & (1 << p))
                    trigger (p, shapeVelocity (p, 100, barAt (s), amount));

        for (; it != midi.end() && (*it).samplePosition <= s; ++it)
        {
            const auto m = (*it).getMessage();
            if (m.isAllNotesOff() || m.isAllSoundOff())
                for (auto& v : voices) v.fadeOut (0.01);
            else if (m.isNoteOn())
                for (int p = 0; p < ghostkit::numPads; ++p)
                    if (ghostkit::pads[p].note == m.getNoteNumber())
                        trigger (p, shapeVelocity (p, m.getVelocity(), barAt (s), amount));
        }

        float sumL = 0.0f, sumR = 0.0f;
        for (auto& v : voices)
        {
            if (! v.isActive()) continue;
            float l, r;
            v.render (l, r);
            sumL += l * gl[v.getPad()];
            sumR += r * gr[v.getPad()];
        }
        outL[s] = sumL * 0.8f;
        outR[s] = sumR * 0.8f;
    }

    clockSource = metronome.locked ? 1 : hostPpq >= 0.0 ? 2 : 0;
    clockBpm = (float) (metronome.locked ? 60.0 * sampleRate / metronome.period : hostBpm);
}

//==============================================================================
bool GhostKitAudioProcessor::loadSample (int pad, const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr) return false;

    const int length = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 15.0));
    if (length <= 1) return false;

    auto data = std::make_shared<SampleData>();
    data->buffer.setSize (juce::jmin (2, (int) reader->numChannels), length);
    reader->read (&data->buffer, 0, length, 0, true, true);
    data->sampleRate = reader->sampleRate;
    {
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        samples[(size_t) pad] = std::move (data);
    }
    apvts.state.setProperty ("sample_" + juce::String (ghostkit::pads[pad].id), file.getFullPathName(), nullptr);
    return true;
}

void GhostKitAudioProcessor::clearSample (int pad)
{
    {
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        samples[(size_t) pad].reset();
    }
    apvts.state.removeProperty ("sample_" + juce::String (ghostkit::pads[pad].id), nullptr);
}

void GhostKitAudioProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void GhostKitAudioProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;

    apvts.replaceState (juce::ValueTree::fromXml (*xml));
    for (int p = 0; p < ghostkit::numPads; ++p)
    {
        const juce::File f (apvts.state.getProperty ("sample_" + juce::String (ghostkit::pads[p].id)).toString());
        if (f.existsAsFile()) loadSample (p, f);
        else { const juce::SpinLock::ScopedLockType sl (sampleLock); samples[(size_t) p].reset(); }
    }
}

juce::AudioProcessorEditor* GhostKitAudioProcessor::createEditor() { return new GhostKitAudioProcessorEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()           { return new GhostKitAudioProcessor(); }
