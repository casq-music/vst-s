// Balance como aplicación independiente: corrige lo que entra por un dispositivo de entrada
// (por ejemplo un cable de audio virtual donde Ableton manda su salida) y lo envía a los audífonos.
// Así la corrección nunca queda dentro de una exportación.
//
// Es la misma app de JUCE de siempre, con tres cambios:
//   - la entrada no viene silenciada (JUCE la silencia por defecto para evitar acoples)
//   - la primera vez abre la configuración de audio y explica cómo conectarla
//   - recuerda dispositivos, preset y ajustes entre sesiones
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

#include "PluginEditor.h"

namespace
{

class BalanceApp final : public juce::JUCEApplication
{
public:
    BalanceApp()
    {
        juce::PropertiesFile::Options options;
        options.applicationName     = "Balance";
        options.filenameSuffix      = ".settings";
        options.folderName          = "CASQ";
        options.osxLibrarySubFolder = "Application Support";
        appProperties.setStorageParameters (options);
    }

    const juce::String getApplicationName() override    { return "Balance"; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override          { return false; }
    void anotherInstanceStarted (const juce::String&) override
    {
        if (window != nullptr)
            window->toFront (true);
    }

    void initialise (const juce::String&) override
    {
        auto* settings = appProperties.getUserSettings();
        const bool firstRun = ! settings->getBoolValue ("balanceAppConfigured", false);

        auto holder = std::make_unique<juce::StandalonePluginHolder> (settings, false, juce::String{}, nullptr,
                                                                      juce::Array<juce::StandalonePluginHolder::PluginInOuts>{}, false);
        if (firstRun)
        {
            holder->getMuteInputValue().setValue (false);
            settings->setValue ("balanceAppConfigured", true);
            settings->saveIfNeeded();
        }

        // La configuración de audio se muestra DENTRO de la ventana de Balance (botón "Audio")
        BalanceEditor::audioSettingsFactory() = [this]() -> std::unique_ptr<juce::Component>
        {
            if (window == nullptr)
                return {};
            return std::make_unique<juce::AudioDeviceSelectorComponent> (window->pluginHolder->deviceManager,
                                                                          0, 2, 0, 2, false, false, true, false);
        };

        window = std::make_unique<juce::StandaloneFilterWindow> ("Balance", juce::Colour (0xff0b0c12), std::move (holder));
        hideOptionsButton (*window);
        window->setVisible (true);

        if (firstRun)
            juce::Timer::callAfterDelay (400, [this] { showWelcome(); });
    }

    void shutdown() override
    {
        BalanceEditor::audioSettingsFactory() = nullptr;
        if (window != nullptr)
        {
            window->pluginHolder->savePluginState();
            window->pluginHolder->saveAudioDeviceState();
        }
        window = nullptr;
        appProperties.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (window != nullptr)
            window->pluginHolder->savePluginState();

        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
            juce::Timer::callAfterDelay (100, [] { if (auto* app = JUCEApplicationBase::getInstance()) app->systemRequestedQuit(); });
        else
            quit();
    }

private:
    static BalanceEditor* findEditor (juce::Component& root)
    {
        if (auto* e = dynamic_cast<BalanceEditor*> (&root))
            return e;
        for (auto* c : root.getChildren())
            if (auto* e = findEditor (*c))
                return e;
        return nullptr;
    }

    // El botón "Options" de JUCE abre menús y la configuración como ventanas aparte: se esconde
    static void hideOptionsButton (juce::Component& root)
    {
        for (auto* c : root.getChildren())
        {
            if (auto* b = dynamic_cast<juce::Button*> (c))
                if (b->getButtonText() == "Options")
                    b->setVisible (false);
            hideOptionsButton (*c);
        }
    }

    void showWelcome()
    {
        if (window == nullptr)
            return;

        auto* editor = findEditor (*window);
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::InfoIcon)
                                          .withTitle ("Balance - setup")
                                          .withMessage ("Balance corrects your headphones outside of Ableton, so the correction is never part of an export.\n\n"
            "1. Install a virtual audio cable (for example VB-Audio Virtual Cable, free).\n"
            "2. In Ableton: Preferences > Audio > Audio Output Device = the virtual cable.\n"
            "3. Here, in the Audio button (top right): Input = the virtual cable, Output = your headphones / interface.\n"
            "   Use the same driver type and sample rate in both (ASIO if your interface has it, otherwise Windows Audio).\n\n"
            "Leave Balance open while you mix. Your settings are remembered.")
                                          .withButton ("Open audio settings")
                                          .withParentComponent (editor),      // dentro de la ventana
                                      [this] (int)
                                      {
                                          if (window != nullptr)
                                              if (auto* ed = findEditor (*window))
                                                  ed->openAudioSettings();
                                      });
    }

    juce::ApplicationProperties appProperties;
    std::unique_ptr<juce::StandaloneFilterWindow> window;
};

} // namespace

JUCE_CREATE_APPLICATION_DEFINE (BalanceApp)
