#include "PluginEditor.h"
#include "CasqStyle.h"
#include "CasqIcons.h"
#include "UI/Theme.h"

using namespace balance::ui;

namespace
{
    constexpr int kWidth = 940;
    constexpr int kHeight = 640;
}

//==============================================================================
BalanceEditor::BalanceEditor (BalanceProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p),
      strengthKnob (p.apvts, "strength", "Strength",  "%",  0),
      bassKnob     (p.apvts, "bass",     "Bass",      "dB", 1),
      trebleKnob   (p.apvts, "treble",   "Treble",    "dB", 1),
      boostKnob    (p.apvts, "boost",    "Max boost", "dB", 1)
{
    setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (graph);

    // ---- Selector de presets
    addAndMakeVisible (presetBox);
    presetBox.setTextWhenNothingSelected ("Choose headphones...");
    presetBox.onChange = [this]
    {
        const int id = presetBox.getSelectedId();
        if (id >= 1 && id < (int) itemNames.size())
            audioProcessor.setPresetName (itemNames[(std::size_t) id]);
    };

    prevButton.onClick = [this] { stepPreset (-1); };
    nextButton.onClick = [this] { stepPreset (+1); };
    rescanButton.onClick = [this] { audioProcessor.reloadPresets(); rebuildPresetList(); };
    folderButton.onClick = []
    {
        auto folder = PresetLibrary::getUserFolder();
        folder.createDirectory();
        folder.revealToUser();
    };

    for (auto* b : { &prevButton, &nextButton, &rescanButton, &folderButton })
        addAndMakeVisible (*b);

    // ---- Modos
    phaseBox.addItemList ({ "Linear phase", "Zero latency" }, 1);
    channelsBox.addItemList ({ "L / R separate", "Average" }, 1);
    addAndMakeVisible (phaseBox);
    addAndMakeVisible (channelsBox);
    phaseAttachment    = std::make_unique<ComboAttachment> (p.apvts, "phase",    phaseBox);
    channelsAttachment = std::make_unique<ComboAttachment> (p.apvts, "channels", channelsBox);

    addAndMakeVisible (bypassButton);
    addAndMakeVisible (safeButton);
    bypassAttachment = std::make_unique<ButtonAttachment> (p.apvts, "bypass", bypassButton);
    safeAttachment   = std::make_unique<ButtonAttachment> (p.apvts, "safe",   safeButton);

    for (auto* k : { &strengthKnob, &bassKnob, &trebleKnob, &boostKnob })
        addAndMakeVisible (*k);

    infoLabel.setJustificationType (juce::Justification::centredLeft);
    infoLabel.setFont (font (12.5f, true));
    infoLabel.setColour (juce::Label::textColourId, text);
    addAndMakeVisible (infoLabel);

    noteLabel.setJustificationType (juce::Justification::topLeft);
    noteLabel.setFont (font (11.5f));
    noteLabel.setColour (juce::Label::textColourId, textDim);
    addAndMakeVisible (noteLabel);

    rebuildPresetList();
    if (audioSettingsFactory() != nullptr)          // solo en la app de Balance
    {
        audioButton.setTooltip ("Audio settings: input (virtual cable) and output (headphones).");
        audioButton.onClick = [this] { openAudioSettings(); };
        addAndMakeVisible (audioButton);
    }

    setSize (kWidth, kHeight);
    startTimerHz (15);
}

BalanceEditor::~BalanceEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

//==============================================================================
void BalanceEditor::rebuildPresetList()
{
    const auto infos = audioProcessor.getPresetInfos();
    const auto current = audioProcessor.getPresetName();

    presetBox.clear (juce::dontSendNotification);
    itemNames.assign (1, juce::String());          // posicion 0 sin uso: los ids empiezan en 1
    selectableIds.clear();

    presetBox.addItem ("No correction", 1);
    itemNames.push_back (juce::String());
    selectableIds.push_back (1);

    int selectedId = 1;
    int id = 2;

    auto addGroup = [&] (bool builtIn, const juce::String& heading)
    {
        bool any = false;
        for (const auto& info : infos)
            if (info.builtIn == builtIn)
            {
                if (! any)
                {
                    presetBox.addSectionHeading (heading);
                    any = true;
                }
                presetBox.addItem (info.name, id);
                itemNames.push_back (info.name);
                selectableIds.push_back (id);
                if (info.name == current)
                    selectedId = id;
                ++id;
            }
    };

    addGroup (true, "Built-in presets");
    addGroup (false, "My presets");

    presetBox.setSelectedId (selectedId, juce::dontSendNotification);
    lastDisplayVersion = -1;                       // fuerza actualizar el grafico
}

