#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Dsp/FactorySources.h"

const juce::Identifier MirrorProcessor::sourceProperty { "source" };

namespace
{
    const juce::String kFactoryPrefix = "factory:";
    const juce::String kDefaultSource = "factory:Saw Pluck";
    const juce::String kRecordedPrefix = "recorded:";
    constexpr const char* kStateMagic = "MIRR";

    using PRange = juce::NormalisableRange<float>;

    PRange skewed (float lo, float hi, float centre, float step = 0.0f)
    {
        PRange r (lo, hi, step);
        r.setSkewForCentre (centre);
        return r;
    }

    juce::MemoryBlock encodeFlac (const std::vector<float>& audio, double rate)
    {
        juce::MemoryBlock block;
        juce::FlacAudioFormat flac;
        auto* stream = new juce::MemoryOutputStream (block, false);
        std::unique_ptr<juce::AudioFormatWriter> writer (flac.createWriterFor (stream, rate, 1, 24, {}, 0));
        if (writer == nullptr)
        {
            delete stream;
            return {};
        }
        const float* channels[1] = { audio.data() };
        writer->writeFromFloatArrays (channels, 1, (int) audio.size());
        writer.reset();         // cierra el stream y termina el bloque
        return block;
    }

    bool decodeFlac (const juce::MemoryBlock& block, std::vector<float>& audio, double& rate)
    {
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::AudioFormatReader> reader (
            flac.createReaderFor (new juce::MemoryInputStream (block, false), true));
        if (reader == nullptr || reader->lengthInSamples <= 0)
            return false;

        rate = reader->sampleRate;
        juce::AudioBuffer<float> buf (1, (int) reader->lengthInSamples);
        reader->read (&buf, 0, buf.getNumSamples(), 0, true, false);
        audio.assign (buf.getReadPointer (0), buf.getReadPointer (0) + buf.getNumSamples());
        return true;
    }
}

//==============================================================================
MirrorProcessor::MirrorProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "MirrorState", createParameterLayout()),
      presetManager (apvts, "Mirror", makeFactoryPresets(), { { sourceProperty.toString(), kDefaultSource } })
{
    formats.registerBasicFormats();

    typeParam      = apvts.getRawParameterValue ("type");
    qualityParam   = apvts.getRawParameterValue ("quality");
    rootParam      = apvts.getRawParameterValue ("root");
    startParam     = apvts.getRawParameterValue ("start");
    endParam       = apvts.getRawParameterValue ("end");
    speedParam     = apvts.getRawParameterValue ("speed");
    loopParam      = apvts.getRawParameterValue ("loop");
    loopStartParam = apvts.getRawParameterValue ("loopStart");
    loopEndParam   = apvts.getRawParameterValue ("loopEnd");
    coarseParam    = apvts.getRawParameterValue ("coarse");
    fineParam      = apvts.getRawParameterValue ("fine");
    flatParam      = apvts.getRawParameterValue ("flat");
    sinesParam     = apvts.getRawParameterValue ("sines");
    noiseParam     = apvts.getRawParameterValue ("noise");
    brightParam    = apvts.getRawParameterValue ("bright");
    formantParam   = apvts.getRawParameterValue ("formant");
    keepParam      = apvts.getRawParameterValue ("keep");
    inharmParam    = apvts.getRawParameterValue ("inharm");
    attackParam    = apvts.getRawParameterValue ("attack");
    decayParam     = apvts.getRawParameterValue ("decay");
    sustainParam   = apvts.getRawParameterValue ("sustain");
    releaseParam   = apvts.getRawParameterValue ("release");
    velocityParam  = apvts.getRawParameterValue ("velocity");
    voicesParam    = apvts.getRawParameterValue ("voices");
    unisonParam    = apvts.getRawParameterValue ("unison");
    detuneParam    = apvts.getRawParameterValue ("detune");
    widthParam     = apvts.getRawParameterValue ("width");
    glideParam     = apvts.getRawParameterValue ("glide");
    outParam       = apvts.getRawParameterValue ("out");

    for (auto& p : playheads)
        p.store (0.0f);

    synth.prepare (44100.0);
    startTimerHz (20);
}

MirrorProcessor::~MirrorProcessor()
{
    stopTimer();
    if (currentCancel != nullptr)
        currentCancel->store (true);
    pool.removeAllJobs (true, 10000);
}

//==============================================================================
juce::StringArray MirrorProcessor::getTypeNames()
{
    juce::StringArray s;
    for (int t = 0; t < (int) mirror::SourceType::count; ++t)
        s.add (mirror::sourceTypeName (t));
    return s;
}

