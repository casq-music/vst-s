#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    const char* const kDefaultChain = "eq1,dyn,imager,maxim";

    juce::String curveToText (const std::array<float, apex::kMatchBands>& c)
    {
        juce::StringArray parts;
        for (float v : c) parts.add (juce::String (v, 2));
        return parts.joinIntoString (",");
    }

    bool textToCurve (const juce::String& text, std::array<float, apex::kMatchBands>& out)
    {
        juce::StringArray parts;
        parts.addTokens (text, ",", "");
        if (parts.size() != apex::kMatchBands) return false;
        for (int i = 0; i < apex::kMatchBands; ++i) out[(size_t) i] = parts[i].getFloatValue();
        return true;
    }
}

//==============================================================================
juce::String ApexProcessor::paramId (int m, int p)
{
    const auto& info = apex::registry()[(size_t) m];
    return juce::String (info.id) + "_" + juce::String (info.params[(size_t) p].id);
}

juce::String ApexProcessor::bypassId (int m)
{
    return juce::String (apex::registry()[(size_t) m].id) + "_bypass";
}

juce::String ApexProcessor::mixId (int m)
{
    return juce::String (apex::registry()[(size_t) m].id) + "_mix";
}

juce::AudioProcessorValueTreeState::ParameterLayout ApexProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "in", 1 }, "Input", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "out", 1 }, "Output", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "mix", 1 }, "Dry/Wet", juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    const auto& reg = apex::registry();
    for (int m = 0; m < (int) reg.size(); ++m)
    {
        const auto& info = reg[(size_t) m];

        for (int p = 0; p < (int) info.params.size(); ++p)
        {
            const auto& spec = info.params[(size_t) p];
            const juce::ParameterID id { paramId (m, p), 1 };
            const juce::String name = juce::String (info.name) + " " + juce::String (spec.name);

            if (spec.kind == apex::ParamKind::choice)
            {
                juce::StringArray items;
                for (const auto& c : spec.choices) items.add (c);
                layout.add (std::make_unique<juce::AudioParameterChoice> (id, name, items, (int) spec.def));
            }
            else if (spec.kind == apex::ParamKind::toggle)
            {
                layout.add (std::make_unique<juce::AudioParameterBool> (id, name, spec.def > 0.5f));
            }
            else
            {
                const float step = spec.decimals >= 2 ? 0.01f : (spec.decimals == 1 ? 0.1f : 1.0f);
                juce::NormalisableRange<float> range (spec.min, spec.max, step);
                if (spec.centre > spec.min && spec.centre < spec.max)
                    range.setSkewForCentre (spec.centre);
                layout.add (std::make_unique<juce::AudioParameterFloat> (
                    id, name, range, spec.def, juce::AudioParameterFloatAttributes().withLabel (spec.unit)));
            }
        }

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { bypassId (m), 1 }, juce::String (info.name) + " Bypass", false));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { mixId (m), 1 }, juce::String (info.name) + " Dry/Wet",
            juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f, juce::AudioParameterFloatAttributes().withLabel ("%")));
    }

    return layout;
}

