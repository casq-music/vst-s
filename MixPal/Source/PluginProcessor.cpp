#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <random>

using namespace mixpal;

namespace
{
    using PRange = juce::NormalisableRange<float>;

    PRange skewed (float lo, float hi, float centre)
    {
        PRange r (lo, hi);
        r.setSkewForCentre (centre);
        return r;
    }

    constexpr float kEqDefaultFreq[kEqBands] = { 100.0f, 250.0f, 500.0f, 1000.0f, 2500.0f, 5000.0f, 8000.0f };
    constexpr float kHubAnalysisSeconds = 20.0f;

    juce::String eqId (int band, char what) { return "eq" + juce::String (band) + juce::String::charToString (what); }

    std::uint64_t randomId()
    {
        std::random_device rd;
        std::uint64_t v = 0;
        while (v == 0)
            v = ((std::uint64_t) rd() << 32) ^ (std::uint64_t) rd() ^ (std::uint64_t) juce::Time::getHighResolutionTicks();
        return v;
    }

    juce::String floatsToString (const float* v, int n)
    {
        juce::StringArray s;
        for (int i = 0; i < n; ++i)
            s.add (juce::String (v[i], 2));
        return s.joinIntoString (",");
    }

    void stringToFloats (const juce::String& str, float* v, int n)
    {
        auto parts = juce::StringArray::fromTokens (str, ",", "");
        for (int i = 0; i < n && i < parts.size(); ++i)
            v[i] = parts[i].getFloatValue();
    }

    std::atomic<double> gBpm { 0.0 };     // tempo del proyecto (lo mismo para todas las instancias)
}

//==============================================================================
juce::StringArray MixPalProcessor::instrumentChoices()
{
    juce::StringArray s { "Auto (detect)" };
    for (int i = 0; i < kNumInstruments; ++i)
        s.add (instrumentName (i));
    return s;
}

juce::AudioProcessorValueTreeState::ParameterLayout MixPalProcessor::createParameterLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    auto percent = [] (float v, int) { return String (v, 0) + " %"; };
    auto hz = [] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz" : String (v, 0) + " Hz"; };
    auto db = [] (float v, int) { return (v > 0.0f ? "+" : "") + String (v, 1) + " dB"; };
    auto ms = [] (float v, int) { return String (v, v < 10.0f ? 1 : 0) + " ms"; };

    StringArray genres;
    for (int g = 0; g < numGenres(); ++g)
        genres.add (genreName (g));

    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Mode", StringArray { "Track", "Hub" }, 0));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "instrument", 1 }, "Instrument", instrumentChoices(), 0));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "genre", 1 }, "Genre", genres, 0));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "style", 1 }, "Style", 0, 5, 1));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "active", 1 }, "Preview / Process", false));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "compare", 1 }, "Compare To",
                                                         StringArray { "Style", "Reference 1", "Reference 2", "Reference 3" }, 0));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "amount", 1 }, "Amount", PRange (0.0f, 150.0f, 0.1f), 100.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "hpfOn", 1 }, "HPF", false));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "hpfFreq", 1 }, "HPF Freq", skewed (10.0f, 1000.0f, 100.0f), 30.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (hz)));
    for (int b = 0; b < kEqBands; ++b)
    {
        const String n = "EQ " + String (b + 1) + " ";
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { eqId (b, 'f'), 1 }, n + "Freq", skewed (20.0f, 20000.0f, 1000.0f),
                                                            kEqDefaultFreq[b], AudioParameterFloatAttributes().withStringFromValueFunction (hz)));
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { eqId (b, 'g'), 1 }, n + "Gain", PRange (-18.0f, 18.0f, 0.01f), 0.0f,
                                                            AudioParameterFloatAttributes().withStringFromValueFunction (db)));
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { eqId (b, 'q'), 1 }, n + "Q", skewed (0.1f, 16.0f, 1.0f),
                                                            (b == 0 || b == kEqBands - 1) ? 0.7f : 1.0f));
    }

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "compOn", 1 }, "Compressor", false));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "thr", 1 }, "Threshold", PRange (-60.0f, 0.0f, 0.1f), -18.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (db)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "ratio", 1 }, "Ratio", skewed (1.0f, 20.0f, 4.0f), 2.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + ":1"; })));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "attack", 1 }, "Attack", skewed (0.1f, 200.0f, 10.0f), 10.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (ms)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Release", skewed (5.0f, 2000.0f, 150.0f), 120.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (ms)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "makeup", 1 }, "Makeup", PRange (0.0f, 24.0f, 0.1f), 0.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (db)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "warmth", 1 }, "Warmth", PRange (0.0f, 100.0f, 0.1f), 0.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "gain", 1 }, "Gain", PRange (-24.0f, 24.0f, 0.1f), 0.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (db)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "unmaskDepth", 1 }, "Unmask Depth", PRange (0.0f, 12.0f, 0.1f), 6.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (db)));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "monoOn", 1 }, "Mono Bass", false));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "monoFreq", 1 }, "Mono Below", skewed (20.0f, 300.0f, 100.0f), 120.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (hz)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "width", 1 }, "Width", PRange (0.0f, 200.0f, 0.1f), 100.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "limOn", 1 }, "Limiter", false));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "drive", 1 }, "Drive", PRange (0.0f, 24.0f, 0.1f), 0.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (db)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "ceiling", 1 }, "Ceiling", PRange (-6.0f, 0.0f, 0.1f), -1.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (db)));

    // Generales de todo el plugin (como en Apex): entrada, mezcla original/procesado y salida.
    // No los toca ninguna sugerencia.
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "inTrim", 1 }, "In", PRange (-24.0f, 24.0f, 0.1f), 0.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (db)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "dryWet", 1 }, "Dry/Wet", PRange (0.0f, 100.0f, 0.1f), 100.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "outTrim", 1 }, "Out", PRange (-24.0f, 24.0f, 0.1f), 0.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (db)));

    return { p.begin(), p.end() };
}

