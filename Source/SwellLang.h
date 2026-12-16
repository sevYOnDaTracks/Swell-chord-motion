#pragma once
// Langue de l'interface des plugins Swell Audio.
// Anglais par défaut. Le français ou l'espagnol se choisit dans l'app Swell Audio (Réglages),
// qui écrit le fichier partagé plugin-settings.json : { "pluginLanguage": "en" | "fr" | "es" }.
//   macOS   : ~/Library/Application Support/Swell Audio/plugin-settings.json
//   Windows : %APPDATA%\Swell Audio\plugin-settings.json
// La langue de l'app est lue une fois par processus. Un plugin peut la remplacer par son propre choix
// (setLanguageOverride, gardé dans ses réglages) : il prend le pas sur celui de l'app, tout de suite.
// Chaque texte passé à tr() est retenu, ce qui permet de retraduire une interface déjà construite
// (retranslate) quand la langue change.
//
// Usage : swell::tr ("Output", "Sortie", "Salida")
// Les trois textes sont en UTF-8 (le CMake ajoute /utf-8 pour MSVC).

#include <array>
#include <atomic>
#include <initializer_list>
#include <mutex>
#include <set>
#include <juce_core/juce_core.h>

namespace swell
{
enum class Lang { en, fr, es };

inline juce::File pluginSettingsFile()
{
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    return base.getChildFile ("Application Support/Swell Audio/plugin-settings.json");
   #else
    return base.getChildFile ("Swell Audio/plugin-settings.json");
   #endif
}

// "fr" -> 1, "es" -> 2, anything else -> 0 (English)
inline int languageFromCode (const juce::String& code)
{
    const auto c = code.trim().toLowerCase();
    return c == "fr" ? 1 : (c == "es" ? 2 : 0);
}

inline const char* languageCode (int lang) { return lang == 1 ? "fr" : (lang == 2 ? "es" : "en"); }

inline Lang readLanguage()
{
    const auto file = pluginSettingsFile();
    if (! file.existsAsFile())
        return Lang::en;
    const auto json = juce::JSON::parse (file.loadFileAsString());
    return (Lang) languageFromCode (json.getProperty ("pluginLanguage", "en").toString());
}

// The language of the Swell Audio app (plugin-settings.json), read once
inline Lang appLanguage()
{
    static const Lang lang = readLanguage();
    return lang;
}

// The plug-in's own choice: -1 = follow the app, 0 = English, 1 = French, 2 = Spanish
inline std::atomic<int>& languageOverride()
{
    static std::atomic<int> value { -1 };
    return value;
}

inline std::atomic<int>& languageVersion()   // goes up at each change, for the open windows to follow
{
    static std::atomic<int> value { 0 };
    return value;
}

inline Lang language()
{
    const int chosen = languageOverride().load();
    return chosen >= 0 && chosen <= 2 ? (Lang) chosen : appLanguage();
}

inline void setLanguageOverride (int lang)
{
    languageOverride() = juce::jlimit (-1, 2, lang);
    ++languageVersion();
}

// Every text given to tr(), to translate an interface already built
struct TrRegistry
{
    std::mutex lock;
    std::set<std::array<const char*, 3>> texts;
};

inline TrRegistry& trRegistry()
{
    static TrRegistry registry;
    return registry;
}

inline juce::String tr (const char* en, const char* fr, const char* es)
{
    {
        auto& r = trRegistry();
        const std::lock_guard<std::mutex> guard (r.lock);
        r.texts.insert ({ en, fr, es });
    }
    switch (language())
    {
        case Lang::fr: return juce::String::fromUTF8 (fr);
        case Lang::es: return juce::String::fromUTF8 (es);
        case Lang::en: break;
    }
    return juce::String::fromUTF8 (en);
}

inline juce::StringArray tr (std::initializer_list<std::array<const char*, 3>> items)
{
    juce::StringArray out;
    for (const auto& i : items)
        out.add (tr (i[0], i[1], i[2]));
    return out;
}

// Turns texts shown in `from` into the current language: a text that never went through tr() (a chord name,
// a number) comes back unchanged. Built once per change of language, then used on every text of a window.
class Retranslator
{
public:
    explicit Retranslator (Lang from) : source ((int) from), target ((int) language())
    {
        auto& r = trRegistry();
        const std::lock_guard<std::mutex> guard (r.lock);
        for (const auto& t : r.texts)
            texts.push_back ({ juce::String::fromUTF8 (t[0]), juce::String::fromUTF8 (t[1]), juce::String::fromUTF8 (t[2]) });
    }

    juce::String operator() (const juce::String& text) const
    {
        if (text.isEmpty() || source == target) return text;
        for (const auto& t : texts)   // first in the language it was shown in, then in any
            if (t[(size_t) source] == text) return t[(size_t) target];
        for (const auto& t : texts)
            for (const auto& s : t)
                if (s == text) return t[(size_t) target];
        return text;
    }

private:
    int source, target;
    std::vector<std::array<juce::String, 3>> texts;
};
} // namespace swell
