#include "PluginEditor.h"
#include "UI/Theme.h"

using namespace apex::ui;

ApexEditor::ApexEditor (ApexProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p),
      presetBar (p.presetManager),
      inKnob  (p.apvts, "in",  "In",  "dB", 1),
      mixKnob (p.apvts, "mix", "Dry/Wet", "%", 0),
      outKnob (p.apvts, "out", "Out", "dB", 1),
      analyzer (p),
      chainStrip (p),
      modulePanel (p)
{
    setLookAndFeel (&lookAndFeel);

    for (juce::Component* c : { (juce::Component*) &presetBar, (juce::Component*) &inKnob, (juce::Component*) &mixKnob, (juce::Component*) &outKnob,
                                (juce::Component*) &analyzer, (juce::Component*) &chainStrip, (juce::Component*) &modulePanel })
        addAndMakeVisible (*c);

    chainStrip.onSelectionChanged = [this] (int m) { modulePanel.setModule (m); };

    const auto chainNow = p.getChain();
    chainStrip.setSelected (chainNow.empty() ? -1 : chainNow.front());

    setSize (1120, 800);
}

ApexEditor::~ApexEditor()
{
    setLookAndFeel (nullptr);
}

void ApexEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (bgTop, 0.0f, 0.0f, bgBottom, 0.0f, (float) getHeight(), false));
    g.fillAll();

    // Marca: un pico luminoso y el nombre
    const auto logo = headerArea.withWidth (40).withTrimmedTop (14).withTrimmedBottom (14).toFloat();
    juce::Path peak;
    peak.startNewSubPath (logo.getX(), logo.getBottom());
    peak.lineTo (logo.getX() + logo.getWidth() * 0.35f, logo.getY() + logo.getHeight() * 0.35f);
    peak.lineTo (logo.getX() + logo.getWidth() * 0.5f, logo.getY() + logo.getHeight() * 0.55f);
    peak.lineTo (logo.getX() + logo.getWidth() * 0.7f, logo.getY());
    peak.lineTo (logo.getRight(), logo.getBottom());
    g.setColour (cyan.withAlpha (0.25f));
    g.strokePath (peak, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setGradientFill (juce::ColourGradient (cyan, logo.getX(), 0.0f, violet, logo.getRight(), 0.0f, false));
    g.strokePath (peak, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    g.setColour (text);
    g.setFont (font (28.0f, true));
    g.drawText ("APEX", headerArea.withTrimmedLeft (56).withWidth (200).withHeight (headerArea.getHeight() - 14),
                juce::Justification::centredLeft);
    g.setColour (textDim);
    g.setFont (font (11.0f, true));
    g.drawText ("MIX & MASTERING SUITE", headerArea.withTrimmedLeft (58).withWidth (220).withTrimmedTop (headerArea.getHeight() - 22),
                juce::Justification::centredLeft);
}

void ApexEditor::resized()
{
    auto area = getLocalBounds().reduced (18);

    headerArea = area.removeFromTop (66);
    {
        auto h = headerArea;
        outKnob.setBounds (h.removeFromRight (74));
        mixKnob.setBounds (h.removeFromRight (74));
        inKnob.setBounds (h.removeFromRight (74));
        h.removeFromLeft (260);
        h.removeFromRight (20);
        presetBar.setBounds (h.withSizeKeepingCentre (juce::jmin (h.getWidth(), 440), 32));
    }

    area.removeFromTop (8);
    analyzer.setBounds (area.removeFromTop (250));
    area.removeFromTop (8);
    chainStrip.setBounds (area.removeFromTop (64));
    area.removeFromTop (8);
    modulePanel.setBounds (area);
}