juce::StringArray MirrorProcessor::getQualityNames()
{
    juce::StringArray s;
    for (int q = 0; q < (int) mirror::Quality::count; ++q)
        s.add (mirror::qualityName (q));
    return s;
}

juce::String MirrorProcessor::noteName (int midiNote)
{
    static const char* const names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[((midiNote % 12) + 12) % 12]) + juce::String (midiNote / 12 - 2);
}

juce::StringArray MirrorProcessor::getRootNames()
{
    juce::StringArray s { "Auto" };
    for (int n = 12; n <= 119; ++n)
        s.add (noteName (n));
    return s;
}

juce::AudioProcessorValueTreeState::ParameterLayout MirrorProcessor::createParameterLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    auto percent = [] (float v, int) { return String (v, 0) + " %"; };
    auto seconds = [] (float v, int)
    {
        return v < 1.0f ? String (v * 1000.0f, v < 0.01f ? 1 : 0) + " ms" : String (v, 2) + " s";
    };

    // Fuente
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "type", 1 }, "Sound Type", getTypeNames(), 0));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "quality", 1 }, "Quality", getQualityNames(), 1));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "root", 1 }, "Root Note", getRootNames(), 0));

    // Reproducción
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "start", 1 }, "Start", PRange (0.0f, 100.0f, 0.01f), 0.0f,
                                                        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "end", 1 }, "End", PRange (0.0f, 100.0f, 0.01f), 100.0f,
                                                        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "speed", 1 }, "Speed", skewed (0.0f, 400.0f, 100.0f, 0.1f), 100.0f,
                                                        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "loop", 1 }, "Loop", StringArray { "Off", "Loop", "Ping-Pong" }, 0));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "loopStart", 1 }, "Loop Start", PRange (0.0f, 100.0f, 0.01f), 0.0f,
                                                        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "loopEnd", 1 }, "Loop End", PRange (0.0f, 100.0f, 0.01f), 100.0f,
                                                        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "coarse", 1 }, "Coarse", -24, 24, 0,
                                                      AudioParameterIntAttributes().withLabel ("st")));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "fine", 1 }, "Fine", PRange (-100.0f, 100.0f, 0.1f), 0.0f,
                                                        AudioParameterFloatAttributes().withLabel ("ct")));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "flat", 1 }, "Flat Pitch", false));

    // Timbre
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "sines", 1 }, "Tone", PRange (0.0f, 200.0f, 0.1f), 100.0f,
                                                        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "noise", 1 }, "Noise", PRange (0.0f, 200.0f, 0.1f), 100.0f,
                                                        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "bright", 1 }, "Bright", PRange (-6.0f, 6.0f, 0.01f), 0.0f,
                                                        AudioParameterFloatAttributes().withLabel ("dB/oct")));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "formant", 1 }, "Formant", PRange (-12.0f, 12.0f, 0.01f), 0.0f,
                                                        AudioParameterFloatAttributes().withLabel ("st")));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "keep", 1 }, "Keep Formants", false));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "inharm", 1 }, "Inharmonic", PRange (-100.0f, 100.0f, 0.1f), 0.0f,
                                                        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (percent)));

    // Amplitud
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "attack", 1 }, "Attack", skewed (0.0f, 10.0f, 0.5f, 0.0001f), 0.003f,
                                                        AudioParameterFloatAttributes().withLabel ("s").withStringFromValueFunction (seconds)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "decay", 1 }, "Decay", skewed (0.001f, 10.0f, 0.6f, 0.0001f), 0.4f,
                                                        AudioParameterFloatAttributes().withLabel ("s").withStringFromValueFunction (seconds)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "sustain", 1 }, "Sustain", PRange (0.0f, 100.0f, 0.1f), 100.0f,
                                                        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Release", skewed (0.002f, 10.0f, 0.6f, 0.0001f), 0.15f,
                                                        AudioParameterFloatAttributes().withLabel ("s").withStringFromValueFunction (seconds)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "velocity", 1 }, "Velocity", PRange (0.0f, 100.0f, 0.1f), 60.0f,
                                                        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (percent)));

    // Voces
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "voices", 1 }, "Voices", 1, mirror::Synth::kMaxVoices, 8));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "unison", 1 }, "Unison", 1, mirror::Synth::kMaxUnison, 1));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "detune", 1 }, "Detune", PRange (0.0f, 100.0f, 0.1f), 15.0f,
                                                        AudioParameterFloatAttributes().withLabel ("ct")));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "width", 1 }, "Width", PRange (0.0f, 100.0f, 0.1f), 60.0f,
                                                        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "glide", 1 }, "Glide", skewed (0.0f, 2.0f, 0.25f, 0.0001f), 0.0f,
                                                        AudioParameterFloatAttributes().withLabel ("s").withStringFromValueFunction (seconds)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "out", 1 }, "Output", PRange (-36.0f, 6.0f, 0.1f), 0.0f,
                                                        AudioParameterFloatAttributes().withLabel ("dB")));

    return { p.begin(), p.end() };
}

