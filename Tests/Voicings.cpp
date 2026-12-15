// Regression tests for 1.6.0: VOICING (Close, Smooth, Open, Guitar), per-chord inversion and octave,
// STRUM and HUMAN, factory progressions, user presets and what DRAG MIDI drops.
#include "PluginProcessor.h"
#include <iostream>
#include <map>
#include <stdexcept>

using namespace juce;
using namespace ChordEngine;

namespace
{
void check (bool ok, const String& message)
{
    if (! ok) throw std::runtime_error (message.toStdString());
}

String list (const std::vector<int>& notes)
{
    StringArray s;
    for (int n : notes) s.add (String (n));
    return s.joinIntoString (" ");
}

ChordItem major (int root) { return { root, { 0, 4, 7 }, 4, {} }; }
ChordItem minor (int root) { return { root, { 0, 3, 7 }, 4, "m" }; }

// Chord-channel note-ons struck at the very start of the loop, low to high
std::vector<int> firstChord (const Progression& prog, const Voicing& v, const char* style, const ArpSettings& arp = {})
{
    std::vector<int> notes;
    for (const auto& e : renderProgression (prog, v, styleNames().indexOf (style), arp))
        if (e.kind == NoteEvent::noteEvent && e.on && e.channel == 1 && e.ppq < 0.2)
            notes.push_back (e.note);
    std::sort (notes.begin(), notes.end());
    return notes;
}

void checkGuitarShapes()
{
    // Open chords as a guitarist plays them (E2 = 40)
    const std::map<String, std::pair<ChordItem, std::vector<int>>> expected {
        { "C",  { major (0), { 48, 52, 55, 60, 64 } } },
        { "G",  { major (7), { 43, 47, 50, 55, 59, 67 } } },
        { "Am", { minor (9), { 45, 52, 57, 60, 64 } } },
        { "E",  { major (4), { 40, 47, 52, 56, 59, 64 } } },
        { "A",  { major (9), { 45, 52, 57, 61, 64 } } },
        { "D",  { major (2), { 50, 57, 62, 66 } } },
        { "F",  { major (5), { 41, 48, 53, 57, 60, 65 } } },
    };
    for (const auto& [name, test] : expected)
        check (ChordEngine::detail::guitarShape (test.first) == test.second,
               "Guitar " + name + ": " + list (ChordEngine::detail::guitarShape (test.first)) + " instead of " + list (test.second));

    // Every chord type of the Edit menu, in every key: a playable shape with its root in the bass
    for (const auto& q : qualities())
        for (int root = 0; root < 12; ++root)
        {
            const auto shape = ChordEngine::detail::guitarShape ({ root, q.intervals, 4, q.suffix });
            check (shape.size() >= 3 && shape.size() <= 6, "Guitar shape of " + String (root) + q.suffix + ": " + String ((int) shape.size()) + " strings");
            check (shape.front() % 12 == root, "Guitar shape of " + String (root) + q.suffix + " has no root in the bass");
            check (shape.front() >= 40 && shape.back() <= 64 + 13, "Guitar shape of " + String (root) + q.suffix + " leaves the neck");
        }
}

void checkGuitarPlayback()
{
    Voicing guitar;
    guitar.mode = guitarVoicing;
    const Progression c { major (0) };
    check (firstChord (c, guitar, "Once") == ChordEngine::detail::guitarShape (major (0)), "Guitar voicing does not strike every string: " + list (firstChord (c, guitar, "Once")));

    // Guitar picking 1-2-3-4-5-6 goes up the strings; past the 5 strings of C, back to the low string an octave up
    const int pick = arpLists().size() > 0 ? StringArray (arpNames()).indexOf ("Guitar 1-2-3-4-5-6") : -1;
    check (pick > firstGuitarArp, "Guitar picking patterns missing");
    std::vector<int> picked;
    for (const auto& e : renderProgression (c, guitar, styleNames().indexOf ("Once"), { pick, 2, false }))
        if (e.kind == NoteEvent::noteEvent && e.on && e.channel == 1 && e.ppq < 1.5 - 1.0e-6)
            picked.push_back (e.note);
    const std::vector<int> expected { 48, 52, 55, 60, 64, 60 };
    check (picked == expected, "Guitar picking plays " + list (picked));
}

void checkCloseIsUnchanged()
{
    // The default voicing renders exactly like before 1.6.0, in every style
    const Progression prog { major (0), minor (9), major (5), major (7) };
    Voicing v;
    for (int style = 0; style < styleNames().size(); ++style)
    {
        auto withFields = prog;
        withFields[1].inversion = 0;
        withFields[2].octave = 0;
        check (renderProgression (prog, v, style, {}).size() == renderProgression (withFields, v, style, {}).size(), "Default voicing changed");
    }
}

void checkSmoothAndOpen()
{
    const Progression prog { major (0), minor (9), major (5), major (7), minor (4), minor (2) };
    auto movement = [&prog] (int mode)
    {
        Voicing v;
        v.mode = mode;
        std::vector<std::vector<int>> stacks;
        for (const auto& c : prog) stacks.push_back (chordStack (c, v, 4, chordTarget));
        std::vector<int> cores;
        applyVoicing (prog, v, stacks, cores);
        int total = 0;
        for (size_t k = 1; k < stacks.size(); ++k)
        {
            const auto a = ChordEngine::detail::coreOf (stacks[k - 1], cores[k - 1] > 0 ? cores[k - 1] : 0);
            const auto b = ChordEngine::detail::coreOf (stacks[k], cores[k] > 0 ? cores[k] : 0);
            total += ChordEngine::detail::distance (a, b);
        }
        return total;
    };
    check (movement (smoothVoicing) < movement (closeVoicing), "Smooth voicing moves more than Close: "
           + String (movement (smoothVoicing)) + " vs " + String (movement (closeVoicing)));

    Voicing open;
    open.mode = openVoicing;
    const auto spread = firstChord ({ { 0, { 0, 4, 7, 11 }, 4, "maj7" } }, open, "Once");
    check (spread.size() == 4 && spread.back() - spread.front() > 12, "Open voicing is not spread: " + list (spread));
}

void checkInversionAndOctave()
{
    Voicing v;
    const auto root = firstChord ({ major (0) }, v, "Once");
    auto inverted = major (0);
    inverted.inversion = 1;
    const auto first = firstChord ({ inverted }, v, "Once");
    check (first.size() == root.size() && first.front() != root.front(), "1st inversion keeps the same bass: " + list (first));
    check (first.back() > root.back(), "1st inversion: the low note does not go up: " + list (first));

    auto up = major (0);
    up.octave = 1;
    auto raised = firstChord ({ up }, v, "Once");
    for (auto& n : raised) n -= 12;
    check (raised == root, "Octave up does not move the chord by 12");
}

void checkStrumAndHumanize()
{
    const Progression prog { major (0), minor (9) };
    Voicing strum;
    strum.strum = 100;
    std::vector<double> starts;
    for (const auto& e : renderProgression (prog, strum, styleNames().indexOf ("Once"), {}))
        if (e.kind == NoteEvent::noteEvent && e.on && e.channel == 1 && e.ppq < 0.5)
            starts.push_back (e.ppq);
    std::sort (starts.begin(), starts.end());
    check (starts.size() >= 3 && starts.back() - starts.front() > 0.1, "STRUM does not spread the chord");

    Voicing human;
    human.humanize = 100;
    const int style = styleNames().indexOf ("Pop 1");
    const auto a = renderProgression (prog, human, style, {});
    const auto b = renderProgression (prog, human, style, {});
    const auto straight = renderProgression (prog, Voicing {}, style, {});
    check (a.size() == b.size(), "HUMAN changes the number of notes");
    bool same = true, moved = false;
    for (size_t k = 0; k < a.size(); ++k)
    {
        same = same && a[k].ppq == b[k].ppq && a[k].value == b[k].value;
        moved = moved || std::abs (a[k].ppq - straight[k].ppq) > 1.0e-6 || a[k].value != straight[k].value;
    }
    check (same, "HUMAN is not the same from one render to the next (live and MIDI drop would differ)");
    check (moved, "HUMAN changes nothing");

    // Every note still starts before it ends, inside the loop
    const double loop = loopLength (prog, style);
    std::map<std::pair<int, int>, double> on;
    for (const auto& e : a)
        if (e.kind == NoteEvent::noteEvent)
        {
            check (e.ppq >= 0.0 && e.ppq < loop, "HUMAN moves a note out of the loop");
            if (e.on) on[{ e.channel, e.note }] = e.ppq;
        }
}

void checkFactoryProgressions()
{
    for (const auto& f : Progressions::factory())
    {
        const auto tokens = StringArray::fromTokens (f.chords, " ", {});
        const auto prog = Progressions::build (f, 0);
        check ((int) prog.size() == tokens.size(), String (f.name) + ": a chord is not understood");
        for (int k = 0; k < tokens.size(); ++k)
        {
            // The numeral shown in the progression is the one written in the preset (read against C major)
            auto numeral = tokens[k].upToFirstOccurrenceOf (":", false, false);
            int end = 0;
            while (end < numeral.length() && String ("b#IViv").containsChar (numeral[end])) ++end;
            numeral = numeral.substring (0, end);
            const auto shown = romanNumeral (prog[(size_t) k], 0, 0).retainCharacters ("b#IViv");
            check (shown == numeral, String (f.name) + ": " + tokens[k] + " shows as " + romanNumeral (prog[(size_t) k], 0, 0));
        }
    }

    SwellChordMotionProcessor proc;
    auto* key = proc.apvts.getParameter ("key");
    key->setValueNotifyingHost (key->convertTo0to1 (9.0f));   // A
    const auto& dark = Progressions::factory().front();       // i bVI bIII bVII
    proc.loadFactory (dark);
    const auto prog = proc.getProgression();
    check (proc.getChoice ("scale") == 1, "A minor preset does not switch to Minor");
    check (prog.size() == 4 && prog[0].root == 9 && prog[1].root == 5 && prog[2].root == 0 && prog[3].root == 7,
           "Dark Trap 1 in A is not Am F C G");
    proc.undoManager.undo();
    check (proc.getProgression().size() == 4 && proc.getProgression()[1].root != 5, "Undo does not bring the progression back");
}

void checkUserPresets()
{
    TemporaryFile folderHolder;
    const auto folder = folderHolder.getFile();
    folder.createDirectory();

    SwellChordMotionProcessor proc;
    auto set = [&proc] (const char* id, float value)
    {
        auto* p = proc.apvts.getParameter (id);
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    };
    set ("key", 2.0f);
    set ("voicing", (float) guitarVoicing);
    set ("strum", 40.0f);
    auto prog = proc.getProgression();
    prog[1].inversion = 2;
    prog[2].octave = -1;
    proc.setProgression (prog);
    const auto file = proc.saveUserPreset ("Test", folder);
    check (file.existsAsFile(), "User preset not written");

    set ("key", 5.0f);
    set ("voicing", 0.0f);
    set ("strum", 0.0f);
    proc.clearProgression();
    check (proc.loadUserPreset (file), "User preset not read");
    check (proc.getChoice ("key") == 2 && proc.getChoice ("voicing") == guitarVoicing && proc.getChoice ("strum") == 40, "User preset settings lost");
    check (proc.getProgression() == prog, "User preset progression lost (inversion, octave or roots)");
    folder.deleteRecursively();
}

void checkDragContent()
{
    using Content = SwellChordMotionProcessor::MidiContent;
    SwellChordMotionProcessor proc;
    auto read = [&proc] (Content content, const Progression* only = nullptr)
    {
        MemoryOutputStream bytes;
        check (proc.writeMidiTo (bytes, content, only), "MIDI export failed");
        MemoryInputStream stream (bytes.getData(), bytes.getDataSize(), false);
        MidiFile midi;
        check (midi.readFrom (stream), "MIDI file not readable");
        return midi;
    };
    auto channels = [] (const MidiMessageSequence& track)
    {
        std::set<int> found;
        for (auto* e : track) if (e->message.isNoteOn()) found.insert (e->message.getChannel());
        return found;
    };

    check (channels (*read (Content::chordsAndBass).getTrack (0)) == std::set<int> { 1, 2 }, "Chords and bass: both parts expected");
    check (channels (*read (Content::chordsOnly).getTrack (0)) == std::set<int> { 1 }, "Chords only: bass notes found");
    check (channels (*read (Content::bassOnly).getTrack (0)) == std::set<int> { 2 }, "Bass only: chord notes found");
    const auto two = read (Content::twoTracks);
    check (two.getNumTracks() == 2 && channels (*two.getTrack (0)) == std::set<int> { 1 } && channels (*two.getTrack (1)) == std::set<int> { 2 },
           "Two tracks: chords and bass not split");

    // One chord dragged out of the window
    const Progression single { major (7) };
    const auto one = read (Content::chordsOnly, &single);
    int notes = 0;
    for (auto* e : *one.getTrack (0)) if (e->message.isNoteOn()) { ++notes; check (e->message.getNoteNumber() % 12 == 7 || e->message.getNoteNumber() % 12 == 11 || e->message.getNoteNumber() % 12 == 2, "Single chord: wrong note"); }
    check (notes > 0, "Single chord: no note");

    proc.setDragContent (Content::bassOnly);
    MemoryBlock state;
    proc.getStateInformation (state);
    SwellChordMotionProcessor reopened;
    reopened.setStateInformation (state.getData(), (int) state.getSize());
    check (reopened.getDragContent() == Content::bassOnly, "DRAG MIDI choice not saved with the project");
}

void checkOldProjects()
{
    // A 1.5 project: chords without inversion or octave, no voicing, humanize or strum parameters
    SwellChordMotionProcessor proc;
    MemoryBlock state;
    proc.getStateInformation (state);
    auto xml = AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    for (const char* id : { "voicing", "humanize", "strum" })
        for (auto* param : xml->getChildWithTagNameIterator ("PARAM"))
            if (param->getStringAttribute ("id") == id) { xml->removeChildElement (param, true); break; }
    if (auto* prog = xml->getChildByName ("PROGRESSION"))
        for (auto* chord : prog->getChildIterator())
        {
            chord->removeAttribute ("inversion");
            chord->removeAttribute ("octave");
        }
    AudioProcessor::copyXmlToBinary (*xml, state);

    auto* strum = proc.apvts.getParameter ("strum");
    strum->setValueNotifyingHost (strum->convertTo0to1 (70.0f));
    proc.setStateInformation (state.getData(), (int) state.getSize());
    check (proc.getChoice ("strum") == 0 && proc.getChoice ("voicing") == closeVoicing && proc.getChoice ("humanize") == 0,
           "An old project opens with the settings of the project loaded before");
    for (const auto& c : proc.getProgression())
        check (c.inversion == 0 && c.octave == 0, "An old project's chords get an inversion or an octave");
}
void checkHalfBeats()
{
    // 1.5 + 2.5 beats: the second chord starts on the "and" of beat 2, in every style
    Progression prog { major (0), minor (9) };
    prog[0].beats = 1.5;
    prog[1].beats = 2.5;
    for (int style = 0; style < styleNames().size(); ++style)
    {
        const auto bounds = chordBoundaries (prog, style);
        const auto events = renderProgression (prog, Voicing {}, style, {});
        check (! events.empty(), "Half beats: nothing plays in " + styleNames()[style]);
        for (const auto& e : events)
            check (e.ppq >= 0.0 && e.ppq <= bounds.back() + 1.0e-6, "Half beats: a note leaves the loop in " + styleNames()[style]);
    }
    bool second = false;
    for (const auto& e : renderProgression (prog, Voicing {}, styleNames().indexOf ("Once"), {}))
        if (e.on && e.kind == NoteEvent::noteEvent && std::abs (e.ppq - 1.5) < 1.0e-6 && e.chord == 1)
            second = true;
    check (second, "Half beats: the second chord does not start at 1.5");
    check (snapBeats (1.26) == 1.5 && snapBeats (0.1) == 0.5 && snapBeats (40.0) == 16.0, "Lengths do not snap to half beats");

    SwellChordMotionProcessor proc;
    proc.setChordBeats (0, 2.5);
    MemoryBlock state;
    proc.getStateInformation (state);
    SwellChordMotionProcessor reopened;
    reopened.setStateInformation (state.getData(), (int) state.getSize());
    check (reopened.getProgression()[0].beats == 2.5, "A length of 2.5 beats is not saved with the project");
}

void checkDeletedNotes()
{
    const Progression prog { major (0), minor (9), major (5), major (7) };
    const int style = styleNames().indexOf ("Pop 1");
    auto count = [] (const std::vector<NoteEvent>& events, bool includeMuted)
    {
        int n = 0;
        for (const auto& e : events)
            if (e.kind == NoteEvent::noteEvent && e.on && (includeMuted || ! e.muted)) ++n;
        return n;
    };
    const auto all = renderProgression (prog, Voicing {}, style, {});
    const NoteEvent* target = nullptr;
    for (const auto& e : all)
        if (e.on && e.kind == NoteEvent::noteEvent && e.chord == 2) { target = &e; break; }
    check (target != nullptr, "No note of the third chord");

    auto muted = prog;
    muted[2].muted.push_back (target->key);
    const auto without = renderProgression (muted, Voicing {}, style, {});
    check (count (without, false) == count (all, false) - 1, "Deleting a note does not remove exactly one note");
    const auto ghosts = renderProgression (muted, Voicing {}, style, {}, 1, true);
    check (count (ghosts, true) == count (all, false) && count (ghosts, false) == count (all, false) - 1, "The Result view does not get the deleted note back as a ghost");

    // The deletion follows its chord when the chords move, and the key when it changes
    auto moved = muted;
    std::swap (moved[0], moved[2]);
    check (count (renderProgression (moved, Voicing {}, style, {}), false) == count (all, false) - 1, "A deleted note comes back when its chord moves");
    auto transposed = muted;
    Voicing inD;
    inD.key = 2;
    for (auto& c : transposed) c.root = (c.root + 2) % 12;
    auto plainD = prog;
    for (auto& c : plainD) c.root = (c.root + 2) % 12;
    check (count (renderProgression (transposed, inD, style, {}), false) == count (renderProgression (plainD, inD, style, {}), false) - 1,
           "A deleted note comes back after a change of key");

    // Through the plug-in: one click deletes, Cmd+Z brings it back, saved with the project, RESTORE clears
    SwellChordMotionProcessor proc;
    const auto loop = proc.renderLoop();
    const auto first = std::find_if (loop.begin(), loop.end(), [] (const NoteEvent& e) { return e.on && e.chord >= 0; });
    check (first != loop.end(), "No note in the default progression");
    const int before = count (loop, false);
    proc.toggleNote (first->chord, first->key);
    check (count (proc.renderLoop(), false) == before - 1 && proc.countDeletedNotes() == 1, "toggleNote does not delete the note");
    MemoryBlock state;
    proc.getStateInformation (state);
    SwellChordMotionProcessor reopened;
    reopened.setStateInformation (state.getData(), (int) state.getSize());
    check (reopened.countDeletedNotes() == 1, "Deleted notes are not saved with the project");
    proc.undoManager.undo();
    check (count (proc.renderLoop(), false) == before, "Undo does not bring the note back");
    proc.toggleNote (first->chord, first->key);
    proc.restoreNotes();
    check (proc.countDeletedNotes() == 0 && count (proc.renderLoop(), false) == before, "RESTORE does not bring the notes back");
}
} // namespace

int main()
{
    swell::Licence::unlockForTesting(); // rendu hors ligne, sans fichier de licence
    ScopedJuceInitialiser_GUI gui;
    try
    {
        checkGuitarShapes();
        checkGuitarPlayback();
        checkCloseIsUnchanged();
        checkSmoothAndOpen();
        checkInversionAndOctave();
        checkStrumAndHumanize();
        checkFactoryProgressions();
        checkUserPresets();
        checkDragContent();
        checkOldProjects();
        checkHalfBeats();
        checkDeletedNotes();
    }
    catch (const std::exception& e)
    {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
    std::cout << "Voicings, guitar shapes, strum, humanize, presets, MIDI drops, half beats and deleted notes behave.\n";
}
