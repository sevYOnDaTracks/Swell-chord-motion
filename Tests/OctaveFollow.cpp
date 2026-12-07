// Regression tests for chord heights. Chords and bass must climb with the degree of their root,
// from the tonic (I) up to VII, in every key, scale, style and range setting. Earlier releases folded
// the voicings back at the range start (three semitones under the tonic), so in E major the chords on
// C#m and D#dim dropped back down and their bass fell an octave under the tonic.
#include "PluginProcessor.h"
#include <iostream>
#include <numeric>
#include <stdexcept>

using namespace juce;
using namespace ChordEngine;

namespace
{
int failures = 0;
void check (bool ok, const String& message)
{
    if (! ok && ++failures <= 25)
        std::cerr << "FAIL: " << message << '\n';
}

struct Heard
{
    std::vector<int> chord, bass;   // every note-on, in order
    int lowChord() const { return chord.empty() ? -1 : *std::min_element (chord.begin(), chord.end()); }
    int highChord() const { return chord.empty() ? -1 : *std::max_element (chord.begin(), chord.end()); }
    int lowBass() const { return bass.empty() ? -1 : *std::min_element (bass.begin(), bass.end()); }
    double meanChord() const { return chord.empty() ? 0.0 : std::accumulate (chord.begin(), chord.end(), 0.0) / (double) chord.size(); }
};

// Notes of each chord of a progression, split by the chord boundaries of the style
std::vector<Heard> render (const Progression& prog, const Voicing& v, int style, const ArpSettings& arp = {})
{
    std::vector<Heard> heard (prog.size());
    const auto bounds = chordBoundaries (prog, style);
    for (const auto& e : renderProgression (prog, v, style, arp, 0))
    {
        if (! e.on || e.kind != NoteEvent::noteEvent) continue;
        check (e.note >= 0 && e.note <= 127, "Note out of MIDI range: " + String (e.note));
        size_t k = 0;
        while (k + 1 < prog.size() && e.ppq >= bounds[k + 1] - 1.0e-9) ++k;
        (e.channel == 1 ? heard[k].chord : heard[k].bass).push_back (e.note);
    }
    return heard;
}

String label (int key, int scale) { return keyNames[key] + " " + scaleNames[scale]; }

// The case from the report: E major, chords played from E up to D#dim.
void checkEMajorReport()
{
    const int key = 4, scale = 0, once = styleNames().indexOf ("Once");
    Progression prog;
    for (int d = 0; d < 7; ++d) prog.push_back (*paletteChord (key, scale, d, 1));
    const auto heard = render (prog, { key, scale }, once);
    // Bass E F# G# A B C# D#
    const int bass[] { 28, 30, 32, 33, 35, 37, 39 };
    // Each triad: its fifth under the root, the root two octaves above the bass, then the third
    const std::vector<std::vector<int>> chords { { 47, 52, 56 }, { 49, 54, 57 }, { 51, 56, 59 }, { 52, 57, 61 },
                                                 { 54, 59, 63 }, { 56, 61, 64 }, { 57, 63, 66 } };
    for (size_t d = 0; d < 7; ++d)
    {
        auto c = heard[d].chord;
        std::sort (c.begin(), c.end());
        check (heard[d].bass == std::vector<int> { bass[d] }, "E major bass, degree " + String ((int) d + 1));
        check (c == chords[d], "E major chord, degree " + String ((int) d + 1));
    }
}

// The example from the user's piano roll: Am - G - F in C major, each chord with its fifth under the
// root, moving down with the bass (FL Studio names: A2 | E4 A4 C5, G2 | D4 G4 B4, F2 | C4 F4 A4).
void checkAmGFExample()
{
    Progression prog { *paletteChord (0, 0, 5, 1), *paletteChord (0, 0, 4, 1), *paletteChord (0, 0, 3, 1) };
    const auto heard = render (prog, { 0, 0 }, styleNames().indexOf ("Once"));
    const std::vector<std::vector<int>> chords { { 52, 57, 60 }, { 50, 55, 59 }, { 48, 53, 57 } };
    const int bass[] { 33, 31, 29 };
    for (size_t i = 0; i < 3; ++i)
    {
        auto c = heard[i].chord;
        std::sort (c.begin(), c.end());
        check (c == chords[i] && heard[i].bass == std::vector<int> { bass[i] }, "Am - G - F example, chord " + String ((int) i + 1));
    }
}

// Every palette row, every key spelling and every scale: higher degree = higher chord and bass.
void checkPaletteClimbs()
{
    const int once = styleNames().indexOf ("Once");
    for (int key = 0; key < keyNames.size(); ++key)
        for (int scale = 0; scale < scaleNames.size(); ++scale)
            for (int row = 0; row < 4; ++row)
            {
                std::optional<Heard> previous;
                for (int d = 0; d < 7; ++d)
                {
                    auto chord = paletteChord (key, scale, d, row);
                    if (! chord) continue;
                    const auto heard = render ({ *chord }, { key, scale }, once).front();
                    const String where = label (key, scale) + " row " + String (row) + " degree " + String (d + 1);
                    // The chord is built around its root, two octaves above the bass, with at most its fifth under it
                    check (std::find (heard.chord.begin(), heard.chord.end(), heard.lowBass() + 24) != heard.chord.end(),
                           "Root missing two octaves above the bass: " + where);
                    check (heard.lowChord() >= heard.lowBass() + 24 - 7 && heard.lowChord() <= heard.lowBass() + 24,
                           "Chord not around its root: " + where);
                    if (previous)
                    {
                        // Neighbours with different fifths (b5, #5) may share their lowest note, never fall an octave
                        check (heard.lowBass() > previous->lowBass(), "Bass fell: " + where);
                        check (heard.meanChord() > previous->meanChord(), "Chord got lower: " + where);
                        check (heard.lowChord() >= previous->lowChord() - 2, "Chord fell: " + where);
                        check (heard.highChord() >= previous->highChord() - 2, "Top note fell: " + where);
                    }
                    previous = heard;
                }
            }
}

// Every style and arpeggio, with every degree as the starting point of an ascending run. Patterns add
// their own notes (a scale step under the chord, the fifth under the bass, the root left out of a two-note
// arpeggio...), so two neighbours may share notes. What must never happen is a fall: the average height
// never goes down, and the lowest note never drops by more than two semitones (an octave fold dropped
// it by up to ten). The strict climb of the voicings themselves is checked in checkPaletteClimbs.
void checkStylesClimb()
{
    for (int key = 0; key < keyNames.size(); ++key)
        for (int scale = 0; scale < scaleNames.size(); ++scale)
            for (int style = 0; style < styleNames().size(); ++style)
                for (int arp = 0; arp <= (style == 0 ? arpNames().size() : 0); ++arp)
                {
                    const ArpSettings settings { arp, 1, false };
                    std::vector<Heard> heard;
                    for (int d = 0; d < 7; ++d)
                        if (auto chord = paletteChord (key, scale, d, 1))
                            heard.push_back (render ({ *chord }, { key, scale }, style, settings).front());
                    for (int d = 1; d < (int) heard.size(); ++d)
                    {
                        const String where = label (key, scale) + " " + styleNames()[style] + " arp " + String (arp)
                                             + " degree " + String (d + 1);
                        const auto& now = heard[(size_t) d];
                        const auto& before = heard[(size_t) d - 1];
                        if (! now.bass.empty())
                        {
                            const double mean = std::accumulate (now.bass.begin(), now.bass.end(), 0.0) / (double) now.bass.size();
                            const double meanBefore = std::accumulate (before.bass.begin(), before.bass.end(), 0.0) / (double) before.bass.size();
                            check (mean >= meanBefore, "Bass got lower: " + where);
                            check (now.lowBass() >= before.lowBass() - 2, "Bass fell: " + where);
                        }
                        if (! now.chord.empty())
                        {
                            check (now.meanChord() >= before.meanChord(), "Chord got lower: " + where);
                            check (now.lowChord() >= before.lowChord() - 2, "Chord fell: " + where);
                            check (now.highChord() >= before.highChord() - 2, "Top note fell: " + where);
                        }
                    }
                }
}

// A long progression that keeps going up the scale: each chord sounds at the same height every
// time it comes back, so nothing drifts towards the low or high end.
void checkNoDrift()
{
    for (const char* name : { "Once", "Basic 1", "Dance 1", "Pop 1" })
    {
        const int style = styleNames().indexOf (name);
        for (int key : { 4, 9 })
        {
            Progression prog;
            for (int round = 0; round < 8; ++round)
                for (int d = 0; d < 7; ++d)
                {
                    auto c = *paletteChord (key, 0, d, round % 2 == 0 ? 1 : 3);
                    c.beats = 4;
                    prog.push_back (c);
                }
            const auto heard = render (prog, { key, 0 }, style);
            for (size_t i = 14; i < prog.size(); ++i)
            {
                const String where = String (name) + " " + keyNames[key] + " chord " + String ((int) i);
                check (heard[i].lowChord() == heard[i - 14].lowChord() && heard[i].highChord() == heard[i - 14].highChord(),
                       "Chord height drifted: " + where);
                check (heard[i].lowBass() == heard[i - 14].lowBass(), "Bass height drifted: " + where);
            }
        }
    }
}

// The Ranges menu moves the registers, never the order of the degrees
void checkRangesKeepOrder()
{
    const int once = styleNames().indexOf ("Once");
    for (int key : { 4, 0, 11 })
        for (int shift = -12; shift <= 12; ++shift)
        {
            const Voicing v { key, 0, shift, shift };
            std::optional<Heard> previous;
            for (int d = 0; d < 7; ++d)
            {
                const auto heard = render ({ *paletteChord (key, 0, d, 1) }, v, once).front();
                const String where = keyNames[key] + " shift " + String (shift) + " degree " + String (d + 1);
                if (previous)
                {
                    check (heard.lowBass() > previous->lowBass(), "Bass fell: " + where);
                    check (heard.meanChord() > previous->meanChord(), "Chord got lower: " + where);
                }
                previous = heard;
            }
            if (shift > -12)
            {
                const auto now = render ({ *paletteChord (key, 0, 0, 1) }, v, once).front();
                const auto lower = render ({ *paletteChord (key, 0, 0, 1) }, { key, 0, shift - 1, shift - 1 }, once).front();
                check (now.lowChord() >= lower.lowChord() && now.lowBass() >= lower.lowBass(),
                       "A higher range played lower: " + keyNames[key] + " shift " + String (shift));
            }
        }
}

// The palette click and the DAW playback use the same voicing as the file
void checkLivePlayback()
{
    SwellChordMotionProcessor proc;
    auto choose = [&proc] (const char* id, int value)
    {
        auto* param = proc.apvts.getParameter (id);
        param->setValueNotifyingHost (param->convertTo0to1 ((float) value));
    };
    choose ("key", 4);
    choose ("style", styleNames().indexOf ("Once"));
    proc.prepareToPlay (48000, 512);
    int previousLow = 0, previousBass = 0;
    for (int d = 0; d < 7; ++d)
    {
        AudioBuffer<float> audio (2, 512);
        MidiBuffer midi;
        proc.startPreview (*paletteChord (4, 0, d, 1));
        proc.processBlock (audio, midi);
        int low = 128, bass = 128;
        for (const auto event : midi)
            if (auto m = event.getMessage(); m.isNoteOn())
                (m.getChannel() == 1 ? low : bass) = std::min (m.getChannel() == 1 ? low : bass, m.getNoteNumber());
        check (low < 128 && bass < 128, "Palette click is silent, degree " + String (d + 1));
        check (low > previousLow && bass > previousBass, "Palette click got lower, degree " + String (d + 1));
        previousLow = low;
        previousBass = bass;
        proc.stopPreview();
        midi.clear();
        proc.processBlock (audio, midi);
    }
}
} // namespace

int main()
{
    swell::Licence::unlockForTesting(); // rendu hors ligne, sans fichier de licence
    ScopedJuceInitialiser_GUI gui;
    checkEMajorReport();
    checkAmGFExample();
    checkPaletteClimbs();
    checkStylesClimb();
    checkNoDrift();
    checkRangesKeepOrder();
    checkLivePlayback();
    if (failures > 0)
    {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "Chords climb with their degree in 17 keys x 49 scales, 57 styles and 21 arpeggios, without drift.\n";
}
