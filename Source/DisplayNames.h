#pragma once

// Displayed names (English, French or Spanish, see SwellLang.h).
// The English lists of ChordEngine / Instruments stay the internal keys (tests, defaults, "Once" checks):
// only what the user sees goes through here. Parameter indices never change.

#include "StyleEngine.h"
#include "SwellSynth.h"
#include "SwellLang.h"

namespace DisplayNames
{
// Looks up an English name in a { en, fr, es } table; unknown names are shown as they are.
inline juce::String lookup (const juce::String& en, std::initializer_list<std::array<const char*, 3>> table)
{
    for (const auto& row : table)
        if (en == juce::String::fromUTF8 (row[0]))
            return swell::tr (row[0], row[1], row[2]);
    return en;
}

// "Melodic 3" -> "Mélodique 3": the trailing number is kept.
inline juce::String styleName (const juce::String& en)
{
    auto base = en.trimEnd();
    juce::String number;
    const int space = base.lastIndexOfChar (' ');
    if (space > 0 && base.substring (space + 1).containsOnly ("0123456789"))
    {
        number = base.substring (space);
        base = base.substring (0, space);
    }
    return lookup (base, {
        { "Once", "Une fois", "Una vez" },
        { "Basic", "Basique", "Básico" },
        { "Waltz", "Valse", "Vals" },
        { "Jazz Waltz", "Valse jazz", "Vals jazz" },
        { "Polyrhythm", "Polyrythmie", "Polirritmo" },
        { "Strumming", "Grattage", "Rasgueo" },
        { "Melodic", "Mélodique", "Melódico" },
    }) + number;
}

inline juce::StringArray styleNames()
{
    juce::StringArray out;
    for (const auto& s : ChordEngine::styleNames()) out.add (styleName (s));
    return out;
}

inline juce::String scaleName (const juce::String& en)
{
    return lookup (en, {
        { "Major", "Majeur", "Mayor" },
        { "Minor", "Mineur", "Menor" },
        { "Dorian", "Dorien", "Dórico" },
        { "Phrygian", "Phrygien", "Frigio" },
        { "Lydian", "Lydien", "Lidio" },
        { "Mixolydian", "Mixolydien", "Mixolidio" },
        { "Locrian", "Locrien", "Locrio" },
        { "Harmonic major", "Majeur harmonique", "Mayor armónica" },
        { "Dorian b5", "Dorien b5", "Dórico b5" },
        { "Phrygian b4", "Phrygien b4", "Frigio b4" },
        { "Lydian b3", "Lydien b3", "Lidio b3" },
        { "Mixolydian b2", "Mixolydien b2", "Mixolidio b2" },
        { "Lydian #2 #5", "Lydien #2 #5", "Lidio #2 #5" },
        { "Locrian bb7", "Locrien bb7", "Locrio bb7" },
        { "Harmonic minor", "Mineur harmonique", "Menor armónica" },
        { "Locrian #6", "Locrien #6", "Locrio #6" },
        { "Major #5", "Majeur #5", "Mayor #5" },
        { "Dorian #4", "Dorien #4", "Dórico #4" },
        { "Phrygian Dominant", "Phrygien dominant", "Frigio dominante" },
        { "Lydian #2", "Lydien #2", "Lidio #2" },
        { "Super-Locrian bb7", "Super-locrien bb7", "Superlocrio bb7" },
        { "Melodic minor", "Mineur mélodique", "Menor melódica" },
        { "Dorian b9", "Dorien b9", "Dórico b9" },
        { "Lydian #5", "Lydien #5", "Lidio #5" },
        { "Lydian Dominant", "Lydien dominant", "Lidio dominante" },
        { "Mixolydian b6", "Mixolydien b6", "Mixolidio b6" },
        { "Locrian #2", "Locrien #2", "Locrio #2" },
        { "Super-Locrian", "Super-locrien", "Superlocrio" },
        { "Double harmonic major", "Double harmonique majeur", "Doble armónica mayor" },
        { "Lydian #2 #6", "Lydien #2 #6", "Lidio #2 #6" },
        { "Ultra-Phrygian", "Ultra-phrygien", "Ultrafrigio" },
        { "Hungarian minor", "Mineur hongrois", "Menor húngara" },
        { "Oriental", "Oriental", "Oriental" },
        { "Ionian #2 #5", "Ionien #2 #5", "Jónico #2 #5" },
        { "Locrian bb3 bb7", "Locrien bb3 bb7", "Locrio bb3 bb7" },
        { "Neapolitan major", "Napolitain majeur", "Napolitana mayor" },
        { "Leading whole-tone", "Par tons avec sensible", "Tonos enteros con sensible" },
        { "Lydian Dominant #5", "Lydien dominant #5", "Lidio dominante #5" },
        { "Lydian Dominant b6", "Lydien dominant b6", "Lidio dominante b6" },
        { "Major locrian", "Locrien majeur", "Locrio mayor" },
        { "Semi-Locrian b4", "Semi-locrien b4", "Semilocrio b4" },
        { "Super-Locrian bb3", "Super-locrien bb3", "Superlocrio bb3" },
        { "Neapolitan minor", "Napolitain mineur", "Napolitana menor" },
        { "Lydian #6", "Lydien #6", "Lidio #6" },
        { "Mixolydian #5", "Mixolydien #5", "Mixolidio #5" },
        { "Aeolian #4", "Éolien #4", "Eólico #4" },
        { "Locrian Dominant", "Locrien dominant", "Locrio dominante" },
        { "Ionian #2", "Ionien #2", "Jónico #2" },
        { "Ultra-Locrian bb3", "Ultra-locrien bb3", "Ultralocrio bb3" },
    });
}

inline juce::StringArray scaleNames()
{
    juce::StringArray out;
    for (const auto& s : ChordEngine::scaleNames) out.add (scaleName (s));
    return out;
}

// "Off (style)" is translated; "Arp 1-2-3" / "Split 12-3" are pattern names and stay as they are.
inline juce::StringArray arpNames()
{
    auto out = ChordEngine::arpNames();
    out.set (0, swell::tr ("Off (style)", "Désactivé (style)", "Desactivado (estilo)"));
    for (auto& name : out)
        if (name.startsWith ("Guitar "))
            name = swell::tr ("Guitar ", "Guitare ", "Guitarra ") + name.fromFirstOccurrenceOf (" ", false, false);
    return out;
}

inline juce::StringArray voiceModeNames()
{
    return swell::tr ({ { "Close", "Serré", "Cerrado" },
                        { "Smooth", "Enchaîné", "Enlazado" },
                        { "Open", "Ouvert", "Abierto" },
                        { "Guitar", "Guitare", "Guitarra" } });
}

inline juce::StringArray instrumentNames()
{
    juce::StringArray out;
    for (const auto& s : Instruments::names)
        out.add (lookup (s, {
            { "Organ", "Orgue", "Órgano" },
            { "Strings", "Cordes", "Cuerdas" },
            { "MIDI Out", "Sortie MIDI", "Salida MIDI" },
        }));
    return out;
}

inline juce::StringArray effectNames()
{
    juce::StringArray out;
    for (const auto& s : Instruments::effectNames)
        out.add (lookup (s, {
            { "None", "Aucun", "Ninguno" },
            { "Room", "Pièce", "Sala" },
            { "Hall", "Salle", "Auditorio" },
            { "Church", "Église", "Iglesia" },
        }));
    return out;
}

// Chord families of the "Chord type" menu (ChordEngine::Quality::group).
inline juce::String chordFamily (const juce::String& en)
{
    return lookup (en, {
        { "Major", "Majeur", "Mayor" },
        { "Minor", "Mineur", "Menor" },
        { "Diminished", "Diminué", "Disminuido" },
        { "Suspended", "Suspendu", "Suspendido" },
        { "Power", "Power chord", "Power chord" },
    });
}
} // namespace DisplayNames
