#include "PresetLibrary.h"

#include <BinaryData.h>

#include <algorithm>
#include <cmath>

juce::File PresetLibrary::getUserFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("CASQ")
               .getChildFile ("Balance")
               .getChildFile ("Presets");
}

//==============================================================================
bool PresetLibrary::parse (const juce::String& jsonText, const juce::String& fallbackName,
                           HeadphonePreset& out, juce::String& error)
{
    const juce::var root = juce::JSON::parse (jsonText);

    if (! root.isObject())
    {
        error = "no es un JSON valido";
        return false;
    }

    auto readArray = [&root] (const char* key, std::vector<double>& dest)
    {
        dest.clear();
        if (auto* arr = root.getProperty (key, juce::var()).getArray())
            for (const auto& v : *arr)
                dest.push_back ((double) v);
        return ! dest.empty();
    };

    std::vector<double> freq, left, right;

    if (! readArray ("freq_hz", freq) || ! readArray ("left_db", left))
    {
        error = "faltan \"freq_hz\" o \"left_db\"";
        return false;
    }

    if (! readArray ("right_db", right))
        right = left;                                    // un solo canal: se usa para ambos

    if (freq.size() < 4 || left.size() != freq.size() || right.size() != freq.size())
    {
        error = "las listas deben tener la misma longitud (minimo 4 puntos)";
        return false;
    }

    for (std::size_t i = 0; i < freq.size(); ++i)
    {
        const bool ok = std::isfinite (freq[i]) && freq[i] > 0.0 && (i == 0 || freq[i] > freq[i - 1])
                        && std::isfinite (left[i]) && std::isfinite (right[i])
                        && std::fabs (left[i]) < 60.0 && std::fabs (right[i]) < 60.0;
        if (! ok)
        {
            error = "valores invalidos en el punto " + juce::String ((int) i + 1)
                    + " (las frecuencias deben ser crecientes y las desviaciones estar entre -60 y +60 dB)";
            return false;
        }
    }

    out.name     = root.getProperty ("name", juce::var()).toString().trim();
    out.category = root.getProperty ("category", juce::var()).toString().trim();
    out.source   = root.getProperty ("source", juce::var()).toString().trim();
    out.note     = root.getProperty ("note", juce::var()).toString().trim();

    if (out.name.isEmpty())
        out.name = fallbackName;
    if (out.category.isEmpty())
        out.category = "Other";

    out.left  = { freq, left };
    out.right = { freq, right };
    return true;
}

//==============================================================================
void PresetLibrary::reload()
{
    presets.clear();
    report.clear();

    // 1) Integrados
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
    {
        const char* resName = BinaryData::namedResourceList[i];
        int size = 0;
        const char* data = BinaryData::getNamedResource (resName, size);

        HeadphonePreset p;
        juce::String err;
        if (data != nullptr && parse (juce::String::fromUTF8 (data, size), resName, p, err))
        {
            p.builtIn = true;
            presets.push_back (std::move (p));
        }
        else
        {
            report << "Integrado " << resName << ": " << err << "\n";
        }
    }

    // 2) Carpeta del usuario
    const auto folder = getUserFolder();
    if (folder.isDirectory())
    {
        for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.json"))
        {
            HeadphonePreset p;
            juce::String err;
            if (parse (f.loadFileAsString(), f.getFileNameWithoutExtension(), p, err))
            {
                p.builtIn = false;
                presets.push_back (std::move (p));
            }
            else
            {
                report << f.getFileName() << ": " << err << "\n";
            }
        }
    }

    std::stable_sort (presets.begin(), presets.end(), [] (const HeadphonePreset& a, const HeadphonePreset& b)
    {
        if (a.builtIn != b.builtIn) return a.builtIn;     // integrados primero
        return a.name.compareNatural (b.name) < 0;
    });
}

const HeadphonePreset* PresetLibrary::find (const juce::String& name) const
{
    for (auto it = presets.rbegin(); it != presets.rend(); ++it)     // de atras hacia adelante: gana el del usuario
        if (it->name == name)
            return &(*it);

    return nullptr;
}
