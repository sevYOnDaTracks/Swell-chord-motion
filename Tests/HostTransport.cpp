// Regression tests for the DAW transport and the MIDI out: Follow DAW, no hanging notes when the audio
// restarts, and the chord shown while playing.
#include "PluginProcessor.h"
#include <iostream>
#include <set>
#include <stdexcept>

using namespace juce;
using namespace ChordEngine;

namespace
{
void check (bool ok, const String& message)
{
    if (! ok) throw std::runtime_error (message.toStdString());
}

void choose (SwellChordMotionProcessor& proc, const char* id, float value)
{
    auto* param = proc.apvts.getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

struct FakeHost : public AudioPlayHead
{
    PositionInfo info;
    Optional<PositionInfo> getPosition() const override { return info; }
};

constexpr double sampleRate = 48000.0;
constexpr int blockSize = 512;

// Runs one block at the host position, then moves the host forward. Keeps track of the sounding notes.
struct Session
{
    SwellChordMotionProcessor proc;
    FakeHost host;
    double ppq = 0.0;
    std::set<std::pair<int, int>> sounding;   // channel, note
    int noteOns = 0, noteOffs = 0;

    Session()
    {
        proc.setPlayHead (&host);
        host.info.setBpm (120.0);
        choose (proc, "style", (float) styleNames().indexOf ("Pop 1"));
        proc.prepareToPlay (sampleRate, blockSize);
    }

    void block (bool hostPlaying)
    {
        host.info.setIsPlaying (hostPlaying);
        host.info.setPpqPosition (ppq);
        AudioBuffer<float> audio (2, blockSize);
        MidiBuffer midi;
        proc.processBlock (audio, midi);
        noteOns = noteOffs = 0;
        for (const auto event : midi)
        {
            const auto m = event.getMessage();
            if (m.isNoteOn())       { ++noteOns;  sounding.insert ({ m.getChannel(), m.getNoteNumber() }); }
            else if (m.isNoteOff()) { ++noteOffs; sounding.erase ({ m.getChannel(), m.getNoteNumber() }); }
        }
        if (hostPlaying)
            ppq += blockSize * 120.0 / 60.0 / sampleRate;
    }

    void play (bool hostPlaying, int blocks)
    {
        int ons = 0;
        for (int i = 0; i < blocks; ++i) { block (hostPlaying); ons += noteOns; }
        noteOns = ons;
    }
};

void checkFollowDaw()
{
    Session s;
    s.play (true, 200);
    check (s.noteOns > 0, "Follow DAW on: the progression is silent while the DAW plays");

    choose (s.proc, "followHost", 0.0f);
    s.block (true);
    check (s.sounding.empty(), "Follow DAW off: notes keep sounding");
    s.play (true, 200);
    check (s.noteOns == 0, "Follow DAW off: the progression still plays with the DAW");

    choose (s.proc, "play", 1.0f);
    s.play (true, 200);
    check (s.noteOns > 0, "Follow DAW off: PLAY is silent while the DAW plays");
    choose (s.proc, "play", 0.0f);
    s.block (true);
    check (s.sounding.empty(), "Follow DAW off: notes keep sounding after STOP");

    choose (s.proc, "followHost", 1.0f);
    s.play (true, 200);
    check (s.noteOns > 0, "Follow DAW back on: the progression stays silent");
}

void checkOldProjectsFollowDaw()
{
    // A project saved before 1.5.1 has no Follow DAW: it must open with it on, whatever was loaded before
    SwellChordMotionProcessor proc;
    MemoryBlock oldProject;
    proc.getStateInformation (oldProject);
    auto xml = AudioProcessor::getXmlFromBinary (oldProject.getData(), (int) oldProject.getSize());
    check (xml != nullptr, "Project state is not XML");
    for (auto* param : xml->getChildWithTagNameIterator ("PARAM"))
        if (param->getStringAttribute ("id") == "followHost") { xml->removeChildElement (param, true); break; }
    AudioProcessor::copyXmlToBinary (*xml, oldProject);

    choose (proc, "followHost", 0.0f);
    proc.setStateInformation (oldProject.getData(), (int) oldProject.getSize());
    check (proc.getChoice ("followHost") == 1, "An old project opens with Follow DAW off");
}

void checkAudioRestart()
{
    // The host restarts the audio (new buffer size or sample rate) in the middle of a chord
    Session s;
    for (int i = 0; i < 400 && s.sounding.empty(); ++i)
        s.block (true);
    check (! s.sounding.empty(), "No chord sounding before the restart");
    s.proc.prepareToPlay (sampleRate, blockSize);
    s.block (false);
    check (s.sounding.empty(), "Notes hang in the MIDI out after an audio restart: " + String ((int) s.sounding.size()));
}

void checkCurrentChord()
{
    // The cached lookup gives the same chord as chordAtTime(), loop after loop
    Progression prog { { 0, { 0, 4, 7 }, 4, {} }, { 9, { 0, 3, 7 }, 2, "m" }, { 5, { 0, 4, 7 }, 3, {} }, { 7, { 0, 4, 7 }, 7, {} } };
    const Voicing voicing { 0, 0, referenceRangeShift, referenceRangeShift };
    std::vector<NoteEvent> events;
    for (const char* style : { "Pop 1", "Waltz", "Flamenco 1" })
    {
        const int index = styleNames().indexOf (style);
        StyleRenderer renderer;
        renderer.collect (0.0, 1.0, prog, voicing, index, {}, events);
        for (double t = 0.0; t < 80.0; t += 0.0625)
            check (renderer.chordAt (t) == chordAtTime (prog, index, t),
                   String (style) + ": wrong chord at " + String (t));
    }
    StyleRenderer empty;
    empty.collect (0.0, 1.0, {}, voicing, 0, {}, events);
    check (empty.chordAt (3.0) == -1, "An empty progression shows a chord");
}
} // namespace

int main()
{
    swell::Licence::unlockForTesting(); // rendu hors ligne, sans fichier de licence
    ScopedJuceInitialiser_GUI gui;
    try
    {
        checkFollowDaw();
        checkOldProjectsFollowDaw();
        checkAudioRestart();
        checkCurrentChord();
    }
    catch (const std::exception& e)
    {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
    std::cout << "Follow DAW, audio restarts and the current chord behave.\n";
}