//==============================================================================
MixPalProcessor::MixPalProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "MixPalState", createParameterLayout())
{
    formats.registerBasicFormats();

    modeParam       = apvts.getRawParameterValue ("mode");
    instrumentParam = apvts.getRawParameterValue ("instrument");
    genreParam      = apvts.getRawParameterValue ("genre");
    styleParam      = apvts.getRawParameterValue ("style");
    activeParam     = apvts.getRawParameterValue ("active");
    inTrimParam     = apvts.getRawParameterValue ("inTrim");
    dryWetParam     = apvts.getRawParameterValue ("dryWet");
    outTrimParam    = apvts.getRawParameterValue ("outTrim");
    compareParam    = apvts.getRawParameterValue ("compare");

    for (auto& d : dispIn) d.store (-120.0f);
    for (auto& d : dispOut) d.store (-120.0f);
    outBlocks.assign (1800, 0.0);

    instanceId = randomId();
    slot = Registry::instance().claim (instanceId);

    prepareToPlay (48000.0, 512);
    startTimerHz (20);
}

MixPalProcessor::~MixPalProcessor()
{
    stopTimer();
    pool.removeAllJobs (true, 10000);
    Registry::instance().release (slot);
}

bool MixPalProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void MixPalProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentRate = sampleRate;
    chain.prepare (sampleRate);
    inAnalyzer.prepare (sampleRate);
    outAnalyzer.prepare (sampleRate);
    inMeter.prepare (sampleRate);
    outMeter.prepare (sampleRate);
    keyBands.prepare (sampleRate);
    collector.prepare (sampleRate, SpectrumAnalyzer::kBins);
    dryCopy.setSize (2, juce::jmax (1, samplesPerBlock));
    inTrimGain.reset (sampleRate, 0.05);
    outTrimGain.reset (sampleRate, 0.05);
    wetAmount.reset (sampleRate, 0.05);
    inTrimGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (inTrimParam->load()));
    outTrimGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outTrimParam->load()));
    wetAmount.setCurrentAndTargetValue (dryWetParam->load() * 0.01f);
    dryDelayL.assign ((size_t) chain.getLatencySamples() + 1, 0.0f);
    dryDelayR.assign ((size_t) chain.getLatencySamples() + 1, 0.0f);
    dryDelayPos = 0;
    lastLatency = -1;
    updateLatency();
}

void MixPalProcessor::updateLatency()
{
    const int latency = getMode() == Mode::Hub ? chain.getLatencySamples() : 0;
    if (latency != lastLatency)
    {
        lastLatency = latency;
        setLatencySamples (latency);
    }
}

//==============================================================================
ChainSettings MixPalProcessor::currentSettings() const
{
    auto v = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };

    ChainSettings s;
    const bool hub = getMode() == Mode::Hub;
    s.hpfOn = v ("hpfOn") > 0.5f;
    s.hpfFreq = v ("hpfFreq");
    for (int b = 0; b < kEqBands; ++b)
    {
        s.eq[(size_t) b].freq = apvts.getRawParameterValue (eqId (b, 'f'))->load();
        s.eq[(size_t) b].gainDb = apvts.getRawParameterValue (eqId (b, 'g'))->load();
        s.eq[(size_t) b].q = apvts.getRawParameterValue (eqId (b, 'q'))->load();
    }
    s.amount = v ("amount") * 0.01f;
    s.compOn = v ("compOn") > 0.5f;
    s.threshold = v ("thr");
    s.ratio = v ("ratio");
    s.attackMs = v ("attack");
    s.releaseMs = v ("release");
    s.makeupDb = v ("makeup");
    s.warmth = v ("warmth") * 0.01f;
    s.gainDb = v ("gain");
    s.trimDb = hub ? 0.0f : trimDb.load();
    s.masterMode = hub;
    s.widthOn = hub && v ("monoOn") > 0.5f;
    s.monoBelowHz = v ("monoFreq");
    s.widthPct = v ("width");
    s.limiterOn = hub && v ("limOn") > 0.5f;
    s.limiterDriveDb = v ("drive");
    s.ceilingDb = v ("ceiling");
    s.bypass = v ("active") < 0.5f;
    return s;
}

void MixPalProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (n == 0)
        return;

    float* left = buffer.getWritePointer (0);
    float* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : left;
    const bool hub = getMode() == Mode::Hub;
    const bool active = activeParam->load() > 0.5f;

    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm())
                gBpm.store (*bpm);

    // ---- IN (antes de todo, igual que en Apex: lo que se analiza ya viene con este nivel)
    inTrimGain.setTargetValue (juce::Decibels::decibelsToGain (inTrimParam->load()));
    for (int i = 0; i < n; ++i)
    {
        const float g = inTrimGain.getNextValue();
        left[i] *= g;
        if (right != left) right[i] *= g;
    }

    // Copia de la señal original para DRY/WET (se retrasa igual que el proceso, para que no haya filtrado)
    if (dryCopy.getNumSamples() < n)
        dryCopy.setSize (2, n, false, false, true);
    {
        const int delay = hub ? chain.getLatencySamples() : 0;
        const int ringSize = (int) dryDelayL.size();
        float* dl = dryCopy.getWritePointer (0);
        float* dr = dryCopy.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float inL = left[i], inR = right[i];
            if (delay > 0 && ringSize > delay)
            {
                const int readPos = (dryDelayPos - delay + ringSize) % ringSize;
                dl[i] = dryDelayL[(size_t) readPos];
                dr[i] = dryDelayR[(size_t) readPos];
            }
            else
            {
                dl[i] = inL;
                dr[i] = inR;
            }
            if (ringSize > 0)
            {
                dryDelayL[(size_t) dryDelayPos] = inL;
                dryDelayR[(size_t) dryDelayPos] = inR;
                dryDelayPos = (dryDelayPos + 1) % ringSize;
            }
        }
    }

    // ---- Entrada: analizador, loudness y lo que escucha el asistente
    if (inAnalyzer.push (left, right, n))
    {
        const auto& d = inAnalyzer.display();
        for (size_t i = 0; i < d.size(); ++i)
            dispIn[i].store (d[i], std::memory_order_relaxed);
        collector.addFrame (inAnalyzer.bandPower(), inAnalyzer.binPower());
        if (hub && slot != nullptr)
            for (int b = 0; b < kNumBands; ++b)
                slot->bandPower[(size_t) b].store (inAnalyzer.bandPower()[(size_t) b], std::memory_order_relaxed);
    }

    double inEnergy = 0.0;
    int inBlocks = 0;
    for (int i = 0; i < n; ++i)
        if (inMeter.process (left[i], right[i]))
        {
            collector.addLoudnessBlock (inMeter.lastBlockEnergy());
            inEnergy += inMeter.lastBlockEnergy();
            ++inBlocks;
        }
    collector.addSamples (left, right, n);
    if (hub && slot != nullptr)
        slot->momentaryLufs.store (inMeter.momentary(), std::memory_order_relaxed);

    // ---- Proceso
    const auto settings = currentSettings();
    chain.setSettings (settings);

    if (hub)
    {
        std::array<UnmaskInput, kUnmaskSlots> none {};
        chain.process (left, right, n, none);      // apagado = bypass (mantiene la latencia)
    }
    else if (active)
    {
        std::array<UnmaskInput, kUnmaskSlots> unmask {};
        const float depth = apvts.getRawParameterValue ("unmaskDepth")->load();
        for (int k = 0; k < kUnmaskSlots; ++k)
        {
            const auto id = unmaskState[(size_t) k].sourceId.load (std::memory_order_relaxed);
            if (id == 0)
                continue;
            auto*& src = unmaskSourceCache[(size_t) k];
            if (src == nullptr || src->id.load (std::memory_order_relaxed) != id)
                src = Registry::instance().find (id);
            if (src == nullptr)
                continue;
            auto& u = unmask[(size_t) k];
            u.on = true;
            u.freq = unmaskState[(size_t) k].freq.load (std::memory_order_relaxed);
            u.q = unmaskState[(size_t) k].q.load (std::memory_order_relaxed);
            u.depthDb = depth;
            const int kb = KeyBands::bandFor (u.freq);
            u.keyDb = src->keyLevel[(size_t) kb].load (std::memory_order_relaxed);
            u.keyRefDb = src->keyRef[(size_t) kb].load (std::memory_order_relaxed);
        }
        chain.process (left, right, n, unmask);
    }

    // ---- DRY/WET y OUT
    wetAmount.setTargetValue (juce::jlimit (0.0f, 1.0f, dryWetParam->load() * 0.01f));
    outTrimGain.setTargetValue (juce::Decibels::decibelsToGain (outTrimParam->load()));
    {
        const float* dl = dryCopy.getReadPointer (0);
        const float* dr = dryCopy.getReadPointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float w = wetAmount.getNextValue(), g = outTrimGain.getNextValue();
            left[i] = (left[i] * w + dl[i] * (1.0f - w)) * g;
            if (right != left) right[i] = (right[i] * w + dr[i] * (1.0f - w)) * g;
        }
    }

    // ---- Salida: analizador, loudness, envolventes para las otras pistas
    if (outAnalyzer.push (left, right, n))
    {
        const auto& d = outAnalyzer.display();
        for (size_t i = 0; i < d.size(); ++i)
            dispOut[i].store (d[i], std::memory_order_relaxed);
        if (! hub && slot != nullptr)
            for (int b = 0; b < kNumBands; ++b)
                slot->bandPower[(size_t) b].store (outAnalyzer.bandPower()[(size_t) b], std::memory_order_relaxed);
    }

    double outEnergy = 0.0;
    for (int i = 0; i < n; ++i)
        if (outMeter.process (left[i], right[i]))
        {
            outEnergy += outMeter.lastBlockEnergy();
            outBlocks[(size_t) outBlockWrite] = outMeter.lastBlockEnergy();
            outBlockWrite = (outBlockWrite + 1) % (int) outBlocks.size();
            outBlockCount.store (std::min ((int) outBlocks.size(), outBlockCount.load() + 1));
        }
    outShortTerm.store (outMeter.shortTerm(), std::memory_order_relaxed);
    if (! hub && slot != nullptr)
        slot->momentaryLufs.store (outMeter.momentary(), std::memory_order_relaxed);

    keyBands.process (left, right, n);
    if (slot != nullptr)
        for (int k = 0; k < KeyBands::kCount; ++k)
        {
            slot->keyLevel[(size_t) k].store (keyBands.levelDb (k), std::memory_order_relaxed);
            slot->keyRef[(size_t) k].store (keyBands.referenceDb (k), std::memory_order_relaxed);
        }

    // ---- Igualación de nivel del PREVIEW (después de aplicar una sugerencia)
    if (! hub && active && matching.load() && inBlocks > 0 && inEnergy > 1e-7)
    {
        matchIn += inEnergy;
        matchOut += outEnergy;
        matchSeconds.store (matchSeconds.load() + 0.1f * (float) inBlocks);
        if (matchSeconds.load() >= 3.0f && matchOut > 0.0)
        {
            const float correction = (float) (10.0 * std::log10 (matchIn / matchOut));
            trimDb.store (juce::jlimit (-18.0f, 18.0f, trimDb.load() + correction));
            matching.store (false);
        }
    }
}