//==============================================================================
std::vector<casq::FactoryPreset> MirrorProcessor::makeFactoryPresets()
{
    // type: 0 Auto, 1 Tonal, 2 Bell, 3 Voice, 4 Drums, 5 Texture | loop: 0 Off, 1 Loop, 2 Ping-Pong
    // root: 0 = Auto, índice = nota - 11 (C3 = 60 -> 49)
    auto src = [] (const char* name) { return std::vector<std::pair<juce::String, juce::String>> { { "source", kFactoryPrefix + name } }; };

    return {
        { "Mirror Pluck",  { { "type", 1 }, { "release", 0.25f } }, src ("Saw Pluck") },
        { "Glass Keys",    { { "type", 2 }, { "attack", 0.002f }, { "decay", 2.5f }, { "sustain", 0.0f }, { "release", 1.2f },
                             { "bright", 0.5f } }, src ("Glass Bell") },
        { "Choir Ahh",     { { "type", 3 }, { "keep", 1.0f }, { "loop", 1 }, { "loopStart", 30.0f }, { "loopEnd", 85.0f },
                             { "attack", 0.25f }, { "release", 0.8f }, { "unison", 2 }, { "detune", 10.0f } }, src ("Vowel Choir") },
        { "Frozen Choir",  { { "type", 3 }, { "keep", 1.0f }, { "speed", 0.0f }, { "start", 45.0f }, { "attack", 0.8f },
                             { "release", 2.5f }, { "unison", 3 }, { "detune", 18.0f }, { "width", 80.0f } }, src ("Vowel Choir") },
        { "Spectral Pad",  { { "type", 5 }, { "root", 49 }, { "speed", 10.0f }, { "loop", 2 }, { "loopStart", 15.0f }, { "loopEnd", 85.0f },
                             { "attack", 1.0f }, { "release", 3.0f }, { "unison", 4 }, { "detune", 12.0f }, { "width", 100.0f } }, src ("Vowel Choir") },
        { "Reese Growl",   { { "type", 1 }, { "loop", 1 }, { "loopStart", 20.0f }, { "loopEnd", 80.0f }, { "voices", 1 },
                             { "glide", 0.06f }, { "unison", 2 }, { "detune", 20.0f }, { "width", 40.0f } }, src ("Reese Bass") },
        { "Formant Bass",  { { "type", 1 }, { "formant", -5.0f }, { "keep", 1.0f }, { "loop", 1 }, { "loopStart", 10.0f },
                             { "loopEnd", 40.0f }, { "voices", 1 }, { "glide", 0.04f }, { "speed", 60.0f } }, src ("Saw Pluck") },
        { "Hollow Lead",   { { "type", 1 }, { "voices", 1 }, { "glide", 0.08f }, { "flat", 1.0f }, { "loop", 1 },
                             { "loopStart", 20.0f }, { "loopEnd", 90.0f }, { "release", 0.3f } }, src ("Square Lead") },
        { "Metal Shimmer", { { "type", 2 }, { "speed", 25.0f }, { "loop", 2 }, { "loopStart", 5.0f }, { "loopEnd", 60.0f },
                             { "inharm", 25.0f }, { "attack", 0.4f }, { "release", 3.0f }, { "unison", 3 }, { "detune", 8.0f },
                             { "bright", 1.0f } }, src ("Glass Bell") },
        { "Kick Tuned",    { { "type", 4 }, { "root", 49 }, { "release", 0.1f } }, src ("Deep Kick") },
        { "Snare Stretch", { { "type", 4 }, { "root", 49 }, { "speed", 35.0f }, { "release", 0.3f } }, src ("Snare") },
        { "Wind Drone",    { { "type", 5 }, { "root", 49 }, { "loop", 2 }, { "loopStart", 10.0f }, { "loopEnd", 90.0f },
                             { "attack", 1.5f }, { "release", 3.0f }, { "unison", 2 }, { "width", 100.0f } }, src ("Wind Texture") },
    };
}