void BalanceEditor::stepPreset (int direction)
{
    if (selectableIds.empty())
        return;

    int index = 0;
    for (std::size_t i = 0; i < selectableIds.size(); ++i)
        if (selectableIds[i] == presetBox.getSelectedId())
            index = (int) i;

    const int n = (int) selectableIds.size();
    index = (index + direction + n) % n;
    presetBox.setSelectedId (selectableIds[(std::size_t) index], juce::sendNotificationSync);
}

void BalanceEditor::timerCallback()
{
    const int version = audioProcessor.getDisplayVersion();
    if (version != lastDisplayVersion)
    {
        lastDisplayVersion = version;
        const auto d = audioProcessor.getDisplayCopy();
        graph.setCurves (d);
        refreshInfo (d);
    }
}

void BalanceEditor::refreshInfo (const DisplayCurves& d)
{
    const auto infos = audioProcessor.getPresetInfos();
    PresetInfo shown;
    bool found = false;
    for (const auto& i : infos)
        if (i.name == d.presetName) { shown = i; found = true; }

    const double ms = d.sampleRate > 0.0 ? 1000.0 * d.latencySamples / d.sampleRate : 0.0;
    juce::String line;
    line << (found ? shown.name : juce::String ("No correction"))
         << "     Headroom  -" << juce::String (d.headroomDb, 1) << " dB"
         << "     Latency  " << juce::String (ms, 0) << " ms";
    infoLabel.setText (line, juce::dontSendNotification);

    juce::String note;
    if (found)
    {
        if (shown.category.isNotEmpty()) note << shown.category << ".  ";
        if (shown.note.isNotEmpty())     note << shown.note << "  ";
        if (shown.source.isNotEmpty())   note << "Source: " << shown.source;
    }
    else
    {
        note = "Pick your headphones above, or drop a preset .json into the Folder (button) and press Rescan.";
    }

    const auto report = audioProcessor.getPresetReport();
    if (report.isNotEmpty())
        note << "\nUnreadable presets:\n" << report;

    noteLabel.setText (note, juce::dontSendNotification);
}

//==============================================================================
void BalanceEditor::paint (juce::Graphics& g)
{
    casq::style::drawChassis (g, getLocalBounds().toFloat());

    // Logo (mismo sistema de luces para todos los plugins CASQ)
    casq::icons::draw (g, juce::Rectangle<float> (18.0f, 18.0f, 40.0f, 40.0f), casq::icons::Icon::balance);

    g.setColour (text);
    g.setFont (font (28.0f, true));
    g.drawText ("BALANCE", juce::Rectangle<int> (70, 14, 220, 34), juce::Justification::centredLeft);

    g.setColour (textDim);
    g.setFont (font (11.0f, true));
    g.drawText ("HEADPHONE CORRECTION", juce::Rectangle<int> (72, 44, 220, 16), juce::Justification::centredLeft);

    // Panel inferior
    casq::style::drawRecessedPanel (g, bottomPanel.toFloat(), 16.0f);
    g.setColour (outline.withAlpha (0.8f));
    g.drawRoundedRectangle (bottomPanel.toFloat().reduced (0.5f), 16.0f, 1.0f);

    // Luz de fondo de menús y botones (backlight)
    casq::style::drawHalos (g, *this);
}

void BalanceEditor::GearButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    getLookAndFeel().drawButtonBackground (g, *this, {}, highlighted, down);

    // Tuerca: 8 dientes y un agujero al centro
    auto b = getLocalBounds().toFloat().reduced (1.0f, 2.0f);
    b = b.withSizeKeepingCentre (b.getHeight(), b.getHeight()).translated (0.0f, down ? 1.0f : 0.0f);
    const auto c = b.getCentre();
    const float rOut = b.getHeight() * 0.30f, rIn = rOut * 0.74f, hole = rOut * 0.36f;
    juce::Path gear;
    constexpr int teeth = 8;
    for (int i = 0; i < teeth * 4; ++i)
    {
        const float a = juce::MathConstants<float>::twoPi * ((float) i - 0.5f) / (float) (teeth * 4);
        const float r = (i % 4 == 0 || i % 4 == 1) ? rOut : rIn;
        const juce::Point<float> p (c.x + r * std::sin (a), c.y - r * std::cos (a));
        if (i == 0) gear.startNewSubPath (p); else gear.lineTo (p);
    }
    gear.closeSubPath();
    gear.addEllipse (c.x - hole, c.y - hole, hole * 2.0f, hole * 2.0f);
    gear.setUsingNonZeroWinding (false);
    g.setColour (juce::Colour (0xffe8ebf7).withAlpha (highlighted ? 1.0f : 0.8f));
    g.fillPath (gear);
}