//==============================================================================
void MixPalProcessor::setParam (const juce::String& id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

void MixPalProcessor::applySettingsToParams (const ChainSettings& s)
{
    setParam ("hpfOn", s.hpfOn ? 1.0f : 0.0f);
    setParam ("hpfFreq", s.hpfFreq);
    for (int b = 0; b < kEqBands; ++b)
    {
        setParam (eqId (b, 'f'), s.eq[(size_t) b].freq);
        setParam (eqId (b, 'g'), s.eq[(size_t) b].gainDb);
        setParam (eqId (b, 'q'), s.eq[(size_t) b].q);
    }
    setParam ("amount", s.amount * 100.0f);
    setParam ("compOn", s.compOn ? 1.0f : 0.0f);
    setParam ("thr", s.threshold);
    setParam ("ratio", s.ratio);
    setParam ("attack", s.attackMs);
    setParam ("release", s.releaseMs);
    setParam ("makeup", s.makeupDb);
    setParam ("warmth", s.warmth * 100.0f);
    if (s.masterMode)
    {
        setParam ("monoOn", s.widthOn ? 1.0f : 0.0f);
        setParam ("monoFreq", s.monoBelowHz);
        setParam ("width", s.widthPct);
        setParam ("limOn", s.limiterOn ? 1.0f : 0.0f);
        setParam ("drive", s.limiterDriveDb);
        setParam ("ceiling", s.ceilingDb);
    }
}

Instrument MixPalProcessor::effectiveInstrument() const
{
    const int choice = (int) instrumentParam->load();
    if (choice > 0)
        return (Instrument) (choice - 1);
    return detected ? detection.instrument : Instrument::Other;
}

juce::String MixPalProcessor::getTrackName() const
{
    if (trackName.isNotEmpty())
        return trackName;
    return instrumentName ((int) effectiveInstrument());
}

void MixPalProcessor::updateTrackProperties (const TrackProperties& properties)
{
    juce::WeakReference<MixPalProcessor> weak (this);
    juce::MessageManager::callAsync ([weak, properties]
    {
        if (auto* self = weak.get())
        {
            self->trackName = properties.name;
            self->trackColour = properties.colour;
        }
    });
}

void MixPalProcessor::getDisplay (std::array<float, SpectrumAnalyzer::kDisplayPoints>& in,
                                  std::array<float, SpectrumAnalyzer::kDisplayPoints>& out) const
{
    for (size_t i = 0; i < in.size(); ++i)
    {
        in[i] = dispIn[i].load (std::memory_order_relaxed);
        out[i] = dispOut[i].load (std::memory_order_relaxed);
    }
}

//==============================================================================
// TRACK
void MixPalProcessor::startListening()
{
    collector.start (8.0f);
}

void MixPalProcessor::finishListening()
{
    collector.clearDone();
    const auto result = analyseListen (collector);
    notes.clear();
    if (! result.valid)
    {
        notes.push_back ("Not enough sound to analyse: play the track and press LISTEN again.");
        return;
    }

    detection = detectInstrument (result.features);
    detected = true;
    measured = true;
    measuredBands = result.bandDb;

    const auto inst = effectiveInstrument();
    auto sug = suggestSettings (result, inst);
    sug.settings.gainDb = apvts.getRawParameterValue ("gain")->load();
    applySettingsToParams (sug.settings);

    char head[160];
    if ((int) instrumentParam->load() == 0)
        std::snprintf (head, sizeof (head), "Detected: %s (%d%% sure). Change it above if it's wrong.",
                       instrumentName ((int) detection.instrument), (int) std::lround (detection.confidence * 100.0f));
    else
        std::snprintf (head, sizeof (head), "Treated as: %s", instrumentName ((int) inst));
    notes.push_back (head);
    for (auto& n : sug.notes)
        notes.push_back (n);

    // Con PROCESS encendido MixPal ya no cambia nada solo: el nivel del PREVIEW no se iguala
    // automáticamente (ajústalo con GAIN si hace falta)
    trimDb.store (0.0f);
    matching.store (false);
}

std::vector<std::string> MixPalProcessor::getHubAdvice() const
{
    std::vector<std::string> out;
    if (slot == nullptr)
        return out;
    const std::lock_guard<std::mutex> lock (slot->textLock);
    auto lines = juce::StringArray::fromLines (juce::String (slot->advice));
    for (const auto& l : lines)
        if (l.isNotEmpty())
            out.push_back (l.toStdString());
    return out;
}

float MixPalProcessor::getHubLevelDelta() const
{
    if (slot == nullptr)
        return 0.0f;
    const std::lock_guard<std::mutex> lock (slot->textLock);
    return slot->levelDelta;
}

void MixPalProcessor::tryHubLevel()
{
    setParam ("gain", juce::jlimit (-24.0f, 24.0f, apvts.getRawParameterValue ("gain")->load() + getHubLevelDelta()));
    setParam ("active", 1.0f);
    if (slot != nullptr)
    {
        const std::lock_guard<std::mutex> lock (slot->textLock);
        slot->levelDelta = 0.0f;
    }
}

int MixPalProcessor::getUnmaskCount() const
{
    int c = 0;
    for (const auto& u : unmaskState)
        if (u.sourceId.load() != 0)
            ++c;
    return c;
}

juce::String MixPalProcessor::getHubStyleName() const
{
    const int g = Registry::instance().hubGenre.load(), s = Registry::instance().hubStyle.load();
    if (g < 0)
        return {};
    return juce::String (genreName (g)) + " / " + styleName (g, s);
}

//==============================================================================
// HUB
std::vector<MixPalProcessor::TrackRow> MixPalProcessor::getLiveTracks() const
{
    std::vector<TrackRow> rows;
    for (auto* s : Registry::instance().liveSlots (instanceId, juce::Time::getMillisecondCounterHiRes()))
    {
        if (s->role.load() != 0)
            continue;
        TrackRow r;
        r.id = s->id.load();
        {
            const std::lock_guard<std::mutex> lock (s->textLock);
            r.name = juce::String (s->name);
        }
        r.colour = juce::Colour (s->colour.load());
        r.instrument = (Instrument) s->instrument.load();
        r.liveLufs = s->momentaryLufs.load();
        r.previewOn = s->previewOn.load() != 0;
        for (const auto& t : report.tracks)
            if (t.id == r.id)
                r.level = t.level;
        rows.push_back (r);
    }
    return rows;
}

void MixPalProcessor::setTrackPreview (std::uint64_t trackId, bool on)
{
    if (auto* s = Registry::instance().find (trackId))
    {
        s->previewRequest.store (on ? 1 : 0);
        s->previewOn.store (on ? 1 : 0);      // se ve al instante; la pista lo confirma en su próximo tick
    }
}

void MixPalProcessor::setAllPreviews (bool on)
{
    for (const auto& t : getLiveTracks())
        setTrackPreview (t.id, on);
}

int MixPalProcessor::getLiveTrackCount() const
{
    return (int) getLiveTracks().size();
}

std::array<float, kNumBands> MixPalProcessor::targetCurve() const
{
    const int c = (int) compareParam->load();
    if (c > 0 && references[(size_t) c - 1].data.valid)
        return references[(size_t) c - 1].data.bandDb;
    return makeProfile ((int) genreParam->load(), (int) styleParam->load()).tonal;
}

float MixPalProcessor::targetLoudness() const
{
    const int c = (int) compareParam->load();
    if (c > 0 && references[(size_t) c - 1].data.valid)
        return references[(size_t) c - 1].data.integratedLufs;
    return makeProfile ((int) genreParam->load(), (int) styleParam->load()).loudness;
}

juce::String MixPalProcessor::currentTargetKey() const
{
    const int c = (int) compareParam->load();
    const bool refOk = c > 0 && references[(size_t) c - 1].data.valid;
    return juce::String ((int) genreParam->load()) + "/" + juce::String ((int) styleParam->load()) + "/"
           + (refOk ? juce::String (c) + references[(size_t) c - 1].name : juce::String ("style"));
}

juce::String MixPalProcessor::targetName() const
{
    const int c = (int) compareParam->load();
    if (c > 0 && references[(size_t) c - 1].data.valid)
        return references[(size_t) c - 1].name;
    const int g = (int) genreParam->load();
    return juce::String (genreName (g)) + " / " + styleName (g, (int) styleParam->load());
}

void MixPalProcessor::applyStyleSuggestion (int genre, int style)
{
    appliedGenre = genre;
    appliedStyle = style;
    setParam ("genre", (float) genre);
    setParam ("style", (float) style);
    setParam ("compare", 0.0f);
}

void MixPalProcessor::usePreferredStyle()
{
    usingHeard = false;
    applyStyleSuggestion (preferredGenre, preferredStyle);
}

void MixPalProcessor::useHeardStyle()
{
    if (! hasHeardStyle())
        return;
    usingHeard = true;
    applyStyleSuggestion (report.styles.front().genre, report.styles.front().style);
}

juce::String MixPalProcessor::preferredStyleName() const
{
    return juce::String (genreName (preferredGenre)) + " / " + styleName (preferredGenre, preferredStyle);
}

juce::String MixPalProcessor::heardStyleName() const
{
    if (! hasHeardStyle())
        return {};
    const auto& s = report.styles.front();
    return juce::String (genreName (s.genre)) + " / " + styleName (s.genre, s.style);
}

// Si el usuario cambia las cajas a mano, eso pasa a ser su estilo preferido
void MixPalProcessor::trackManualStyleChanges()
{
    const int g = (int) genreParam->load(), s = (int) styleParam->load();
    if (g == appliedGenre && s == appliedStyle)
        return;
    appliedGenre = g;
    appliedStyle = s;
    preferredGenre = g;
    preferredStyle = s;
    usingHeard = false;
}

float MixPalProcessor::mixAnalysisProgress() const noexcept
{
    return collector.progress();
}

void MixPalProcessor::startMixAnalysis()
{
    captures.clear();
    mixCapture = {};
    report = {};
    mixAnalysing = true;
    mixStartMs = juce::Time::getMillisecondCounterHiRes();
    collector.start (kHubAnalysisSeconds);
}

void MixPalProcessor::stopMixAnalysis()
{
    if (mixAnalysing)
        finishMixAnalysis();
}

void MixPalProcessor::captureHubFrame()
{
    if (slot == nullptr)
        return;

    const size_t frameIndex = mixCapture.loudness.size();
    std::array<float, kNumBands> bands {};
    for (int b = 0; b < kNumBands; ++b)
        bands[(size_t) b] = slot->bandPower[(size_t) b].load();
    mixCapture.bands.push_back (bands);
    mixCapture.loudness.push_back (slot->momentaryLufs.load());

    const auto live = Registry::instance().liveSlots (instanceId, juce::Time::getMillisecondCounterHiRes());
    for (auto* s : live)
    {
        if (s->role.load() != 0)
            continue;
        const auto id = s->id.load();
        TrackCapture* cap = nullptr;
        for (auto& c : captures)
            if (c.id == id)
                cap = &c;
        if (cap == nullptr)
        {
            captures.push_back ({});
            cap = &captures.back();
            cap->id = id;
            cap->bands.assign (frameIndex, {});
            cap->loudness.assign (frameIndex, -120.0f);
        }
        {
            const std::lock_guard<std::mutex> lock (s->textLock);
            cap->name = s->name;
        }
        cap->instrument = (Instrument) s->instrument.load();
        std::array<float, kNumBands> tb {};
        for (int b = 0; b < kNumBands; ++b)
            tb[(size_t) b] = s->bandPower[(size_t) b].load();
        cap->bands.push_back (tb);
        cap->loudness.push_back (s->momentaryLufs.load());
    }

    // Pistas que no respondieron en esta toma
    for (auto& c : captures)
        while (c.loudness.size() < frameIndex + 1)
        {
            c.bands.push_back ({});
            c.loudness.push_back (-120.0f);
        }
}

void MixPalProcessor::finishMixAnalysis()
{
    mixAnalysing = false;
    collector.cancel();
    collector.clearDone();

    report = {};

    // Espectro promedio de la mezcla (momentos con sonido)
    std::array<double, kNumBands> sum {};
    int used = 0;
    for (size_t t = 0; t < mixCapture.bands.size(); ++t)
        if (mixCapture.loudness[t] > -60.0f)
        {
            for (int b = 0; b < kNumBands; ++b)
                sum[(size_t) b] += mixCapture.bands[t][(size_t) b];
            ++used;
        }
    if (used < 40)
    {
        report.masterNotes.push_back ("Not enough audio: play the loudest part of the song (the drop) and analyse again.");
        report.valid = false;
        return;
    }
    for (int b = 0; b < kNumBands; ++b)
        analysedMixBands[(size_t) b] = toDb ((float) (sum[(size_t) b] / used));

    mixListen = analyseListen (collector);
    mixWidth = collector.midSum > 0.0 ? (float) std::sqrt (collector.sideSum / collector.midSum) : 0.0f;
    analysisAvailable = true;
    buildRecommendations (true);
}

// Recalcula todas las recomendaciones con el estilo / referencia elegidos ahora
// (sin volver a escuchar: usa lo que se capturó en ANALYZE MIX)
void MixPalProcessor::buildRecommendations (bool applyMaster)
{
    if (! analysisAvailable)
        return;

    report = {};
    report.mixBands = analysedMixBands;
    const auto levelProfile = makeProfile ((int) genreParam->load(), (int) styleParam->load());
    recommendationKey = currentTargetKey();

    const auto target = targetCurve();
    report.tonal = adviseTonal (report.mixBands, target);
    report.styles = detectStyle (report.mixBands, gBpm.load());

    const auto levels = adviseLevels (captures, mixCapture, levelProfile);
    const auto conflicts = findConflicts (captures, mixCapture);

    for (size_t i = 0; i < captures.size(); ++i)
    {
        TrackRow row;
        row.id = captures[i].id;
        row.name = juce::String (captures[i].name);
        row.instrument = captures[i].instrument;
        row.level = levels[i];
        if (auto* s = Registry::instance().find (row.id))
            row.colour = juce::Colour (s->colour.load());
        report.tracks.push_back (row);
    }
    for (const auto& c : conflicts)
    {
        ConflictRow r;
        r.winner = juce::String (captures[(size_t) c.winner].name);
        r.yielder = juce::String (captures[(size_t) c.yielder].name);
        r.loHz = c.loHz;
        r.hiHz = c.hiHz;
        r.score = c.score;
        report.conflicts.push_back (r);
    }

    // Consejos para cada pista (los ve en su propio MixPal)
    for (size_t i = 0; i < captures.size(); ++i)
    {
        auto* s = Registry::instance().find (captures[i].id);
        if (s == nullptr)
            continue;

        juce::StringArray lines;
        const auto& lv = levels[i];
        float delta = 0.0f;
        if (lv.active && lv.delta != 0.0f)
        {
            delta = lv.delta;
            lines.add (juce::String (lv.delta > 0 ? "Level: raise " : "Level: lower ") + juce::String (std::abs (lv.delta), 1)
                       + " dB (now " + juce::String (lv.relative, 1) + " dB vs the mix, target " + juce::String (lv.target, 1)
                       + " dB for " + instrumentName ((int) captures[i].instrument) + " in " + targetName() + ")");
        }
        else if (lv.active)
        {
            lines.add ("Level: good balance with the mix");
        }

        std::array<Slot::UnmaskRequest, 2> requests {};
        int r = 0;
        for (const auto& c : conflicts)
        {
            const auto range = (c.loHz < 1000 ? juce::String (c.loHz, 0) + "-" + juce::String (c.hiHz, 0) + " Hz"
                                              : juce::String (c.loHz / 1000.0f, 1) + "-" + juce::String (c.hiHz / 1000.0f, 1) + " kHz");
            if ((size_t) c.yielder == i)
            {
                lines.add ("Clash with " + juce::String (captures[(size_t) c.winner].name) + " at " + range
                           + ": duck this zone when it plays (sidechain or dynamic EQ, about 4-6 dB)");
                if (r < 2)
                {
                    requests[(size_t) r].sourceId = captures[(size_t) c.winner].id;
                    requests[(size_t) r].freq = c.centreHz;
                    requests[(size_t) r].q = (float) qForBandwidth (std::max (0.5, std::log2 ((double) c.hiHz / c.loHz)));
                    requests[(size_t) r].depth = 6.0f;
                    ++r;
                }
            }
            else if ((size_t) c.winner == i)
            {
                lines.add ("Clash with " + juce::String (captures[(size_t) c.yielder].name) + " at " + range
                           + ": this track has priority there; the other one should make room");
            }
        }

        {
            const std::lock_guard<std::mutex> lock (s->textLock);
            s->advice = lines.joinIntoString ("\n").toStdString();
            s->levelDelta = delta;
            s->unmask = requests;
        }
        s->adviceVersion.fetch_add (1);
    }

    // Máster: lo que este HUB va a procesar
    if (mixListen.valid && applyMaster)
    {
        const int c = (int) compareParam->load();
        const float refWidth = (c > 0 && references[(size_t) c - 1].data.valid) ? references[(size_t) c - 1].data.width : 0.0f;
        const auto master = suggestMaster (mixListen, target, targetLoudness(), mixWidth, refWidth);
        applySettingsToParams (master.settings);
        for (const auto& n : master.notes)
            report.masterNotes.push_back (n);
        setParam ("active", 1.0f);

        loudnessMatching = false;     // con PROCESS encendido no se reajusta el limitador solo
        loudnessMatchStart = juce::Time::getMillisecondCounterHiRes();
        lastLoudnessFix = loudnessMatchStart;
        outBlockCount.store (0);
    }
    report.valid = true;
}

void MixPalProcessor::loadReference (const juce::File& file)
{
    if (loadingReference.load())
        return;

    // Lugar: el primero libre, si no, el que se está comparando, si no, el 1
    int index = 0;
    bool found = false;
    for (int i = 0; i < 3 && ! found; ++i)
        if (! references[(size_t) i].data.valid)
        {
            index = i;
            found = true;
        }
    if (! found && (int) compareParam->load() > 0)
        index = (int) compareParam->load() - 1;

    loadingReference.store (true);
    juce::WeakReference<MixPalProcessor> weak (this);
    pool.addJob ([this, weak, file, index]
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        ReferenceAnalysis result;
        if (reader != nullptr)
        {
            const auto len = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 600.0));
            juce::AudioBuffer<float> buf (2, juce::jmax (1, len));
            reader->read (&buf, 0, len, 0, true, true);
            result = analyseReference (buf.getReadPointer (0), buf.getReadPointer (1), (size_t) len, reader->sampleRate);
        }
        juce::MessageManager::callAsync ([weak, result, index, name = file.getFileNameWithoutExtension()]
        {
            auto* self = weak.get();
            if (self == nullptr)
                return;
            if (result.valid)
            {
                self->references[(size_t) index] = { name, result };
                self->setParam ("compare", (float) (index + 1));
            }
            self->loadingReference.store (false);
        });
    });
}