//==============================================================================
// Presets de fabrica: la cadena se guarda como lista de ids, los parametros con su id "<modulo>_<param>".
std::vector<casq::FactoryPreset> ApexProcessor::makeFactoryPresets()
{
    return {
        { "Master - Clean Loud",
          { { "eq1_hsf", 10000 }, { "eq1_hsg", 1.5f }, { "eq1_lowcut", 25 },
            { "dyn_t1", -22 }, { "dyn_r1", 1.8f }, { "dyn_t2", -22 }, { "dyn_r2", 1.6f }, { "dyn_t3", -24 }, { "dyn_r3", 1.5f },
            { "dyn_att", 20 }, { "dyn_rel", 150 },
            { "maxim_gain", 6 }, { "maxim_ceiling", -1 }, { "maxim_release", 120 } },
          { { "chain", "eq1,dyn,imager,maxim" } } },

        { "Master - Warm Analog",
          { { "veq_lboost", 3 }, { "veq_latten", 1.5f }, { "veq_hboost", 2 }, { "veq_hf", 4 }, { "veq_tube", 30 },
            { "vcomp_thr", -18 }, { "vcomp_ratio", 0 }, { "vcomp_att", 30 }, { "vcomp_rel", 400 }, { "vcomp_drive", 30 }, { "vcomp_makeup", 1.5f },
            { "vtape_drive", 3 }, { "vtape_speed", 1 }, { "vtape_bump", 1.5f },
            { "maxim_gain", 4 }, { "maxim_ceiling", -1 } },
          { { "chain", "veq,vcomp,vtape,maxim" } } },

        { "Master - Wide & Bright",
          { { "eq1_lowcut", 25 }, { "exciter_d1", 0 }, { "exciter_d2", 15 }, { "exciter_d3", 40 }, { "exciter_mix", 60 },
            { "imager_w1", 60 }, { "imager_w2", 115 }, { "imager_w3", 130 },
            { "clarity_amount", 40 }, { "clarity_focus", 1500 },
            { "maxim_gain", 5 }, { "maxim_ceiling", -1 } },
          { { "chain", "eq1,exciter,imager,clarity,maxim" } } },

        { "Mix Bus - Glue",
          { { "eq1_lowcut", 25 },
            { "vcomp_thr", -12 }, { "vcomp_ratio", 0 }, { "vcomp_att", 30 }, { "vcomp_rel", 300 }, { "vcomp_drive", 15 }, { "vcomp_mix", 70 } },
          { { "chain", "eq1,vcomp" } } },

        { "Tight Low End",
          { { "eq1_lowcut", 28 },
            { "bass_freq", 110 }, { "bass_thr", -22 }, { "bass_ratio", 3 }, { "bass_mono", 1 },
            { "lowfocus_freq", 120 }, { "lowfocus_contrast", 30 },
            { "maxim_gain", 3 }, { "maxim_ceiling", -1 } },
          { { "chain", "eq1,bass,lowfocus,maxim" } } },

        { "Revive Squashed Mix",
          { { "unlimiter_amount", 60 }, { "unlimiter_out", -4 },
            { "impact_a1", 20 }, { "impact_a2", 15 }, { "impact_a3", 10 },
            { "maxim_gain", 0 }, { "maxim_ceiling", -1 } },
          { { "chain", "unlimiter,impact,eq1,maxim" } } },

        { "Vocal Forward",
          { { "rebalance_vocals", 2 }, { "shaper_amount", 40 }, { "stabilizer_amount", 30 },
            { "maxim_gain", 4 }, { "maxim_ceiling", -1 } },
          { { "chain", "rebalance,shaper,stabilizer,maxim" } } },
    };
}

//==============================================================================
ApexProcessor::ApexProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout()),
      presetManager (apvts, "Apex", makeFactoryPresets(),
                     { { "chain", kDefaultChain }, { "match_ref", "" }, { "match_src", "" } })
{
    const auto& reg = apex::registry();
    for (int m = 0; m < (int) reg.size(); ++m)
    {
        std::vector<std::atomic<float>*> ptrs;
        for (int p = 0; p < (int) reg[(size_t) m].params.size(); ++p)
            ptrs.push_back (apvts.getRawParameterValue (paramId (m, p)));
        moduleParams.push_back (ptrs);
        paramScratch.emplace_back (ptrs.size(), 0.0f);
        bypassParams.push_back (apvts.getRawParameterValue (bypassId (m)));
        mixParams.push_back (apvts.getRawParameterValue (mixId (m)));
    }

    inParam  = apvts.getRawParameterValue ("in");
    outParam = apvts.getRawParameterValue ("out");
    globalMixParam = apvts.getRawParameterValue ("mix");
    fifoScopeBuf.assign (16384, 0.0f);

    fifoInBuf.assign (32768, 0.0f);
    fifoOutBuf.assign (32768, 0.0f);

    syncFromState();
    startTimerHz (10);
}

ApexProcessor::~ApexProcessor()
{
    stopTimer();
}

