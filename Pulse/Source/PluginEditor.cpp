#include "PluginEditor.h"
#include "UI/Theme.h"
#include "CasqStyle.h"
#include "CasqIcons.h"

using namespace pulse::ui;

namespace
{
    struct KnobDef { const char* id; const char* title; const char* unit; int decimals; };
    constexpr KnobDef knobDefs[8] = {
        { "tune",   "Tune",   "st", 1 },
        { "attack", "Attack", "ms", 1 },
        { "decay",  "Decay",  "ms", 0 },
        { "tone",   "Tone",   "%",  0 },
        { "snap",   "Snap",   "%",  0 },
        { "drive", "Drive", "%",  0 },
        { "level", "Level", "dB", 1 },
        { "pan",   "Pan",   "",   0 },
    };
}

PulseEditor::PulseEditor (PulseProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p),
      presetBar (p.presetManager),
      volumeKnob   (p.apvts, "volume",  "Volume",   "dB", 1),
      velocityKnob (p.apvts, "velsens", "Velocity", "%",  0),
      pads (p),
      hitView (p)
{
    setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (presetBar);
    addAndMakeVisible (volumeKnob);
    addAndMakeVisible (velocityKnob);
    addAndMakeVisible (pads);
    addAndMakeVisible (hitView);

    pads.onSelect = [this] (int v) { selectVoice (v); };

    for (int w = 0; w < pulse::numWaves; ++w)
        waveBox.addItem (pulse::waveName (w), w + 1);
    waveBox.setJustificationType (juce::Justification::centred);
    waveBox.setTooltip ("Wave");
    addAndMakeVisible (waveBox);

    setSize (900, 628);
    selectVoice (0);
}

PulseEditor::~PulseEditor()
{
    waveAttachment.reset();
    setLookAndFeel (nullptr);
}

void PulseEditor::useSoftwareRenderer()
{
    if (auto* peer = getPeer())
    {
        const auto engines = peer->getAvailableRenderingEngines();
        const int software = engines.indexOf ("Software Renderer");
        if (software >= 0 && peer->getCurrentRenderingEngine() != software)
            peer->setCurrentRenderingEngine (software);
    }
}

void PulseEditor::parentHierarchyChanged()
{
    useSoftwareRenderer();
    juce::Component::SafePointer<PulseEditor> safe (this);
    juce::Timer::callAfterDelay (300, [safe] { if (safe != nullptr) safe->useSoftwareRenderer(); });
}

void PulseEditor::selectVoice (int v)
{
    selectedVoice = juce::jlimit (0, pulse::numVoices - 1, v);
    pads.setSelected (selectedVoice);
    hitView.setVoice (selectedVoice);

    for (size_t i = 0; i < voiceKnobs.size(); ++i)
    {
        const auto& d = knobDefs[i];
        voiceKnobs[i] = std::make_unique<LabelledKnob> (audioProcessor.apvts,
                                                        PulseProcessor::paramId (selectedVoice, d.id),
                                                        d.title, d.unit, d.decimals);
        addAndMakeVisible (*voiceKnobs[i]);
    }

    waveAttachment.reset();
    waveAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        audioProcessor.apvts, PulseProcessor::paramId (selectedVoice, "wave"), waveBox);

    layoutVoiceKnobs();
    repaint();
}

//==============================================================================
void PulseEditor::paint (juce::Graphics& g)
{
    casq::style::drawChassis (g, getLocalBounds().toFloat());

    // Logo (mismo sistema de luces para todos los plugins CASQ)
    casq::icons::draw (g, headerArea.withWidth (40).toFloat(), casq::icons::Icon::pulse);

    g.setColour (text);
    g.setFont (font (28.0f, true));
    g.drawText ("PULSE", headerArea.withTrimmedLeft (56).withWidth (170).withHeight (headerArea.getHeight() - 14),
                juce::Justification::centredLeft);

    g.setColour (textDim);
    g.setFont (font (11.0f, true));
    g.drawText ("DRUM SYNTH", headerArea.withTrimmedLeft (58).withWidth (170).withTrimmedTop (headerArea.getHeight() - 22),
                juce::Justification::centredLeft);

    // Panel de controles de la voz
    casq::style::drawRecessedPanel (g, knobPanel.toFloat(), 16.0f);

    const auto col = voiceColour (selectedVoice);
    g.setColour (textDim);
    g.setFont (font (11.5f, true));
    g.drawText ("SOUND", knobPanel.withTrimmedLeft (18).withHeight (34), juce::Justification::centredLeft);
    g.setColour (textDim.withAlpha (0.7f));
    g.setFont (font (10.5f, true));
    g.drawText ("WAVE", knobPanel.withTrimmedLeft (86).withWidth (50).withHeight (34), juce::Justification::centredLeft);
    g.setColour (col.withAlpha (0.9f));
    g.setFont (font (10.5f, true));
    g.drawText (juce::String (pulse::voiceName (selectedVoice)).toUpperCase() + "  /  " + noteName (pulse::voiceNote (selectedVoice)),
                knobPanel.withTrimmedRight (18).withHeight (34), juce::Justification::centredRight);

    // Luz de fondo de menús y botones (backlight)
    casq::style::drawHalos (g, *this);

}

void PulseEditor::resized()
{
    auto area = getLocalBounds().reduced (18);

    headerArea = area.removeFromTop (66);
    {
        auto h = headerArea;
        volumeKnob.setBounds (h.removeFromRight (78));
        velocityKnob.setBounds (h.removeFromRight (78));
        h.removeFromLeft (240);
        h.removeFromRight (16);
        presetBar.setBounds (h.withSizeKeepingCentre (juce::jmin (h.getWidth(), 380), 32));
    }

    area.removeFromTop (4);
    pads.setBounds (area.removeFromTop (154).expanded (8, 0));   // incluye el margen del resplandor
    area.removeFromTop (14);

    hitView.setBounds (area.removeFromLeft (330));
    area.removeFromLeft (12);
    knobPanel = area;

    layoutVoiceKnobs();
}

void PulseEditor::layoutVoiceKnobs()
{
    if (knobPanel.isEmpty() || voiceKnobs[0] == nullptr)
        return;

    waveBox.setBounds (knobPanel.getX() + 126, knobPanel.getY() + 6, 130, 24);

    auto inner = knobPanel.reduced (14);
    inner.removeFromTop (30);

    // Fila 1: Tune, Attack, Decay, Tone (grandes)   Fila 2: Snap, Drive, Level, Pan
    auto row1 = inner.removeFromTop (inner.getHeight() * 55 / 100);
    auto row2 = inner;

    const int w1 = row1.getWidth() / 4;
    for (int i = 0; i < 4; ++i)
        voiceKnobs[(size_t) i]->setBounds (row1.removeFromLeft (w1).reduced (4, 0));

    const int w2 = row2.getWidth() / 4;
    for (int i = 4; i < 8; ++i)
        voiceKnobs[(size_t) i]->setBounds (row2.removeFromLeft (w2).reduced (10, 0));
}