//==============================================================================
void MixPalProcessor::timerCallback()
{
    const bool hub = getMode() == Mode::Hub;
    const double now = juce::Time::getMillisecondCounterHiRes();

    if (slot == nullptr)
        slot = Registry::instance().claim (instanceId);

    if (slot != nullptr)
    {
        slot->lastSeen.store (now);
        slot->role.store (hub ? 1 : 0);
        slot->instrument.store ((int) effectiveInstrument());
        slot->colour.store (trackColour.getARGB());
        const std::lock_guard<std::mutex> lock (slot->textLock);
        slot->name = getTrackName().toStdString();
    }

    updateLatency();

    if (hub)
    {
        auto& reg = Registry::instance();
        reg.hubId.store (instanceId);
        reg.hubGenre.store ((int) genreParam->load());
        reg.hubStyle.store ((int) styleParam->load());

        trackManualStyleChanges();

        // Si cambias el estilo o la referencia, las recomendaciones se adaptan solas
        // (con PROCESS encendido no se toca nada: se adaptan cuando lo apagas)
        if (analysisAvailable && ! mixAnalysing && ! isLocked() && currentTargetKey() != recommendationKey)
            buildRecommendations (true);

        if (mixAnalysing)
        {
            captureHubFrame();
            if (collector.isDone() || now - mixStartMs > 90000.0)
                finishMixAnalysis();
        }

        // Integrado de la salida (últimos bloques) y ajuste fino del limitador
        {
            const int count = outBlockCount.load();
            std::vector<double> blocks;
            for (int i = 0; i < count; ++i)
                blocks.push_back (outBlocks[(size_t) ((outBlockWrite - count + i + (int) outBlocks.size()) % (int) outBlocks.size())]);
            outIntegrated.store (LoudnessMeter::integrated (blocks));
        }
        if (loudnessMatching && activeParam->load() > 0.5f)
        {
            if (now - loudnessMatchStart > 40000.0)
                loudnessMatching = false;
            else if (now - lastLoudnessFix > 4000.0 && outBlockCount.load() > 40)
            {
                const float measuredLufs = outIntegrated.load();
                if (measuredLufs > -60.0f)
                {
                    const float drive = apvts.getRawParameterValue ("drive")->load();
                    if (std::abs (measuredLufs - targetLoudness()) > 0.4f)
                    {
                        setParam ("drive", refineLimiterDrive (drive, measuredLufs, targetLoudness()));
                        outBlockCount.store (0);
                    }
                    else
                    {
                        loudnessMatching = false;
                    }
                }
                lastLoudnessFix = now;
            }
        }
    }
    else
    {
        auto& reg = Registry::instance();
        if (reg.hubId.load() == instanceId)       // dejó de ser HUB
        {
            reg.hubId.store (0);
            reg.hubGenre.store (-1);
            reg.hubStyle.store (-1);
        }

        if (collector.isDone())
            finishListening();

        // PREVIEW controlado desde el HUB
        if (slot != nullptr)
        {
            const int req = slot->previewRequest.exchange (-1);
            if (req >= 0)
                setParam ("active", req > 0 ? 1.0f : 0.0f);
            slot->previewOn.store (activeParam->load() > 0.5f ? 1 : 0);
        }

        // ¿Llegaron consejos nuevos del HUB?
        if (slot != nullptr && ! isLocked() && slot->adviceVersion.load() != seenAdviceVersion)
        {
            seenAdviceVersion = slot->adviceVersion.load();
            std::array<Slot::UnmaskRequest, 2> req;
            {
                const std::lock_guard<std::mutex> lock (slot->textLock);
                req = slot->unmask;
            }
            for (int k = 0; k < kUnmaskSlots; ++k)
            {
                unmaskState[(size_t) k].freq.store (req[(size_t) k].freq);
                unmaskState[(size_t) k].q.store (req[(size_t) k].q);
                unmaskState[(size_t) k].sourceId.store (req[(size_t) k].sourceId);
            }
        }
    }
}