std::function<std::unique_ptr<juce::Component>()>& BalanceEditor::audioSettingsFactory()
{
    static std::function<std::unique_ptr<juce::Component>()> factory;
    return factory;
}

void BalanceEditor::openAudioSettings()
{
    if (settingsOverlay != nullptr || audioSettingsFactory() == nullptr)
        return;
    settingsOverlay = std::make_unique<SettingsOverlay>();
    settingsOverlay->content = audioSettingsFactory()();
    settingsOverlay->addAndMakeVisible (*settingsOverlay->content);
    settingsOverlay->closeButton.onClick = [this] { closeAudioSettings(); };
    settingsOverlay->addAndMakeVisible (settingsOverlay->closeButton);
    addAndMakeVisible (*settingsOverlay);
    settingsOverlay->setBounds (getLocalBounds());
}

void BalanceEditor::closeAudioSettings()
{
    if (settingsOverlay == nullptr)
        return;
    juce::Component::SafePointer<BalanceEditor> safe (this);
    juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->settingsOverlay.reset(); });   // no borrar dentro del clic
    settingsOverlay->setVisible (false);
}

void BalanceEditor::SettingsOverlay::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    casq::style::cachedShadow (g, panel.toFloat(), 18.0f, 0.8f, 18, { 0, 6 });
    g.setColour (casq::style::chassisColour);
    g.fillRoundedRectangle (panel.toFloat(), 18.0f);
    casq::style::bevel (g, panel.toFloat(), 18.0f, 0.12f, 0.5f);
    g.setColour (juce::Colour (0xffe8ebf7));
    g.setFont (balance::ui::font (15.0f, true));
    g.drawText ("AUDIO SETTINGS", panel.withHeight (48).withTrimmedLeft (22), juce::Justification::centredLeft);
    g.setColour (juce::Colour (0xff7f869c));
    g.setFont (balance::ui::font (11.5f));
    g.drawText ("Input = the virtual cable from Ableton.   Output = your headphones / interface.",
                panel.withTrimmedTop (34).withHeight (22).withTrimmedLeft (22), juce::Justification::centredLeft);
    casq::style::drawHalos (g, *this);
}

void BalanceEditor::SettingsOverlay::resized()
{
    panel = getLocalBounds().withSizeKeepingCentre (juce::jmin (620, getWidth() - 40), juce::jmin (520, getHeight() - 40));
    auto inner = panel.reduced (18);
    inner.removeFromTop (48);
    closeButton.setBounds (inner.removeFromBottom (34).removeFromRight (110));
    inner.removeFromBottom (8);
    if (content != nullptr)
        content->setBounds (inner);
}

void BalanceEditor::resized()
{
    if (settingsOverlay != nullptr)
        settingsOverlay->setBounds (getLocalBounds());

    auto area = getLocalBounds().reduced (18);

    // ---- Cabecera
    headerArea = area.removeFromTop (60);
    {
        auto row = headerArea.withTrimmedLeft (290).withSizeKeepingCentre (headerArea.getWidth() - 290, 34);

        bypassButton.setBounds (row.removeFromRight (96));
        row.removeFromRight (10);
        if (audioButton.isVisible())
        {
            audioButton.setBounds (row.removeFromRight (34));
            row.removeFromRight (6);
        }
        folderButton.setBounds (row.removeFromRight (66));
        row.removeFromRight (6);
        rescanButton.setBounds (row.removeFromRight (66));
        row.removeFromRight (10);
        nextButton.setBounds (row.removeFromRight (34));
        row.removeFromRight (4);
        prevButton.setBounds (row.removeFromRight (34));
        row.removeFromRight (6);
        presetBox.setBounds (row);
    }

    area.removeFromTop (8);
    graph.setBounds (area.removeFromTop (320));
    area.removeFromTop (12);

    // ---- Panel inferior
    bottomPanel = area;
    auto inner = bottomPanel.reduced (16);

    auto left = inner.removeFromLeft (420);
    const int kw = left.getWidth() / 4;
    strengthKnob.setBounds (left.removeFromLeft (kw));
    bassKnob.setBounds     (left.removeFromLeft (kw));
    trebleKnob.setBounds   (left.removeFromLeft (kw));
    boostKnob.setBounds    (left);

    inner.removeFromLeft (14);
    auto right = inner;

    auto row1 = right.removeFromTop (30);
    phaseBox.setBounds (row1.removeFromLeft (150));
    row1.removeFromLeft (8);
    channelsBox.setBounds (row1.removeFromLeft (150));
    row1.removeFromLeft (8);
    safeButton.setBounds (row1.removeFromLeft (110));

    right.removeFromTop (8);
    infoLabel.setBounds (right.removeFromTop (20));
    noteLabel.setBounds (right);
}
