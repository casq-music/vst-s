#include "PluginEditor.h"
#include "UI/Theme.h"

using namespace spice::ui;

SpiceEditor::SpiceEditor (SpiceProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p),
      presetBar (p.presetManager),
      curveView (p),
      driveKnob  (p.apvts, "drive",  "Drive", "dB", 1),
      mixKnob    (p.apvts, "mix",    "Mix",   "%",  0),
      outputKnob (p.apvts, "output", "Out",   "dB", 1),
      lowKnob    (p.apvts, "low",    "Low",   "dB", 1),
      highKnob   (p.apvts, "high",   "High",  "dB", 1)
{
    setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (presetBar);
    addAndMakeVisible (curveView);

    for (auto* k : { &driveKnob, &mixKnob, &outputKnob, &lowKnob, &highKnob })
        addAndMakeVisible (*k);

    for (int i = 0; i < (int) spice::Curve::count; ++i)
        typeBox.addItem (spice::curveName (i), i + 1);
    typeBox.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (typeBox);
    typeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, "type", typeBox);

    setSize (760, 600);
}

SpiceEditor::~SpiceEditor()
{
    setLookAndFeel (nullptr);
}

void SpiceEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (bgTop, 0.0f, 0.0f, bgBottom, 0.0f, (float) getHeight(), false));
    g.fillAll();

    // Marca: una onda saturada luminosa y el nombre
    const auto logo = headerArea.withWidth (40).withTrimmedTop (12).withTrimmedBottom (12).toFloat();
    juce::Path wave;
    for (int i = 0; i <= 40; ++i)
    {
        const float t = (float) i / 40.0f;
        const float y = std::tanh (std::sin (t * juce::MathConstants<float>::twoPi) * 3.0f);
        const float px = logo.getX() + t * logo.getWidth();
        const float py = logo.getCentreY() - y * logo.getHeight() * 0.42f;
        if (i == 0) wave.startNewSubPath (px, py); else wave.lineTo (px, py);
    }
    g.setColour (cyan.withAlpha (0.25f));
    g.strokePath (wave, juce::PathStrokeType (6.0f));
    g.setGradientFill (juce::ColourGradient (cyan, logo.getX(), 0.0f, violet, logo.getRight(), 0.0f, false));
    g.strokePath (wave, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    g.setColour (text);
    g.setFont (font (28.0f, true));
    g.drawText ("SPICE", headerArea.withTrimmedLeft (56).withWidth (170).withHeight (headerArea.getHeight() - 14),
                juce::Justification::centredLeft);

    g.setColour (textDim);
    g.setFont (font (11.0f, true));
    g.drawText ("SATURATION", headerArea.withTrimmedLeft (58).withWidth (170).withTrimmedTop (headerArea.getHeight() - 22),
                juce::Justification::centredLeft);

    // Paneles (igual que en Crystals)
    auto drawPanel = [&g] (juce::Rectangle<int> r, const juce::String& title, const juce::String& subtitle)
    {
        g.setColour (panel);
        g.fillRoundedRectangle (r.toFloat(), 16.0f);
        g.setColour (outline.withAlpha (0.8f));
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 16.0f, 1.0f);

        g.setColour (textDim);
        g.setFont (font (11.5f, true));
        g.drawText (title, r.withTrimmedLeft (18).withHeight (34), juce::Justification::centredLeft);

        if (subtitle.isNotEmpty())
        {
            g.setColour (textDim.withAlpha (0.6f));
            g.setFont (font (10.5f));
            g.drawText (subtitle, r.withTrimmedRight (18).withHeight (34), juce::Justification::centredRight);
        }
    };

    drawPanel (satPanel, "SATURATION", {});
    drawPanel (tonePanel, "TONE", "120 Hz  /  4.5 kHz");
}

void SpiceEditor::resized()
{
    auto area = getLocalBounds().reduced (18);

    headerArea = area.removeFromTop (66);
    {
        auto h = headerArea;
        outputKnob.setBounds (h.removeFromRight (78));
        h.removeFromLeft (240);
        h.removeFromRight (16);
        presetBar.setBounds (h.withSizeKeepingCentre (juce::jmin (h.getWidth(), 380), 32));
    }

    area.removeFromTop (8);
    curveView.setBounds (area.removeFromTop (270));
    area.removeFromTop (14);

    satPanel = area.removeFromLeft (440);
    area.removeFromLeft (12);
    tonePanel = area;

    // SATURATION: tipo de curva arriba a la derecha, Drive y Mix
    {
        auto inner = satPanel.reduced (14);
        auto top = inner.removeFromTop (28);
        typeBox.setBounds (top.removeFromRight (150).withSizeKeepingCentre (150, 26));
        inner.removeFromTop (4);

        const int w = inner.getWidth() / 2;
        driveKnob.setBounds (inner.removeFromLeft (w).withSizeKeepingCentre (juce::jmin (w, 150), inner.getHeight()));
        mixKnob.setBounds (inner.withSizeKeepingCentre (juce::jmin (w, 150), inner.getHeight()));
    }

    // TONE: Low y High
    {
        auto inner = tonePanel.reduced (14);
        inner.removeFromTop (32);
        const int w = inner.getWidth() / 2;
        lowKnob.setBounds (inner.removeFromLeft (w));
        highKnob.setBounds (inner);
    }
}