//==============================================================================
std::vector<int> ApexProcessor::getChain() const
{
    std::vector<int> out;
    juce::StringArray ids;
    ids.addTokens (apvts.state.getProperty ("chain").toString(), ",", "");
    for (const auto& id : ids)
    {
        const int idx = apex::findModule (id.trim().toStdString());
        if (idx >= 0 && std::find (out.begin(), out.end(), idx) == out.end())
            out.push_back (idx);
    }
    return out;
}

void ApexProcessor::setChain (const std::vector<int>& modules)
{
    juce::StringArray ids;
    for (int m : modules)
        if (m >= 0 && m < (int) apex::registry().size())
            ids.add (apex::registry()[(size_t) m].id);
    apvts.state.setProperty ("chain", ids.joinIntoString (","), nullptr);
    syncFromState();
}

bool ApexProcessor::isBypassed (int m) const
{
    return bypassParams[(size_t) m]->load() > 0.5f;
}

void ApexProcessor::toggleBypass (int m)
{
    if (auto* p = apvts.getParameter (bypassId (m)))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (isBypassed (m) ? 0.0f : 1.0f);
        p->endChangeGesture();
    }
}

void ApexProcessor::timerCallback()
{
    syncFromState();
}

void ApexProcessor::syncFromState()
{
    // ---- Cadena
    const auto chainText = apvts.state.getProperty ("chain").toString();
    if (chainText != lastChainText)
    {
        lastChainText = chainText;
        const auto mods = getChain();
        const int n = std::min ((int) mods.size(), (int) order.size());

        orderCount.store (0);
        for (int k = 0; k < n; ++k) order[(size_t) k].store (mods[(size_t) k]);
        orderCount.store (n);

        std::vector<int> o (mods.begin(), mods.begin() + n);
        const int lat = chain.latencyOf (o.data(), n);
        chainLatency.store (lat);
        setLatencySamples (lat);
    }

    // ---- Interruptores de los gráficos
    visualsOn.store (areVisualsOn());
    analyzerOn.store (isAnalyzerOn());

    // ---- Curvas de Match EQ
    const auto refText = apvts.state.getProperty ("match_ref").toString();
    const auto srcText = apvts.state.getProperty ("match_src").toString();
    const auto matchText = refText + "|" + srcText;
    if (matchText != lastMatchText)
    {
        lastMatchText = matchText;
        std::array<float, apex::kMatchBands> ref {}, src {};
        const bool valid = textToCurve (refText, ref) && textToCurve (srcText, src);
        const int idx = apex::findModule ("match");
        if (auto* ctl = dynamic_cast<apex::MatchEqControl*> (&chain.module (idx)))
            ctl->setCurves (ref, src, valid);
    }
}

//==============================================================================
bool ApexProcessor::areVisualsOn() const { return apvts.state.getProperty ("visuals", true); }
bool ApexProcessor::isAnalyzerOn() const { return apvts.state.getProperty ("analyzer", true); }

void ApexProcessor::setVisualsOn (bool on)
{
    apvts.state.setProperty ("visuals", on, nullptr);
    visualsOn.store (on);
}

void ApexProcessor::setAnalyzerOn (bool on)
{
    apvts.state.setProperty ("analyzer", on, nullptr);
    analyzerOn.store (on);
}

int ApexProcessor::pullScope (float* dest, int maxFrames)
{
    int s1, n1, s2, n2;
    fifoScope.prepareToRead ((maxFrames * 2), s1, n1, s2, n2);
    if (n1 > 0) std::copy (fifoScopeBuf.begin() + s1, fifoScopeBuf.begin() + s1 + n1, dest);
    if (n2 > 0) std::copy (fifoScopeBuf.begin() + s2, fifoScopeBuf.begin() + s2 + n2, dest + n1);
    fifoScope.finishedRead (n1 + n2);
    return (n1 + n2) / 2;
}

bool ApexProcessor::getModuleResponse (int m, const std::vector<double>& freqs, std::vector<double>& out)
{
    if (m < 0 || m >= chain.numModules()) return false;
    return chain.module (m).responseDb (freqs, out);
}