//==============================================================================
void MirrorProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentRate = sampleRate;
    if ((int) recordBuffer.size() != (int) (mirror::kMaxSeconds * sampleRate))
    {
        recordState.store (kRecIdle);
        recordBuffer.assign ((size_t) (mirror::kMaxSeconds * sampleRate), 0.0f);
    }
    synth.prepare (sampleRate);
    synth.setModel (audioModel.get());
    renderBuffer.setSize (2, juce::jmax (1, samplesPerBlock));
    outGain.reset (sampleRate, 0.05);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outParam->load()));
}

bool MirrorProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;
    // Entrada de sidechain (para REC): apagada, mono o estéreo
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

mirror::SynthParams MirrorProcessor::readParams() const noexcept
{
    mirror::SynthParams p;
    p.start = startParam->load() * 0.01f;
    p.end = endParam->load() * 0.01f;
    p.speed = speedParam->load() * 0.01f;
    p.loop = (mirror::LoopMode) juce::jlimit (0, 2, (int) loopParam->load());
    p.loopStart = loopStartParam->load() * 0.01f;
    p.loopEnd = loopEndParam->load() * 0.01f;
    p.transpose = coarseParam->load() + fineParam->load() * 0.01f;
    p.flatPitch = flatParam->load() > 0.5f;
    p.rootNote = rootIndexToNote ((int) rootParam->load());

    p.sines = sinesParam->load() * 0.01f;
    p.noise = noiseParam->load() * 0.01f;
    p.bright = brightParam->load();
    p.formant = formantParam->load();
    p.keepFormants = keepParam->load() > 0.5f;
    p.inharm = inharmParam->load() * 0.01f;

    p.attack = attackParam->load();
    p.decay = decayParam->load();
    p.sustain = sustainParam->load() * 0.01f;
    p.release = releaseParam->load();
    p.velocity = velocityParam->load() * 0.01f;

    p.voices = (int) voicesParam->load();
    p.unison = (int) unisonParam->load();
    p.detune = detuneParam->load();
    p.width = widthParam->load() * 0.01f;
    p.glide = glideParam->load();
    p.gain = 1.0f;
    return p;
}

void MirrorProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
        synth.noteOn (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())
        synth.noteOff (m.getNoteNumber());
    else if (m.isSustainPedalOn())
        synth.setSustainPedal (true);
    else if (m.isSustainPedalOff())
        synth.setSustainPedal (false);
    else if (m.isAllNotesOff() || m.isAllSoundOff())
        synth.allNotesOff();
    else if (m.isPitchWheel())
        synth.setPitchBend ((float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f);
}

void MirrorProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    // REC: graba la entrada de sidechain (antes de escribir la salida, que comparte el búfer)
    // Se lee TODA entrada que mande el host (Live puede mandar el sidechain por el bus principal o el auxiliar)
    const int recState = recordState.load();
    const int inChans = juce::jmin (getTotalNumInputChannels(), buffer.getNumChannels());
    {
        float peak = 0.0f;
        for (int c = 0; c < inChans; ++c)
            peak = juce::jmax (peak, buffer.getMagnitude (c, 0, buffer.getNumSamples()));
        inputPeak.store (peak);
        if (peak > 0.0001f)
            inputSeenCounter.store (0);
        else
            inputSeenCounter.fetch_add (1);
    }
    if ((recState == kRecArmed || recState == kRecRecording) && inChans > 0)
    {
        juce::AudioBuffer<float> sc (buffer.getArrayOfWritePointers(), inChans, buffer.getNumSamples());
        const int chans = inChans;
        {
            int state = recState;
            int pos = recordLength.load();
            const int cap = (int) recordBuffer.size();
            for (int i = 0; i < sc.getNumSamples(); ++i)
            {
                float v = 0.0f;
                for (int c = 0; c < chans; ++c)
                    v += sc.getSample (c, i);
                v /= (float) chans;
                if (state == kRecArmed && std::abs (v) > 0.003f)       // empieza con el primer sonido (> -50 dB)
                    state = kRecRecording;
                if (state == kRecRecording)
                {
                    if (pos >= cap)
                    {
                        state = kRecDone;
                        break;
                    }
                    recordBuffer[(size_t) pos++] = v;
                }
            }
            recordLength.store (pos);
            if (state != recState)
                recordState.store (state);
        }
    }

    // ¿Hay un modelo nuevo? (sin bloquear: si el hilo de mensajes lo tiene tomado, se intenta en el próximo bloque)
    if (swapLock.tryEnter())
    {
        if (pendingModel != nullptr && retiredModel == nullptr)
        {
            retiredModel = std::move (audioModel);
            audioModel = std::move (pendingModel);
            synth.setModel (audioModel.get());
        }
        swapLock.exit();
    }

    synth.setParams (readParams());

    const int numSamples = buffer.getNumSamples();
    if (renderBuffer.getNumSamples() < numSamples)
        renderBuffer.setSize (2, numSamples, false, false, true);

    float* left = renderBuffer.getWritePointer (0);
    float* right = renderBuffer.getWritePointer (1);

    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = juce::jlimit (0, numSamples, meta.samplePosition);
        if (at > pos)
        {
            synth.render (left + pos, right + pos, at - pos);
            pos = at;
        }
        handleMidi (meta.getMessage());
    }
    if (pos < numSamples)
        synth.render (left + pos, right + pos, numSamples - pos);

    outGain.setTargetValue (juce::Decibels::decibelsToGain (outParam->load(), -36.0f));
    for (int i = 0; i < numSamples; ++i)
    {
        const float g = outGain.getNextValue();
        left[i] *= g;
        right[i] *= g;
    }

    if (buffer.getNumChannels() >= 2)
    {
        buffer.copyFrom (0, 0, left, numSamples);
        buffer.copyFrom (1, 0, right, numSamples);
        for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
            buffer.clear (ch, 0, numSamples);
    }
    else if (buffer.getNumChannels() == 1)
    {
        buffer.copyFrom (0, 0, left, numSamples, 0.5f);
        buffer.addFrom (0, 0, right, numSamples, 0.5f);
    }

    // Posiciones para la interfaz
    float heads[mirror::Synth::kMaxVoices];
    const int count = synth.getPlayheads (heads, mirror::Synth::kMaxVoices);
    for (int i = 0; i < count; ++i)
        playheads[(size_t) i].store (heads[i], std::memory_order_relaxed);
    numPlayheads.store (count, std::memory_order_release);
}

int MirrorProcessor::getPlayheads (float* out, int maxCount) const noexcept
{
    const int count = juce::jmin (maxCount, numPlayheads.load (std::memory_order_acquire));
    for (int i = 0; i < count; ++i)
        out[i] = playheads[(size_t) i].load (std::memory_order_relaxed);
    return count;
}

//==============================================================================
bool MirrorProcessor::canLoad (const juce::String& path) const
{
    const auto ext = juce::File (path).getFileExtension().toLowerCase();
    return ext == ".aifc" || formats.findFormatForFileExtension (ext) != nullptr;
}

//==============================================================================
// Sample Doctor: revisa archivos que el lector normal no abre, explica por qué y los lee igual si puede
namespace
{
    bool readBytes (const juce::File& file, std::vector<uint8_t>& bytes)
    {
        constexpr juce::int64 kMaxBytes = 400 * 1024 * 1024;
        juce::FileInputStream in (file);
        if (! in.openedOk())
            return false;
        const auto size = juce::jmin (in.getTotalLength(), kMaxBytes);
        bytes.resize ((size_t) size);
        return size == 0 || in.read (bytes.data(), (int) size) == (int) size;
    }
}

mirror::doctor::Report MirrorProcessor::checkFile (const juce::File& file, mirror::doctor::Decoded* decoded) const
{
    std::vector<uint8_t> bytes;
    if (! readBytes (file, bytes))
    {
        mirror::doctor::Report r;
        r.problems.push_back ("The file can't be opened (it may be in use by another program, or you don't have permission).");
        r.advice = "Close other programs that use it, or copy it to another folder and try again.";
        return r;
    }
    auto r = mirror::doctor::examine (bytes, decoded, mirror::kMaxSeconds);

    // ¿Lo abre el lector normal?
    std::unique_ptr<juce::AudioFormatReader> reader (const_cast<juce::AudioFormatManager&> (formats).createReaderFor (file));
    const bool normalOk = reader != nullptr && reader->lengthInSamples > 0;
    if (normalOk && r.problems.empty())
        r.advice = "This file looks fine: Mirror can load it.";
    else if (normalOk)
        r.advice = r.advice.empty() ? "Mirror can load it, but the problems above may affect how it sounds." : r.advice;
    else if (r.decodable)
        r.advice = "The normal reader can't open it, but the troubleshooter can: Mirror will load it this way. "
                   "You can also save a fixed WAV copy.";
    return r;
}

