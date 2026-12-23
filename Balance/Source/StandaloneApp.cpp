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

        window = std::make_unique<juce::StandaloneFilterWindow> ("Balance", juce::Colour (0xff0b0c12), std::move (holder));
        window->setVisible (true);

        if (firstRun)
            juce::Timer::callAfterDelay (400, [this] { showWelcome(); });
    }

    void shutdown() override
    {
        if (window != nullptr)
            window->pluginHolder->savePluginState();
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
    void showWelcome()
    {
        if (window == nullptr)
            return;

        juce::AlertWindow::showMessageBoxAsync (
            juce::MessageBoxIconType::InfoIcon, "Balance - setup",
            "Balance corrects your headphones outside of Ableton, so the correction is never part of an export.\n\n"
            "1. Install a virtual audio cable (for example VB-Audio Virtual Cable, free).\n"
            "2. In Ableton: Preferences > Audio > Audio Output Device = the virtual cable.\n"
            "3. Here, in Options > Audio Settings: Input = the virtual cable, Output = your headphones / interface.\n"
            "   Use the same driver type and sample rate in both (ASIO if your interface has it, otherwise Windows Audio).\n\n"
            "Leave Balance open while you mix. Your settings are remembered.",
            "Open audio settings", window.get(),
            juce::ModalCallbackFunction::create ([this] (int)
            {
                if (window != nullptr)
                    window->pluginHolder->showAudioSettingsDialog();
            }));
    }

    juce::ApplicationProperties appProperties;
    std::unique_ptr<juce::StandaloneFilterWindow> window;
};

} // namespace

JUCE_CREATE_APPLICATION_DEFINE (BalanceApp)