//==============================================================================
void ApexProcessor::startMatchCapture (bool reference)
{
    if (auto* ctl = dynamic_cast<apex::MatchEqControl*> (&chain.module (apex::findModule ("match"))))
    {
        ctl->startCapture();
        matchCaptureMode = reference ? 1 : 2;
    }
}

void ApexProcessor::stopMatchCapture()
{
    if (matchCaptureMode == 0) return;
    if (auto* ctl = dynamic_cast<apex::MatchEqControl*> (&chain.module (apex::findModule ("match"))))
    {
        std::array<float, apex::kMatchBands> curve {};
        ctl->stopCapture (curve);
        if (curve[0] > -190.0f)                                      // se capturó algo de audio
            apvts.state.setProperty (matchCaptureMode == 1 ? "match_ref" : "match_src", curveToText (curve), nullptr);
    }
    matchCaptureMode = 0;
    syncFromState();
}

bool ApexProcessor::hasMatchCurve (bool reference) const
{
    return apvts.state.getProperty (reference ? "match_ref" : "match_src").toString().isNotEmpty();
}

void ApexProcessor::clearMatchCurves()
{
    apvts.state.setProperty ("match_ref", "", nullptr);
    apvts.state.setProperty ("match_src", "", nullptr);
    syncFromState();
}

//==============================================================================
void ApexProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    chain.prepare (sampleRate, juce::jmax (1, samplesPerBlock));
    loudness.prepare (sampleRate);
    monoScratch.assign ((size_t) juce::jmax (1, samplesPerBlock), 0.0f);

    inGain.reset (sampleRate, 0.05);
    outGain.reset (sampleRate, 0.05);
    inGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (inParam->load()));
    globalMix.reset (sampleRate, 0.05);
    globalMix.setCurrentAndTargetValue (globalMixParam->load() / 100.0f);
    globalDryBufL.assign ((size_t) juce::jmax (1, samplesPerBlock), 0.0f);
    globalDryBufR.assign ((size_t) juce::jmax (1, samplesPerBlock), 0.0f);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outParam->load()));

    lastChainText.clear();
    lastMatchText.clear();
    syncFromState();
    prepared = true;
}

bool ApexProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet()  == juce::AudioChannelSet::stereo();
}

int ApexProcessor::pullAnalyzer (bool output, float* dest, int maxSamples)
{
    auto& fifo = output ? fifoOut : fifoIn;
    auto& buf  = output ? fifoOutBuf : fifoInBuf;
    int s1, n1, s2, n2;
    fifo.prepareToRead (maxSamples, s1, n1, s2, n2);
    if (n1 > 0) std::copy (buf.begin() + s1, buf.begin() + s1 + n1, dest);
    if (n2 > 0) std::copy (buf.begin() + s2, buf.begin() + s2 + n2, dest + n1);
    fifo.finishedRead (n1 + n2);
    return n1 + n2;
}

void ApexProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int n = buffer.getNumSamples();
    if (n == 0 || buffer.getNumChannels() < 2 || ! prepared)
        return;

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getWritePointer (1);

    auto pushFifo = [] (juce::AbstractFifo& fifo, std::vector<float>& buf, const float* src, int num)
    {
        int s1, n1, s2, n2;
        fifo.prepareToWrite (num, s1, n1, s2, n2);
        if (n1 > 0) std::copy (src, src + n1, buf.begin() + s1);
        if (n2 > 0) std::copy (src + n1, src + n1 + n2, buf.begin() + s2);
        fifo.finishedWrite (n1 + n2);
    };

    // ---- Entrada
    inGain.setTargetValue (juce::Decibels::decibelsToGain (inParam->load()));
    for (int i = 0; i < n; ++i)
    {
        const float g = inGain.getNextValue();
        L[i] *= g; R[i] *= g;
    }

    const int monoN = juce::jmin (n, (int) monoScratch.size());
    const bool analyzerActive = analyzerOn.load();
    if (analyzerActive)
    {
        for (int i = 0; i < monoN; ++i) monoScratch[(size_t) i] = 0.5f * (L[i] + R[i]);
        pushFifo (fifoIn, fifoInBuf, monoScratch.data(), monoN);
    }

    // Copia de la señal seca para el Dry/Wet general (más abajo recibe el retardo y la fase de la cadena)
    const int dryN = juce::jmin (n, (int) globalDryBufL.size());
    std::copy (L, L + dryN, globalDryBufL.begin());
    std::copy (R, R + dryN, globalDryBufR.begin());

    // ---- Cadena
    int ord[32];
    const int count = juce::jmin (orderCount.load(), 32);
    for (int k = 0; k < count; ++k)
    {
        const int idx = order[(size_t) k].load();
        ord[k] = idx;
        if (idx < 0 || idx >= (int) moduleParams.size()) continue;

        auto& values = paramScratch[(size_t) idx];
        const auto& ptrs = moduleParams[(size_t) idx];
        for (size_t p = 0; p < ptrs.size(); ++p) values[p] = ptrs[p]->load();
        chain.setParams (idx, values.data());
        chain.setBypassed (idx, bypassParams[(size_t) idx]->load() > 0.5f);
        chain.setWet (idx, mixParams[(size_t) idx]->load() / 100.0f);
    }

    // Seca alineada: mismo retardo y misma fase que la cadena -> la mezcla general no hace filtro peine
    chain.processDryPath (globalDryBufL.data(), globalDryBufR.data(), dryN, ord, count);

    chain.setTap (visualsOn.load() ? scopeModule.load() : -1);
    chain.process (L, R, n, ord, count);

    // Vectorscopio: salida del módulo elegido (L y R intercalados)
    // (solo se escribe si cabe el bloque completo: así L y R nunca se desalinean)
    if (chain.getTapCount() > 0 && fifoScope.getFreeSpace() >= chain.getTapCount() * 2)
    {
        const int frames = chain.getTapCount();
        int s1, n1, s2, n2;
        fifoScope.prepareToWrite (frames * 2, s1, n1, s2, n2);
        const float* tl = chain.getTapLeft();
        const float* tr = chain.getTapRight();
        int k = 0;
        for (int j = 0; j < n1; ++j, ++k) fifoScopeBuf[(size_t) (s1 + j)] = (k % 2 == 0) ? tl[k / 2] : tr[k / 2];
        for (int j = 0; j < n2; ++j, ++k) fifoScopeBuf[(size_t) (s2 + j)] = (k % 2 == 0) ? tl[k / 2] : tr[k / 2];
        fifoScope.finishedWrite (n1 + n2);
    }

    // ---- Dry/wet general
    globalMix.setTargetValue (globalMixParam->load() / 100.0f);
    if (globalMix.isSmoothing() || globalMix.getTargetValue() < 1.0f)
        for (int i = 0; i < dryN; ++i)
        {
            const float m = globalMix.getNextValue();
            L[i] = globalDryBufL[(size_t) i] + (L[i] - globalDryBufL[(size_t) i]) * m;
            R[i] = globalDryBufR[(size_t) i] + (R[i] - globalDryBufR[(size_t) i]) * m;
        }

    // ---- Salida y medidores
    outGain.setTargetValue (juce::Decibels::decibelsToGain (outParam->load()));
    float peak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float g = outGain.getNextValue();
        L[i] *= g; R[i] *= g;
        peak = juce::jmax (peak, std::fabs (L[i]), std::fabs (R[i]));
        loudness.process (L[i], R[i]);
    }
    outPeakDb.store (juce::Decibels::gainToDecibels (peak, -100.0f));
    lufs.store (loudness.lufs());

    if (analyzerActive)
    {
        for (int i = 0; i < monoN; ++i) monoScratch[(size_t) i] = 0.5f * (L[i] + R[i]);
        pushFifo (fifoOut, fifoOutBuf, monoScratch.data(), monoN);
    }
}

//==============================================================================
juce::AudioProcessorEditor* ApexProcessor::createEditor()
{
    return new ApexEditor (*this);
}

void ApexProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void ApexProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            lastChainText.clear();
            lastMatchText.clear();
            syncFromState();
        }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ApexProcessor();
}