bool MirrorProcessor::saveFixedCopy (const juce::File& file, juce::File& saved, juce::String& error)
{
    std::vector<float> mono;
    double rate = 44100.0;
    juce::AudioBuffer<float> buffer;

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader != nullptr && reader->lengthInSamples > 0)
    {
        rate = reader->sampleRate;
        buffer.setSize ((int) juce::jmax (1u, reader->numChannels), (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (600.0 * rate)));
        reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
    }
    else
    {
        mirror::doctor::Decoded d;
        std::vector<uint8_t> bytes;
        if (! readBytes (file, bytes))
        {
            error = "Can't open " + file.getFileName();
            return false;
        }
        const auto r = mirror::doctor::examine (bytes, &d, 600.0);
        if (! r.decodable)
        {
            error = "The troubleshooter can't read this file either.\n\n" + juce::String (r.text());
            return false;
        }
        rate = d.sampleRate;
        buffer.setSize ((int) d.channels.size(), d.numFrames());
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            buffer.copyFrom (c, 0, d.channels[(size_t) c].data(), d.numFrames());
    }

    saved = file.getParentDirectory().getNonexistentChildFile (file.getFileNameWithoutExtension() + " fixed", ".wav", false);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> out (saved.createOutputStream());
    if (out == nullptr)
    {
        error = "Can't write in " + file.getParentDirectory().getFullPathName();
        return false;
    }
    const int sr = juce::jlimit (8000, 384000, (int) std::lround (rate));
    std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (out.get(), sr, (unsigned int) buffer.getNumChannels(), 24, {}, 0));
    if (writer == nullptr)
    {
        error = "Can't create the WAV file";
        return false;
    }
    out.release();
    writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    return true;
}

bool MirrorProcessor::readAudioFile (const juce::File& file, std::vector<float>& audio, double& rate, juce::String& error)
{
    if (! file.existsAsFile())
    {
        error = "File not found: " + file.getFileName();
        return false;
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
    {
        // El lector normal no pudo: lo intenta el Sample Doctor (más tolerante)
        mirror::doctor::Decoded d;
        const auto report = checkFile (file, &d);
        lastReport = report.text();
        if (! report.decodable || d.numFrames() == 0)
        {
            error = "Mirror can't read " + file.getFileName() + "\n\n" + juce::String (report.text());
            return false;
        }
        rate = d.sampleRate;
        const int frames = d.numFrames();
        audio.assign ((size_t) frames, 0.0f);
        for (const auto& ch : d.channels)
            for (int i = 0; i < frames; ++i)
                audio[(size_t) i] += ch[(size_t) i] / (float) d.channels.size();
        fixedByDoctor = true;
        return true;
    }

    rate = reader->sampleRate > 0.0 ? reader->sampleRate : 44100.0;
    const auto length = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (mirror::kMaxSeconds * rate));
    if (length <= 0)
    {
        error = file.getFileName() + " is empty";
        return false;
    }

    const int channels = juce::jmax (1, (int) reader->numChannels);
    juce::AudioBuffer<float> buf (channels, length);
    reader->read (&buf, 0, length, 0, true, true);

    audio.assign ((size_t) length, 0.0f);
    for (int ch = 0; ch < channels; ++ch)
    {
        const float* src = buf.getReadPointer (ch);
        for (int i = 0; i < length; ++i)
            audio[(size_t) i] += src[i] / (float) channels;
    }
    return true;
}

bool MirrorProcessor::resolveSource (const juce::String& key, std::vector<float>& audio, double& rate, juce::String& error)
{
    if (key.startsWith (kFactoryPrefix))
    {
        rate = mirror::kFactoryRate;
        audio = mirror::generateFactorySource (key.fromFirstOccurrenceOf (kFactoryPrefix, false, false).toStdString(), rate);
        if (audio.empty())
            error = "Unknown factory sound";
        return ! audio.empty();
    }

    if (key == embeddedKey && ! embeddedAudio.empty())
    {
        audio = embeddedAudio;
        rate = embeddedRate;
        return true;
    }

    if (key.startsWith (kRecordedPrefix))
    {
        error = "Recording not found in this project";
        return false;
    }
    return readAudioFile (juce::File (key), audio, rate, error);
}

juce::String MirrorProcessor::getSourceName() const
{
    const auto key = apvts.state.getProperty (sourceProperty).toString();
    if (key.startsWith (kFactoryPrefix))
        return key.fromFirstOccurrenceOf (kFactoryPrefix, false, false);
    if (key.startsWith (kRecordedPrefix))
        return key.fromFirstOccurrenceOf (kRecordedPrefix, false, false);
    return juce::File (key).getFileName();
}