//==============================================================================
void MixPalProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    juce::ValueTree extra ("MIXPAL");
    extra.setProperty ("id", juce::String ((juce::int64) instanceId), nullptr);
    extra.setProperty ("trim", trimDb.load(), nullptr);
    extra.setProperty ("prefGenre", preferredGenre, nullptr);
    extra.setProperty ("prefStyle", preferredStyle, nullptr);
    extra.setProperty ("detected", detected, nullptr);
    extra.setProperty ("detInst", (int) detection.instrument, nullptr);
    extra.setProperty ("detConf", detection.confidence, nullptr);
    extra.setProperty ("measured", measured, nullptr);
    extra.setProperty ("bands", floatsToString (measuredBands.data(), kNumBands), nullptr);

    juce::StringArray noteLines;
    for (auto& n : notes)
        noteLines.add (juce::String (n));
    extra.setProperty ("notes", noteLines.joinIntoString ("\n"), nullptr);

    for (int k = 0; k < kUnmaskSlots; ++k)
    {
        extra.setProperty ("um" + juce::String (k) + "id", juce::String ((juce::int64) unmaskState[(size_t) k].sourceId.load()), nullptr);
        extra.setProperty ("um" + juce::String (k) + "f", unmaskState[(size_t) k].freq.load(), nullptr);
        extra.setProperty ("um" + juce::String (k) + "q", unmaskState[(size_t) k].q.load(), nullptr);
    }

    for (int i = 0; i < 3; ++i)
    {
        const auto& r = references[(size_t) i];
        if (! r.data.valid)
            continue;
        juce::ValueTree ref ("REF");
        ref.setProperty ("index", i, nullptr);
        ref.setProperty ("name", r.name, nullptr);
        ref.setProperty ("bands", floatsToString (r.data.bandDb.data(), kNumBands), nullptr);
        ref.setProperty ("lufs", r.data.integratedLufs, nullptr);
        ref.setProperty ("width", r.data.width, nullptr);
        extra.appendChild (ref, nullptr);
    }
    state.appendChild (extra, nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void MixPalProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        return;
    auto state = juce::ValueTree::fromXml (*xml);
    if (! state.hasType (apvts.state.getType()))
        return;

    auto extra = state.getChildWithName ("MIXPAL");
    if (extra.isValid())
    {
        const auto savedId = (std::uint64_t) extra.getProperty ("id").toString().getLargeIntValue();
        if (savedId != 0 && savedId != instanceId)
        {
            // Si otra instancia ya usa ese id (pista duplicada), se queda con uno nuevo
            if (Registry::instance().find (savedId) == nullptr)
            {
                Registry::instance().release (slot);
                instanceId = savedId;
                slot = Registry::instance().claim (instanceId);
            }
        }
        trimDb.store ((float) extra.getProperty ("trim", 0.0f));
        preferredGenre = (int) extra.getProperty ("prefGenre", 0);
        preferredStyle = (int) extra.getProperty ("prefStyle", 1);
        detected = (bool) extra.getProperty ("detected", false);
        detection.instrument = (Instrument) (int) extra.getProperty ("detInst", 10);
        detection.confidence = (float) extra.getProperty ("detConf", 0.0f);
        measured = (bool) extra.getProperty ("measured", false);
        stringToFloats (extra.getProperty ("bands").toString(), measuredBands.data(), kNumBands);

        notes.clear();
        for (const auto& l : juce::StringArray::fromLines (extra.getProperty ("notes").toString()))
            if (l.isNotEmpty())
                notes.push_back (l.toStdString());

        for (int k = 0; k < kUnmaskSlots; ++k)
        {
            unmaskState[(size_t) k].sourceId.store ((std::uint64_t) extra.getProperty ("um" + juce::String (k) + "id").toString().getLargeIntValue());
            unmaskState[(size_t) k].freq.store ((float) extra.getProperty ("um" + juce::String (k) + "f", 100.0f));
            unmaskState[(size_t) k].q.store ((float) extra.getProperty ("um" + juce::String (k) + "q", 1.0f));
        }

        for (int i = 0; i < extra.getNumChildren(); ++i)
        {
            auto ref = extra.getChild (i);
            if (! ref.hasType ("REF"))
                continue;
            const int index = juce::jlimit (0, 2, (int) ref.getProperty ("index"));
            auto& r = references[(size_t) index];
            r.name = ref.getProperty ("name").toString();
            stringToFloats (ref.getProperty ("bands").toString(), r.data.bandDb.data(), kNumBands);
            r.data.integratedLufs = (float) ref.getProperty ("lufs");
            r.data.width = (float) ref.getProperty ("width");
            r.data.valid = true;
        }
        state.removeChild (extra, nullptr);
    }
    apvts.replaceState (state);
    appliedGenre = (int) genreParam->load();
    appliedStyle = (int) styleParam->load();
    usingHeard = ! (appliedGenre == preferredGenre && appliedStyle == preferredStyle);
}

//==============================================================================
juce::AudioProcessorEditor* MixPalProcessor::createEditor()
{
    return new MixPalEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MixPalProcessor();
}
