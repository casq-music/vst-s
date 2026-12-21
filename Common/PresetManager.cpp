#include "PresetManager.h"

namespace casq
{

namespace
{
    const juce::Identifier kNameProp { "presetName" };
    const juce::Identifier kKindProp { "presetKind" };

    std::vector<juce::RangedAudioParameter*> rangedParameters (juce::AudioProcessor& proc)
    {
        std::vector<juce::RangedAudioParameter*> out;
        for (auto* p : proc.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
                out.push_back (rp);
        return out;
    }
}

PresetManager::PresetManager (juce::AudioProcessorValueTreeState& state, const juce::String& pluginName,
                              std::vector<FactoryPreset> factoryPresets,
                              std::vector<std::pair<juce::String, juce::String>> extraDefaults)
    : apvts (state), plugin (pluginName), factory (std::move (factoryPresets)), extras (std::move (extraDefaults))
{
    for (const auto& [key, value] : extras)
        if (! apvts.state.hasProperty (juce::Identifier (key)))
            apvts.state.setProperty (juce::Identifier (key), value, nullptr);
}

juce::File PresetManager::getFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("CASQ")
               .getChildFile (plugin)
               .getChildFile ("Presets");
}

juce::File PresetManager::fileFor (const juce::String& name) const
{
    return getFolder().getChildFile (juce::File::createLegalFileName (name.trim()) + ".xml");
}

bool PresetManager::isValidName (const juce::String& name)
{
    const auto n = name.trim();
    return n.isNotEmpty() && ! n.equalsIgnoreCase ("Init") && juce::File::createLegalFileName (n) == n;
}

//==============================================================================
std::vector<PresetManager::Entry> PresetManager::getEntries() const
{
    std::vector<Entry> out;
    out.push_back ({ "Init", Kind::init, 0 });

    for (int i = 0; i < (int) factory.size(); ++i)
        out.push_back ({ factory[(size_t) i].name, Kind::factory, i });

    auto files = getFolder().findChildFiles (juce::File::findFiles, false, "*.xml");
    files.sort();
    for (const auto& f : files)
        out.push_back ({ f.getFileNameWithoutExtension(), Kind::user, 0 });

    return out;
}

juce::String PresetManager::getCurrentName() const
{
    const auto n = apvts.state.getProperty (kNameProp).toString();
    return n.isEmpty() ? juce::String ("Init") : n;
}

PresetManager::Kind PresetManager::getCurrentKind() const
{
    return (Kind) (int) apvts.state.getProperty (kKindProp, (int) Kind::init);
}

void PresetManager::setCurrent (const juce::String& name, Kind kind)
{
    apvts.state.setProperty (kNameProp, name, nullptr);
    apvts.state.setProperty (kKindProp, (int) kind, nullptr);
}

void PresetManager::setParameter (juce::RangedAudioParameter& p, float normalisedValue)
{
    p.beginChangeGesture();
    p.setValueNotifyingHost (normalisedValue);
    p.endChangeGesture();
}

//==============================================================================
void PresetManager::load (const Entry& entry)
{
    auto params = rangedParameters (apvts.processor);

    // Siempre se parte de Init: así un preset que no menciona un parámetro lo deja en su valor por defecto
    for (auto* p : params)
        setParameter (*p, p->getDefaultValue());

    for (const auto& [key, value] : extras)
        apvts.state.setProperty (juce::Identifier (key), value, nullptr);

    if (entry.kind == Kind::factory && entry.index >= 0 && entry.index < (int) factory.size())
    {
        for (const auto& [id, value] : factory[(size_t) entry.index].values)
            if (auto* p = apvts.getParameter (id))
                setParameter (*p, p->convertTo0to1 (value));

        for (const auto& [key, value] : factory[(size_t) entry.index].extras)
            apvts.state.setProperty (juce::Identifier (key), value, nullptr);
    }
    else if (entry.kind == Kind::user)
    {
        if (auto xml = juce::XmlDocument::parse (fileFor (entry.name)))
        {
            for (auto* child : xml->getChildWithTagNameIterator ("PARAM"))
                if (auto* p = apvts.getParameter (child->getStringAttribute ("id")))
                    setParameter (*p, p->convertTo0to1 ((float) child->getDoubleAttribute ("value")));

            for (auto* child : xml->getChildWithTagNameIterator ("EXTRA"))
            {
                const auto key = child->getStringAttribute ("id");
                for (const auto& e : extras)
                    if (e.first == key)
                        apvts.state.setProperty (juce::Identifier (key), child->getStringAttribute ("value"), nullptr);
            }
        }
    }

    setCurrent (entry.name, entry.kind);
}

bool PresetManager::saveUser (const juce::String& rawName)
{
    const auto name = rawName.trim();
    if (! isValidName (name))
        return false;

    juce::XmlElement xml ("CASQPreset");
    xml.setAttribute ("plugin", plugin);
    xml.setAttribute ("version", 1);

    for (auto* p : rangedParameters (apvts.processor))
    {
        auto* e = xml.createNewChildElement ("PARAM");
        e->setAttribute ("id", p->getParameterID());
        e->setAttribute ("value", (double) p->convertFrom0to1 (p->getValue()));
    }

    for (const auto& e : extras)
    {
        auto* x = xml.createNewChildElement ("EXTRA");
        x->setAttribute ("id", e.first);
        x->setAttribute ("value", apvts.state.getProperty (juce::Identifier (e.first)).toString());
    }

    const auto file = fileFor (name);
    file.getParentDirectory().createDirectory();

    if (! xml.writeTo (file))
        return false;

    setCurrent (name, Kind::user);
    return true;
}

bool PresetManager::deleteUser (const juce::String& name)
{
    const auto file = fileFor (name);
    if (! file.existsAsFile() || ! file.deleteFile())
        return false;

    if (getCurrentKind() == Kind::user && getCurrentName() == name)
        setCurrent ("Init", Kind::init);

    return true;
}

bool PresetManager::userPresetExists (const juce::String& name) const
{
    return fileFor (name).existsAsFile();
}

} // namespace casq
