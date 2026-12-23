#include "ModulePanel.h"
#include "Theme.h"
#include "CasqStyle.h"
#include "../PluginProcessor.h"

namespace apex::ui
{

ModulePanel::ModulePanel (ApexProcessor& p) : processor (p), visual (p)
{
    addChildComponent (visual);
    addChildComponent (visualsButton);
    visualsButton.setToggleState (processor.areVisualsOn(), juce::dontSendNotification);
    visualsButton.onClick = [this]
    {
        processor.setVisualsOn (visualsButton.getToggleState());
        visual.setActive (visualsButton.getToggleState() && module >= 0);
    };

    leftButton.onClick = [this] { move (-1); };
    rightButton.onClick = [this] { move (+1); };
    removeButton.onClick = [this] { removeModule(); };

    captureRefButton.onClick = [this]
    {
        if (processor.getMatchCaptureMode() == 1) processor.stopMatchCapture();
        else { processor.stopMatchCapture(); processor.startMatchCapture (true); }
    };
    captureMixButton.onClick = [this]
    {
        if (processor.getMatchCaptureMode() == 2) processor.stopMatchCapture();
        else { processor.stopMatchCapture(); processor.startMatchCapture (false); }
    };
    clearMatchButton.onClick = [this] { processor.stopMatchCapture(); processor.clearMatchCurves(); };

    for (auto* b : { &leftButton, &rightButton, &removeButton, &captureRefButton, &captureMixButton, &clearMatchButton })
        addChildComponent (*b);

    startTimerHz (8);
}

ModulePanel::~ModulePanel()
{
    stopTimer();
}

void ModulePanel::setModule (int moduleIndex)
{
    module = moduleIndex;

    comboAttachments.clear();
    toggleAttachments.clear();
    for (auto* c : cells) removeChildComponent (c);
    for (auto& l : comboLabels) removeChildComponent (l.get());
    cells.clear();
    knobs.clear(); combos.clear(); comboLabels.clear(); toggles.clear();

    const bool has = module >= 0;
    for (auto* b : { &leftButton, &rightButton, &removeButton })
        b->setVisible (has);

    showVisual = has && ModuleVisual::kindFor (module) != ModuleVisual::Kind::none;
    visualsButton.setVisible (showVisual);
    visual.setVisible (showVisual);
    visual.setModule (module);
    visual.setActive (showVisual && visualsButton.getToggleState());

    const bool isMatch = has && apex::registry()[(size_t) module].id == "match";
    for (auto* b : { &captureRefButton, &captureMixButton, &clearMatchButton })
        b->setVisible (isMatch);

    if (has)
    {
        const auto& info = apex::registry()[(size_t) module];
        for (int p = 0; p < (int) info.params.size(); ++p)
        {
            const auto& spec = info.params[(size_t) p];
            const auto id = ApexProcessor::paramId (module, p);

            if (spec.kind == apex::ParamKind::real)
            {
                auto k = std::make_unique<LabelledKnob> (processor.apvts, id, juce::String (spec.name),
                                                         juce::String (spec.unit), spec.decimals);
                addAndMakeVisible (*k);
                cells.push_back (k.get());
                knobs.push_back (std::move (k));
            }
            else if (spec.kind == apex::ParamKind::choice)
            {
                auto c = std::make_unique<juce::ComboBox>();
                for (int i = 0; i < (int) spec.choices.size(); ++i)
                    c->addItem (spec.choices[(size_t) i], i + 1);
                c->setJustificationType (juce::Justification::centred);
                addAndMakeVisible (*c);
                comboAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processor.apvts, id, *c));

                auto l = std::make_unique<juce::Label> (juce::String(), juce::String (spec.name).toUpperCase());
                l->setJustificationType (juce::Justification::centred);
                l->setFont (font (11.5f, true));
                l->setColour (juce::Label::textColourId, textDim);
                addAndMakeVisible (*l);
                comboLabels.push_back (std::move (l));

                cells.push_back (c.get());
                combos.push_back (std::move (c));
            }
            else
            {
                auto t = std::make_unique<juce::ToggleButton> (juce::String (spec.name).toUpperCase());
                addAndMakeVisible (*t);
                toggleAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (processor.apvts, id, *t));
                cells.push_back (t.get());
                toggles.push_back (std::move (t));
            }
        }

        // Dry/wet del módulo (siempre el último control)
        auto mixKnob = std::make_unique<LabelledKnob> (processor.apvts, ApexProcessor::mixId (module), "Dry/Wet", "%", 0);
        addAndMakeVisible (*mixKnob);
        cells.push_back (mixKnob.get());
        knobs.push_back (std::move (mixKnob));
    }

    resized();
    repaint();
}

void ModulePanel::move (int direction)
{
    auto chainNow = processor.getChain();
    auto it = std::find (chainNow.begin(), chainNow.end(), module);
    if (it == chainNow.end()) return;
    const int pos = (int) (it - chainNow.begin());
    const int dest = pos + direction;
    if (dest < 0 || dest >= (int) chainNow.size()) return;
    std::swap (chainNow[(size_t) pos], chainNow[(size_t) dest]);
    processor.setChain (chainNow);
}

void ModulePanel::removeModule()
{
    auto chainNow = processor.getChain();
    chainNow.erase (std::remove (chainNow.begin(), chainNow.end(), module), chainNow.end());
    processor.setChain (chainNow);
    setModule (-1);
}

