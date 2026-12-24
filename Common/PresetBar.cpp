#include "PresetBar.h"

namespace casq
{

namespace
{
    const juce::Colour kButtonBg   { 0xff1b1d29 };
    const juce::Colour kButtonLine { 0xff2a2d3d };
    const juce::Colour kText       { 0xffe8ebf7 };
    const juce::Colour kAccent     { 0xff61ffbd };

    void styleButton (juce::TextButton& b)
    {
        b.setColour (juce::TextButton::buttonColourId, kButtonBg);
        b.setColour (juce::TextButton::buttonOnColourId, kButtonBg);
        b.setColour (juce::TextButton::textColourOffId, kText);
        b.setColour (juce::TextButton::textColourOnId, kAccent);
        b.setColour (juce::ComboBox::outlineColourId, kButtonLine);
    }
}

PresetBar::PresetBar (PresetManager& m) : manager (m)
{
    for (auto* b : { &prevButton, &nextButton, &saveButton })
    {
        styleButton (*b);
        addAndMakeVisible (*b);
    }

    prevButton.onClick = [this] { step (-1); };
    nextButton.onClick = [this] { step (+1); };
    saveButton.onClick = [this] { showSaveMenu(); };

    box.setJustificationType (juce::Justification::centred);
    box.onChange = [this]
    {
        const int id = box.getSelectedId();
        if (id >= 1 && id <= (int) entries.size())
        {
            manager.load (entries[(size_t) id - 1]);
            shownName = manager.getCurrentName();
            shownKind = manager.getCurrentKind();
        }
    };
    addAndMakeVisible (box);

    refreshList();
    startTimerHz (4);
}

PresetBar::~PresetBar()
{
    stopTimer();
    if (nameDialog != nullptr)
        nameDialog->exitModalState (0);
}

//==============================================================================
void PresetBar::refreshList()
{
    entries = manager.getEntries();
    shownName = manager.getCurrentName();
    shownKind = manager.getCurrentKind();

    box.clear (juce::dontSendNotification);

    int selected = 0;
    bool factoryHeading = false, userHeading = false;

    for (int i = 0; i < (int) entries.size(); ++i)
    {
        const auto& e = entries[(size_t) i];

        if (e.kind == PresetManager::Kind::factory && ! factoryHeading)
        {
            box.addSectionHeading ("Factory");
            factoryHeading = true;
        }
        if (e.kind == PresetManager::Kind::user && ! userHeading)
        {
            box.addSectionHeading ("User");
            userHeading = true;
        }

        box.addItem (e.name, i + 1);

        if (e.name == shownName && e.kind == shownKind)
            selected = i + 1;
    }

    if (selected > 0)
        box.setSelectedId (selected, juce::dontSendNotification);
    else
        box.setText (shownName, juce::dontSendNotification);
}

void PresetBar::timerCallback()
{
    // Si el host cargó un estado (por ejemplo al abrir un set de Live), actualizar el nombre mostrado
    if (manager.getCurrentName() != shownName || manager.getCurrentKind() != shownKind)
        refreshList();
}

void PresetBar::step (int direction)
{
    if (entries.empty())
        return;

    int index = box.getSelectedId() - 1;
    if (index < 0)
        index = 0;

    const int n = (int) entries.size();
    index = (index + direction + n) % n;
    box.setSelectedId (index + 1, juce::sendNotificationSync);
}

//==============================================================================
void PresetBar::showSaveMenu()
{
    const bool isUser = manager.getCurrentKind() == PresetManager::Kind::user;
    const auto current = manager.getCurrentName();

    juce::PopupMenu menu;
    menu.addItem (1, isUser ? "Save \"" + current + "\"" : juce::String ("Save"), isUser);
    menu.addItem (2, "Save as new preset...");
    menu.addItem (3, isUser ? "Delete \"" + current + "\"" : juce::String ("Delete"), isUser);
    menu.addSeparator();
    menu.addItem (4, "Open presets folder");

    menu.setLookAndFeel (&getLookAndFeel());   // mismo estilo que el plugin
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&saveButton).withParentComponent (getTopLevelComponent()),
        [this, current, isUser] (int result)
        {
            if (result == 1 && isUser)
            {
                manager.saveUser (current);
                refreshList();
            }
            else if (result == 2)
            {
                askNameAndSave (isUser ? current : juce::String());
            }
            else if (result == 3 && isUser)
            {
                confirmDelete (current);
            }
            else if (result == 4)
            {
                auto folder = manager.getFolder();
                folder.createDirectory();
                folder.revealToUser();
            }
        });
}

void PresetBar::askNameAndSave (const juce::String& suggested)
{
    auto* dialog = new juce::AlertWindow ("Save preset", "Preset name:", juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor ("name", suggested);
    dialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    nameDialog = dialog;

    juce::Component::SafePointer<PresetBar> safeThis (this);

    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([safeThis, dialog] (int result)
    {
        if (safeThis == nullptr || result != 1)
            return;

        const auto name = dialog->getTextEditorContents ("name").trim();

        if (! PresetManager::isValidName (name))
        {
            juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                              .withIconType (juce::MessageBoxIconType::WarningIcon)
                                              .withTitle ("Invalid name")
                                              .withMessage ("Use a name that is not empty, is not \"Init\" and has no special characters like / \\ : * ? \" < > |")
                                              .withButton ("OK")
                                              .withAssociatedComponent (safeThis.getComponent()),
                                          nullptr);
            return;
        }

        safeThis->saveWithOverwriteCheck (name);
    }), true);
}

void PresetBar::saveWithOverwriteCheck (const juce::String& name)
{
    if (! manager.userPresetExists (name))
    {
        manager.saveUser (name);
        refreshList();
        return;
    }

    juce::Component::SafePointer<PresetBar> safeThis (this);
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Overwrite preset?")
                                      .withMessage ("A preset called \"" + name + "\" already exists.")
                                      .withButton ("Overwrite")
                                      .withButton ("Cancel")
                                      .withAssociatedComponent (this),
                                  [safeThis, name] (int result)
                                  {
                                      if (safeThis != nullptr && result == 1)
                                      {
                                          safeThis->manager.saveUser (name);
                                          safeThis->refreshList();
                                      }
                                  });
}

void PresetBar::confirmDelete (const juce::String& name)
{
    juce::Component::SafePointer<PresetBar> safeThis (this);
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Delete preset?")
                                      .withMessage ("\"" + name + "\" will be deleted from the presets folder.")
                                      .withButton ("Delete")
                                      .withButton ("Cancel")
                                      .withAssociatedComponent (this),
                                  [safeThis, name] (int result)
                                  {
                                      if (safeThis != nullptr && result == 1)
                                      {
                                          safeThis->manager.deleteUser (name);
                                          safeThis->refreshList();
                                      }
                                  });
}

//==============================================================================
void PresetBar::paint (juce::Graphics&) {}

void PresetBar::resized()
{
    auto r = getLocalBounds();
    saveButton.setBounds (r.removeFromRight (64));
    r.removeFromRight (8);
    nextButton.setBounds (r.removeFromRight (32));
    r.removeFromRight (4);
    prevButton.setBounds (r.removeFromLeft (32));
    r.removeFromLeft (4);
    box.setBounds (r);
}

} // namespace casq
