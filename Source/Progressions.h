#pragma once

// Factory progressions of the PRESETS menu, written in roman numerals so they play in any key.
//   Upper case = major, lower case = minor. b / # before the numeral: a root outside the major scale
//   (bVII in C = Bb). After the numeral: 7, maj7, 9, maj9, 6, add9, sus2, sus4, 5, o (diminished),
//   o7, h7 (half-diminished). ":8" sets the length in beats (4 by default).
// These are common, generic progressions: nothing here comes from another product.

#include "ChordEngine.h"
#include "SwellLang.h"

namespace Progressions
{
struct Factory
{
    const char* category;   // English key, see categoryName()
    const char* name;
    bool minor;             // switches SCALE to Minor (else Major), the key stays
    const char* chords;
};

inline const std::vector<Factory>& factory()
{
    static const std::vector<Factory> list {
        { "Trap & Drill", "Dark Trap 1",   true,  "i bVI bIII bVII" },
        { "Trap & Drill", "Dark Trap 2",   true,  "i iv bVI V" },
        { "Trap & Drill", "Trap Bells",    true,  "i bIII bVII iv" },
        { "Trap & Drill", "Menace",        true,  "i:8 bVI:4 V:4" },
        { "Trap & Drill", "Drill 1",       true,  "i bVI iv V" },
        { "Trap & Drill", "Drill 2",       true,  "i bII i bVII" },
        { "Trap & Drill", "Phonk",         true,  "i bVII bVI bVII" },

        { "R&B & Neo-soul", "Neo Soul 1",  false, "IVmaj7 iii7 ii7 Imaj7" },
        { "R&B & Neo-soul", "Neo Soul 2",  false, "ii9 V7 Imaj9 vi7" },
        { "R&B & Neo-soul", "Slow Jam",    false, "Imaj7 vi7 ii9 V7" },
        { "R&B & Neo-soul", "Late Night",  true,  "i7 iv7 bVIImaj7 bIIImaj7" },
        { "R&B & Neo-soul", "Velvet",      false, "IVmaj9 V6 iii7 vi9" },
        { "R&B & Neo-soul", "Soul Minor",  true,  "i9 bVImaj7 iv7 V7" },

        { "Lo-fi & Jazz", "Lo-fi 1",       false, "ii7 V7 Imaj7 vi7" },
        { "Lo-fi & Jazz", "Lo-fi 2",       false, "Imaj7 vi7 IVmaj7 iv6" },
        { "Lo-fi & Jazz", "Lo-fi Rain",    true,  "i9 bVImaj7 iv7 v7" },
        { "Lo-fi & Jazz", "Jazz Turnaround", false, "iii7 vi7 ii7 V7" },
        { "Lo-fi & Jazz", "Two-Five-One", false, "ii7:4 V7:4 Imaj7:8" },
        { "Lo-fi & Jazz", "Dreamy",        false, "Imaj9 IVmaj9 Imaj9 IVmaj9" },

        { "Afro & Amapiano", "Afrobeats 1", false, "I iii vi IV" },
        { "Afro & Amapiano", "Afrobeats 2", false, "vi IV I V" },
        { "Afro & Amapiano", "Afro Love",  false, "IVmaj7 iii7 vi7 V" },
        { "Afro & Amapiano", "Amapiano 1", true,  "i9:8 iv9:8" },
        { "Afro & Amapiano", "Amapiano 2", false, "vi9 ii9 V Imaj7" },
        { "Afro & Amapiano", "Amapiano 3", false, "ii7 iii7 IVmaj7 iii7" },

        { "Pop & EDM", "Pop 1",            false, "I V vi IV" },
        { "Pop & EDM", "Pop 2",            false, "I vi IV V" },
        { "Pop & EDM", "Anthem",           false, "IV:4 V:4 vi:8" },
        { "Pop & EDM", "Future Bass",      false, "IVmaj7 V7 iii7 vi9" },
        { "Pop & EDM", "Club",             true,  "i bVII bVI bVII" },

        { "Emotional", "Sad 1",            false, "vi iii IV I" },
        { "Emotional", "Sad 2",            true,  "i v bVI iv" },
        { "Emotional", "Andalusian",       true,  "i bVII bVI V" },
        { "Emotional", "Cinematic",        true,  "i bIII bVII bVI" },
        { "Emotional", "Hope",             false, "IV I V vi" },

        { "Latin & Dancehall", "Reggaeton", true, "i iv bVII bIII" },
        { "Latin & Dancehall", "Dancehall", false, "I IV V IV" },
        { "Latin & Dancehall", "Bachata",  true,  "i iv V i" },

        { "Gospel & Soul", "Soul 1",       false, "I I7 IV iv" },
        { "Gospel & Soul", "Gospel 2-5-1", false, "ii7 V7 Imaj9:8" },
        { "Gospel & Soul", "Church",       false, "IV V iii vi" },
    };
    return list;
}

inline juce::String categoryName (const juce::String& en)
{
    if (en == "Emotional")        return swell::tr ("Emotional", "Émotion", "Emotivo");
    if (en == "Latin & Dancehall") return swell::tr ("Latin & Dancehall", "Latino & Dancehall", "Latino y dancehall");
    if (en == "Gospel & Soul")    return swell::tr ("Gospel & Soul", "Gospel & Soul", "Góspel y soul");
    return en;
}

// One token: "bVII", "ii7", "Imaj9:8"... Returns nothing when the token is not understood.
inline std::optional<ChordEngine::ChordItem> parseToken (const juce::String& token, int tonicPitch)
{
    auto body = token.upToFirstOccurrenceOf (":", false, false);
    const int beats = token.containsChar (':') ? token.fromFirstOccurrenceOf (":", false, false).getIntValue() : 4;

    int shift = 0;
    while (body.startsWithChar ('b') || body.startsWithChar ('#'))
    {
        shift += body.startsWithChar ('b') ? -1 : 1;
        body = body.substring (1);
    }

    static const char* numerals[] { "VII", "III", "VI", "IV", "II", "V", "I" };   // longest first
    static const int steps[] { 11, 4, 9, 5, 2, 7, 0 };
    int step = -1;
    bool minor = false;
    for (int k = 0; k < 7 && step < 0; ++k)
    {
        const juce::String n (numerals[k]);
        if (body.startsWith (n)) step = steps[k];
        else if (body.startsWith (n.toLowerCase())) { step = steps[k]; minor = true; }
        if (step >= 0) body = body.substring (n.length());
    }
    if (step < 0)
        return std::nullopt;

    juce::String suffix;
    if (body == "o")        suffix = "dim";
    else if (body == "o7")  suffix = "dim7";
    else if (body == "h7")  suffix = "m7b5";
    else if (body.startsWith ("sus") || body == "5") suffix = body;
    else if (minor && body == "maj7") suffix = "mmaj7";
    else suffix = (minor ? "m" : "") + body;

    for (const auto& q : ChordEngine::qualities())
        if (suffix == q.suffix)
            return ChordEngine::ChordItem { ((tonicPitch + step + shift) % 12 + 12) % 12, q.intervals, ChordEngine::snapBeats ((double) beats), q.suffix };
    return std::nullopt;
}

inline ChordEngine::Progression build (const Factory& f, int tonicPitch)
{
    ChordEngine::Progression prog;
    for (const auto& token : juce::StringArray::fromTokens (f.chords, " ", {}))
        if (auto chord = parseToken (token, tonicPitch))
            prog.push_back (*chord);
    return prog;
}

// "i - bVI - bIII - bVII", for the menu
inline juce::String degrees (const Factory& f)
{
    juce::StringArray out;
    for (const auto& token : juce::StringArray::fromTokens (f.chords, " ", {}))
        out.add (token.upToFirstOccurrenceOf (":", false, false));
    return out.joinIntoString (" - ");
}
} // namespace Progressions