void ModulePanel::timerCallback()
{
    if (module < 0) return;
    const auto& info = apex::registry()[(size_t) module];
    const float v = processor.getModuleMeter (module);
    juce::String t;

    const std::string& id = info.id;
    if (id == "dyn" || id == "maxim" || id == "bass" || id == "vcomp" || id == "vlimit")
        t = "Gain reduction  " + juce::String (v, 1) + " dB";
    else if (id == "imager")
        t = "Side / mid  " + juce::String (v, 1) + " dB";
    else if (id == "exciter")
        t = v > 1.0f ? "Exciting" : "Idle";
    else if (id == "match")
    {
        const int mode = processor.getMatchCaptureMode();
        t = mode == 1 ? "Learning reference... (play the reference track, then press again)"
          : mode == 2 ? "Learning your mix... (play your mix, then press again)"
          : juce::String ("Reference: ") + (processor.hasMatchCurve (true) ? "learned" : "-")
            + "    Your mix: " + (processor.hasMatchCurve (false) ? "learned" : "-")
            + "    EQ change: " + juce::String (v, 1) + " dB";
        captureRefButton.setButtonText (mode == 1 ? "Stop" : "Learn reference");
        captureMixButton.setButtonText (mode == 2 ? "Stop" : "Learn my mix");
    }
    else if (id == "rebalance" || id == "stemeq")
        t = {};
    else
        t = "Activity  " + juce::String (v, 1) + " dB";

    if (t != meterText) { meterText = t; repaint(); }
}

void ModulePanel::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    casq::style::drawRecessedPanel (g, b, 16.0f);
    g.setColour (outline.withAlpha (0.8f));
    g.drawRoundedRectangle (b.reduced (0.5f), 16.0f, 1.0f);

    if (module < 0)
    {
        g.setColour (textDim);
        g.setFont (font (13.0f));
        g.drawText ("Select a module in the chain above, or press + to add one.", getLocalBounds(), juce::Justification::centred);
        return;
    }

    const auto& info = apex::registry()[(size_t) module];
    auto header = getLocalBounds().reduced (18, 10).removeFromTop (30);

    g.setColour (text);
    g.setFont (font (16.0f, true));
    g.drawText (juce::String (info.name).toUpperCase(), header.removeFromLeft (220), juce::Justification::centredLeft);

    g.setColour (textDim);
    g.setFont (font (11.5f));
    g.drawText (juce::String (info.category).toUpperCase() + "  /  " + juce::String (info.description),
                header.removeFromLeft (juce::jmax (0, header.getWidth() - 300)), juce::Justification::centredLeft);

    g.setColour (cyan);
    g.setFont (font (11.5f, true));
    auto meterArea = getLocalBounds().reduced (18, 10).withTrimmedTop (30).removeFromTop (18);
    g.drawText (meterText, meterArea, juce::Justification::centredLeft);

    casq::style::drawHalos (g, *this);
}

void ModulePanel::resized()
{
    auto area = getLocalBounds().reduced (18, 10);
    auto header = area.removeFromTop (30);
    removeButton.setBounds (header.removeFromRight (80).reduced (0, 2));
    header.removeFromRight (6);
    rightButton.setBounds (header.removeFromRight (32).reduced (0, 2));
    header.removeFromRight (4);
    leftButton.setBounds (header.removeFromRight (32).reduced (0, 2));
    header.removeFromRight (10);
    visualsButton.setBounds (header.removeFromRight (100).reduced (0, 2));

    auto meterRow = area.removeFromTop (22);
    clearMatchButton.setBounds (meterRow.removeFromRight (70).reduced (0, 1));
    meterRow.removeFromRight (6);
    captureMixButton.setBounds (meterRow.removeFromRight (130).reduced (0, 1));
    meterRow.removeFromRight (6);
    captureRefButton.setBounds (meterRow.removeFromRight (130).reduced (0, 1));

    area.removeFromTop (6);

    if (showVisual)
    {
        visual.setBounds (area.removeFromRight (330).withTrimmedBottom (4));
        area.removeFromRight (12);
    }

    if (cells.empty()) return;

    const int cols = showVisual ? 6 : 8;
    const int rows = ((int) cells.size() + cols - 1) / cols;
    const int cellW = area.getWidth() / cols;
    const int cellH = juce::jmin (112, area.getHeight() / juce::jmax (1, rows));

    size_t comboIndex = 0;
    for (int i = 0; i < (int) cells.size(); ++i)
    {
        const auto cell = juce::Rectangle<int> (area.getX() + (i % cols) * cellW, area.getY() + (i / cols) * cellH, cellW, cellH).reduced (4);
        auto* c = cells[(size_t) i];

        if (dynamic_cast<juce::ComboBox*> (c) != nullptr)
        {
            c->setBounds (cell.withSizeKeepingCentre (cell.getWidth() - 6, 26));
            if (comboIndex < comboLabels.size())
                comboLabels[comboIndex++]->setBounds (cell.withTrimmedTop (cell.getHeight() / 2 + 14).withHeight (18));
        }
        else if (dynamic_cast<juce::ToggleButton*> (c) != nullptr)
        {
            c->setBounds (cell.withSizeKeepingCentre (cell.getWidth() - 6, 30));
        }
        else
        {
            c->setBounds (cell);
        }
    }
}

} // namespace apex::ui