void MirrorProcessor::setParam (const juce::String& id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

void MirrorProcessor::applyTypeDefaults (mirror::SourceType type)
{
    using T = mirror::SourceType;
    setParam ("keep", type == T::Voice ? 1.0f : 0.0f);

    // Golpes y texturas no tienen una nota clara: C3 = altura original (como en un sampler)
    setParam ("root", (type == T::Drums || type == T::Texture) ? 49.0f : 0.0f);

    if (type == T::Texture && loopParam->load() < 0.5f)
    {
        setParam ("loop", 2.0f);
        setParam ("loopStart", 10.0f);
        setParam ("loopEnd", 90.0f);
    }
}

bool MirrorProcessor::loadFile (const juce::File& file, mirror::SourceType type, juce::String& error)
{
    fixedByDoctor = false;
    std::vector<float> audio;
    double rate = 44100.0;
    if (! readAudioFile (file, audio, rate, error))
    {
        status = error;
        return false;
    }
    loadAudio (std::move (audio), rate, file.getFullPathName(), type);
    if (fixedByDoctor)
        status = "Loaded with the sample troubleshooter (the normal reader couldn't open it)";
    return true;
}

//==============================================================================
// REC por sidechain
void MirrorProcessor::toggleRecording()
{
    const int s = recordState.load();
    if (s == kRecIdle || s == kRecDone)
    {
        recordLength.store (0);
        recordState.store (kRecArmed);
    }
    else if (s == kRecArmed)
        recordState.store (kRecIdle);
    else if (s == kRecRecording)
        recordState.store (kRecDone);
}

bool MirrorProcessor::isSidechainConnected() const
{
    return getTotalNumInputChannels() > 0;
}

bool MirrorProcessor::isInputArriving() const
{
    // ~1,5 s sin señal = no llega nada
    return inputSeenCounter.load() < (int) (1.5 * currentRate / juce::jmax (1, getBlockSize()));
}

bool MirrorProcessor::takeFinishedRecording()
{
    if (recordState.load() != kRecDone)
        return false;
    recordState.store (kRecIdle);
    const int n = recordLength.load();
    if (n < (int) (0.2 * currentRate))
    {
        status = "Recording too short";
        return false;
    }
    pendingRecording.assign (recordBuffer.begin(), recordBuffer.begin() + n);
    return true;
}

void MirrorProcessor::loadRecording (mirror::SourceType type)
{
    if (pendingRecording.empty())
        return;
    const auto name = "Recording " + juce::Time::getCurrentTime().formatted ("%H-%M-%S");
    loadAudio (std::move (pendingRecording), currentRate, kRecordedPrefix + name, type);
    pendingRecording.clear();
}

void MirrorProcessor::loadAudio (std::vector<float> audio, double rate, const juce::String& key, mirror::SourceType type)
{
    sourceAudio = std::move (audio);
    sourceRate = rate;
    loadedKey = key;

    // Queda como "embebido" para guardarlo en el proyecto
    embeddedAudio = sourceAudio;
    embeddedRate = sourceRate;
    embeddedKey = loadedKey;

    setParam ("type", (float) (int) type);
    if (type != mirror::SourceType::Auto)
        applyTypeDefaults (type);
    defaultsAfterAnalysis = (type == mirror::SourceType::Auto);

    apvts.state.setProperty (sourceProperty, loadedKey, nullptr);
    startAnalysis();
}

//==============================================================================
void MirrorProcessor::startAnalysis()
{
    if (sourceAudio.empty())
        return;

    if (currentCancel != nullptr)
        currentCancel->store (true);

    auto cancel = std::make_shared<std::atomic<bool>> (false);
    currentCancel = cancel;

    analysedType = (int) typeParam->load();
    analysedQuality = (int) qualityParam->load();
    lastTypeSeen = analysedType;
    lastQualitySeen = analysedQuality;

    auto audio = sourceAudio;
    const double rate = sourceRate;
    const auto type = (mirror::SourceType) analysedType;
    const auto quality = (mirror::Quality) analysedQuality;

    analysing.store (true);
    status = "Analysing...";

    pool.addJob ([this, audio = std::move (audio), rate, type, quality, cancel]() mutable
    {
        auto model = mirror::analyze (std::move (audio), rate, type, quality, cancel.get());
        if (model != nullptr && ! cancel->load())
        {
            const juce::SpinLock::ScopedLockType lock (resultLock);
            finishedModel = std::move (model);
        }
    });
}

void MirrorProcessor::timerCallback()
{
    // 1) Liberar el modelo que el audio ya dejó de usar (aquí, no en el hilo de audio)
    {
        std::shared_ptr<const mirror::Model> toFree;
        {
            const juce::SpinLock::ScopedLockType lock (swapLock);
            toFree = std::move (retiredModel);
        }
    }

    // 2) ¿Terminó un análisis?
    std::shared_ptr<mirror::Model> done;
    {
        const juce::SpinLock::ScopedLockType lock (resultLock);
        done = std::move (finishedModel);
    }
    if (done != nullptr)
    {
        displayModel = done;
        {
            const juce::SpinLock::ScopedLockType lock (swapLock);
            pendingModel = done;
        }
        ++modelVersion;
        analysing.store (false);
        status = {};

        if (defaultsAfterAnalysis)
        {
            defaultsAfterAnalysis = false;
            applyTypeDefaults (done->type);
        }
    }

    // 3) ¿Cambió la fuente (preset, proyecto)?
    const auto key = apvts.state.getProperty (sourceProperty, kDefaultSource).toString();
    if (key != loadedKey)
    {
        loadedKey = key;
        std::vector<float> audio;
        double rate = 44100.0;
        juce::String error;
        if (resolveSource (key, audio, rate, error))
        {
            sourceAudio = std::move (audio);
            sourceRate = rate;
            startAnalysis();
        }
        else
        {
            status = error;
        }
        return;
    }

    // 4) ¿Cambió el tipo o la calidad? (se espera un momento por si el usuario sigue moviéndolo)
    const int type = (int) typeParam->load();
    const int quality = (int) qualityParam->load();
    if (type != lastTypeSeen || quality != lastQualitySeen)
    {
        lastTypeSeen = type;
        lastQualitySeen = quality;
        settingsChangedAt = juce::Time::getMillisecondCounter();
    }

    if ((type != analysedType || quality != analysedQuality)
        && juce::Time::getMillisecondCounter() - settingsChangedAt > 250)
        startAnalysis();
}

//==============================================================================
void MirrorProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();

    // El sample del usuario va dentro del proyecto
    const auto key = state.getProperty (sourceProperty).toString();
    if (! key.startsWith (kFactoryPrefix) && key == embeddedKey && ! embeddedAudio.empty())
    {
        juce::ValueTree embed ("EMBED");
        embed.setProperty ("key", key, nullptr);
        embed.setProperty ("rate", embeddedRate, nullptr);

        auto flac = encodeFlac (embeddedAudio, embeddedRate);
        if (flac.getSize() > 0)
            embed.setProperty ("flac", juce::var (std::move (flac)), nullptr);
        else
            embed.setProperty ("pcm", juce::var (juce::MemoryBlock (embeddedAudio.data(), embeddedAudio.size() * sizeof (float))), nullptr);

        state.appendChild (embed, nullptr);
    }

    juce::MemoryOutputStream out (destData, false);
    out.write (kStateMagic, 4);
    state.writeToStream (out);
}

void MirrorProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (sizeInBytes < 4 || std::memcmp (data, kStateMagic, 4) != 0)
        return;

    auto state = juce::ValueTree::readFromData (static_cast<const char*> (data) + 4, (size_t) sizeInBytes - 4);
    if (! state.isValid() || ! state.hasType (apvts.state.getType()))
        return;

    auto embed = state.getChildWithName ("EMBED");
    if (embed.isValid())
    {
        std::vector<float> audio;
        double rate = (double) embed.getProperty ("rate", 44100.0);
        bool ok = false;

        if (auto* flac = embed.getProperty ("flac").getBinaryData())
            ok = decodeFlac (*flac, audio, rate);
        else if (auto* pcm = embed.getProperty ("pcm").getBinaryData())
        {
            audio.resize (pcm->getSize() / sizeof (float));
            std::memcpy (audio.data(), pcm->getData(), audio.size() * sizeof (float));
            ok = ! audio.empty();
        }

        if (ok)
        {
            embeddedAudio = std::move (audio);
            embeddedRate = rate;
            embeddedKey = embed.getProperty ("key").toString();
        }
        state.removeChild (embed, nullptr);
    }

    apvts.replaceState (state);
    loadedKey = {};          // fuerza a recargar la fuente en el próximo tick
}

//==============================================================================
juce::AudioProcessorEditor* MirrorProcessor::createEditor()
{
    return new MirrorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MirrorProcessor();
}
