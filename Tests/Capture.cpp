// Regression tests for 1.7.0 CAPTURE: the Basic Pitch model in C++ on a known synthetic audio, the
// selection and the quantization, the clean-up, key and chords, the MIDI file dropped in the DAW, the file
// name tempo, and the whole path through the processor (WAV file -> notes -> MIDI, deletion, saved project).
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Capture/OnnxLite.h"
#include "BinaryData.h"
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace juce;
using namespace swell::capture;

namespace
{
void check (bool ok, const String& message)
{
    if (! ok) throw std::runtime_error (message.toStdString());
}

String describe (const std::vector<CapturedNote>& notes)
{
    StringArray s;
    for (const auto& n : notes)
        s.add (String (n.pitch) + "@" + String (n.start, 3) + "-" + String (n.end, 3) + (n.muted ? "x" : ""));
    return s.joinIntoString (" ");
}

// A plucked tone: 6 soft harmonics, quick attack, exponential decay (close to a mellow guitar or piano).
// Brighter tones (strong 2nd harmonic) also give octave ghosts, a known limit of Basic Pitch.
void addTone (std::vector<float>& audio, double rate, int pitch, double start, double length, float gain = 0.25f)
{
    const double f0 = 440.0 * std::pow (2.0, (pitch - 69) / 12.0);
    const auto from = (size_t) (start * rate), count = (size_t) (length * rate);
    if (audio.size() < from + count) audio.resize (from + count, 0.0f);
    for (size_t i = 0; i < count; ++i)
    {
        const double t = (double) i / rate;
        const double env = jmin (1.0, t / 0.005) * std::exp (-t * 1.0) * jmin (1.0, (length - t) / 0.02);
        double v = 0.0;
        for (int h = 1; h <= 6; ++h)
            v += std::sin (2.0 * MathConstants<double>::pi * f0 * h * t) / std::pow ((double) h, 2.5);
        audio[from + i] += (float) (gain * env * v);
    }
}

// 120 BPM (0.5 s a beat): C4 E4 G4 C5 one beat each, then a G major chord (G3 B3 D4) for a bar
std::vector<float> synthetic (double rate)
{
    std::vector<float> audio;
    const int melody[] { 60, 64, 67, 72 };
    for (int i = 0; i < 4; ++i) addTone (audio, rate, melody[i], i * 0.5, 0.5);
    for (int p : { 55, 59, 62 }) addTone (audio, rate, p, 2.0, 2.0, 0.18f);
    audio.resize ((size_t) (4.5 * rate), 0.0f);
    return audio;
}

std::vector<CapturedNote> expectedNotes()
{
    return { { 0, 1, 60 }, { 1, 2, 64 }, { 2, 3, 67 }, { 3, 4, 72 }, { 4, 8, 55 }, { 4, 8, 59 }, { 4, 8, 62 } };
}

// Same pitches at the same starts; ends within a beat (decaying notes fade out early), and nothing else
// (the harmonic ghosts Basic Pitch adds above the notes are removed, as the engine does at Normal)
void checkAgainstExpected (const std::vector<CapturedNote>& found, const String& what)
{
    std::vector<CapturedNote> got;
    for (const auto& n : found) if (! n.muted) got.push_back (n);
    const auto want = expectedNotes();
    std::vector<bool> used (got.size(), false);
    for (const auto& w : want)
    {
        bool ok = false;
        for (size_t i = 0; i < got.size() && ! ok; ++i)
        {
            const auto& n = got[i];
            if (! used[i] && n.pitch == w.pitch && std::abs (n.start - w.start) < 1.0e-6 && n.end > n.start
                && n.end <= w.end + 1.0e-6 && n.end >= w.end - 1.0)
                ok = used[i] = true;
        }
        check (ok, what + ": note " + String (w.pitch) + " at beat " + String (w.start) + " missing in " + describe (got));
    }
    std::vector<CapturedNote> extra;
    for (size_t i = 0; i < got.size(); ++i)
        if (! used[i]) extra.push_back (got[i]);
    check (extra.empty(), what + ": unexpected notes " + describe (extra) + " in " + describe (got));
}

//==============================================================================
void checkModelLoads()
{
    OnnxLite model (BinaryData::nmp_onnx, (size_t) BinaryData::nmp_onnxSize);
    auto input = Tensor::floats ({ 1, BasicPitch::windowSamples, 1 });
    const auto out = model.run (input);
    check (out.size() == 3, "model outputs");
    for (const auto& t : out)
        check (t.shape.size() == 3 && t.shape[0] == 1 && t.shape[1] == BasicPitch::framesPerWindow
                   && (t.shape[2] == 88 || t.shape[2] == 264), "output shape");
}

void checkTranscription()
{
    // Played at 44.1 kHz (resampled to 22050 Hz inside), selection = 2 bars from 0 at 120 BPM, grid 1/16
    const double rate = 44100.0;
    const auto audio = synthetic (rate);
    const auto resampled = resample (audio.data(), audio.size(), rate, BasicPitch::sampleRate);
    check (std::abs ((double) resampled.size() - (double) audio.size() / 2.0) <= 1.0, "resampled length");

    const BasicPitch bp (BinaryData::nmp_onnx, (size_t) BinaryData::nmp_onnxSize);
    const auto t0 = Time::getMillisecondCounterHiRes();
    const auto act = bp.predict (resampled, 2);
    std::cout << "Transcribed 4.5 s in " << (int) (Time::getMillisecondCounterHiRes() - t0) << " ms" << std::endl;
    check (act.frames > 300, "frames: " + String (act.frames));

    auto detected = BasicPitch::notes (act);
    removeHarmonicGhosts (detected);   // as the engine does at Normal
    auto notes = selectNotes (detected, 0.0, 4.0, 120.0);
    quantize (notes, gridBeats (defaultGrid), 8.0);
    checkAgainstExpected (notes, "1/16");

    // 48 kHz in: same notes
    const auto audio48 = synthetic (48000.0);
    auto detected48 = BasicPitch::notes (bp.predict (resample (audio48.data(), audio48.size(), 48000.0, BasicPitch::sampleRate)));
    removeHarmonicGhosts (detected48);
    auto notes48 = selectNotes (detected48, 0.0, 4.0, 120.0);
    quantize (notes48, 0.25, 8.0);
    checkAgainstExpected (notes48, "48 kHz");

    // A selection that starts at beat 2 (1 s): the chord lands on beat 2 of the selection, the first notes are out
    auto later = selectNotes (detected, 1.0, 3.0, 120.0);
    quantize (later, 0.25, 4.0);
    check (std::none_of (later.begin(), later.end(), [] (const CapturedNote& n) { return n.pitch == 60 && n.start < 1.0; }),
           "selection from 1 s: C4 of beat 1 must be out: " + describe (later));
    check (std::count_if (later.begin(), later.end(), [] (const CapturedNote& n) { return std::abs (n.start - 2.0) < 1.0e-6 && (n.pitch == 55 || n.pitch == 59 || n.pitch == 62); }) == 3,
           "selection from 1 s: the chord at beat 2: " + describe (later));
    check (std::all_of (later.begin(), later.end(), [] (const CapturedNote& n) { return n.end <= 4.0 + 1.0e-9; }), "notes cut at the end of the selection");

    // Without quantization: starts close to the beats, not on them exactly
    auto raw = selectNotes (detected, 0.0, 4.0, 120.0);
    quantize (raw, 0.0, 8.0, 1.0 / 16.0);
    for (const auto& want : expectedNotes())
        check (std::any_of (raw.begin(), raw.end(), [&] (const CapturedNote& n) { return n.pitch == want.pitch && std::abs (n.start - want.start) < 0.1; }),
               "grid OFF: " + String (want.pitch) + " near beat " + String (want.start) + ": " + describe (raw));

    // Fewer notes keeps the clear ones
    auto fewer = selectNotes (BasicPitch::notes (act, NoteSettings::forSensitivity (0)), 0.0, 4.0, 120.0);
    quantize (fewer, 0.25, 8.0);
    check (fewer.size() >= 4 && fewer.size() <= 7, "fewer notes: " + describe (fewer));

    // Silence gives no notes
    std::vector<float> silence ((size_t) BasicPitch::sampleRate * 3, 0.0f);
    check (BasicPitch::notes (bp.predict (silence)).empty(), "notes found in silence");
}

// An 808-like sub: a sine with a little 2nd and 3rd harmonic (as a saturated 808), slow decay
void addSub (std::vector<float>& audio, double rate, int pitch, double start, double length, float gain = 0.5f)
{
    const double f0 = 440.0 * std::pow (2.0, (pitch - 69) / 12.0);
    const auto from = (size_t) (start * rate), count = (size_t) (length * rate);
    if (audio.size() < from + count) audio.resize (from + count, 0.0f);
    for (size_t i = 0; i < count; ++i)
    {
        const double t = (double) i / rate, w = 2.0 * MathConstants<double>::pi * f0 * t;
        const double env = jmin (1.0, t / 0.01) * std::exp (-t * 0.6) * jmin (1.0, (length - t) / 0.03);
        audio[from + i] += (float) (gain * env * (std::sin (w) + 0.8 * std::sin (2.0 * w) + 0.5 * std::sin (3.0 * w)));
    }
}

// The clean-up for real files: leftovers of a separated stem, bass mode, kinds of sources
void checkSourceKinds()
{
    const BasicPitch bp (BinaryData::nmp_onnx, (size_t) BinaryData::nmp_onnxSize);
    const double rate = BasicPitch::sampleRate;

    // A played phrase, then 3 s of the same tones 50 dB down (what a piano stem keeps of other instruments):
    // Basic Pitch hears the leftovers as notes, the plug-in drops them
    std::vector<float> stem;
    const int phrase[] { 60, 64, 67, 72 };
    for (int i = 0; i < 4; ++i) addTone (stem, rate, phrase[i], i * 0.5, 0.5);
    for (int i = 0; i < 4; ++i) addTone (stem, rate, phrase[3 - i] + 2, 2.5 + i * 0.7, 0.7, 0.25f * 0.0032f);
    stem.resize ((size_t) (6.0 * rate), 0.0f);
    const auto act = bp.predict (stem);
    const auto raw = BasicPitch::notes (act);
    check (std::count_if (raw.begin(), raw.end(), [] (const DetectedNote& n) { return n.start > 2.3; }) >= 2,
           "the test needs Basic Pitch to hear the leftovers: " + String ((int) raw.size()) + " notes");
    for (int sensitivity = 0; sensitivity <= 2; ++sensitivity)
    {
        const auto kept = findNotes (act, stem, sensitivity, SourceKind::automatic);
        check (std::none_of (kept.begin(), kept.end(), [] (const DetectedNote& n) { return n.start > 2.3; }),
               "leftovers kept at sensitivity " + String (sensitivity));
        for (int p : phrase)
            check (std::any_of (kept.begin(), kept.end(), [p] (const DetectedNote& n) { return n.pitch == p && n.start < 2.0; }),
                   "played note " + String (p) + " lost at sensitivity " + String (sensitivity));
    }

    // Bass: an 808 on G#0 (26 Hz, under Basic Pitch's A0) then C#1, with a quiet fifth on top of the C#1
    std::vector<float> bass;
    addSub (bass, rate, 20, 0.0, 1.5);
    addSub (bass, rate, 25, 1.6, 1.4);
    addSub (bass, rate, 32, 1.8, 1.0, 0.08f);
    bass.resize ((size_t) (3.5 * rate), 0.0f);
    const auto bassAct = bp.predict (bass);
    const auto line = findNotes (bassAct, bass, 1, SourceKind::bass);
    String got;
    for (const auto& n : line) got << n.pitch << "@" << String (n.start, 2) << "-" << String (n.end, 2) << " ";
    check (! line.empty() && line.front().pitch == 20 && line.front().start < 0.1, "bass: G#0 first: " + got);
    // (the soft attack of this synthetic sub is heard about 0.2 s late by the model itself)
    check (std::any_of (line.begin(), line.end(), [] (const DetectedNote& n) { return n.pitch == 25 && n.start > 1.5 && n.start < 1.9; }),
           "bass: C#1 from 1.6 s: " + got);
    check (std::none_of (line.begin(), line.end(), [] (const DetectedNote& n) { return n.pitch == 32 || n.pitch == 39; }),
           "bass: the octave and the twelfth of the G#0, the quiet fifth over the C#1: gone: " + got);
    for (size_t i = 1; i < line.size(); ++i)
        check (line[i].start >= line[i - 1].end - 1.0e-9, "bass: one note at a time: " + got);
    check (std::all_of (line.begin(), line.end(), [] (const DetectedNote& n) { return n.pitch <= 60; }), "bass: range: " + got);
    const auto autoBass = findNotes (bassAct, bass, 1, SourceKind::automatic);
    check (std::all_of (autoBass.begin(), autoBass.end(), [] (const DetectedNote& n) { return n.pitch >= 21; }),
           "auto stays inside Basic Pitch's range");

    // Ranges of the kinds
    check (profileFor (SourceKind::guitar).minPitch == 40 && profileFor (SourceKind::melody).oneAtATime
               && ! profileFor (SourceKind::piano).oneAtATime && profileFor (SourceKind::bass).maxPitch == 60, "kind profiles");

    // A note level: a sine at -20 dBFS reads about -20 dB
    std::vector<float> sine ((size_t) rate);
    for (size_t i = 0; i < sine.size(); ++i) sine[i] = 0.1f * (float) std::sin (2.0 * MathConstants<double>::pi * 440.0 * (double) i / rate);
    const float level = noteLevel (sine, rate, { 0.1, 0.9, 69, 0.5f });
    check (std::abs (level + 20.0f) < 0.5f, "note level of a -20 dB sine: " + String (level));
    check (noteLevel (sine, rate, { 0.1, 0.9, 57, 0.5f }) < level - 30.0f, "an octave away reads far lower");
}

void checkHarmonicGhosts()
{
    std::vector<DetectedNote> notes { { 0.0, 1.0, 60, 0.8f }, { 0.01, 0.9, 72, 0.4f },   // quiet octave: removed
                                      { 0.0, 1.0, 79, 0.3f },                             // quiet twelfth: removed
                                      { 2.0, 3.0, 48, 0.7f }, { 2.0, 3.0, 60, 0.7f },     // octave played as loud: kept
                                      { 4.0, 5.0, 50, 0.8f }, { 4.5, 5.0, 62, 0.5f },     // starts later, not much quieter: kept
                                      { 8.0, 9.0, 50, 0.8f }, { 8.5, 9.0, 62, 0.3f },     // starts later, much quieter: removed
                                      { 6.0, 6.5, 52, 0.8f }, { 6.0, 7.5, 64, 0.3f } };   // outlasts the low note: kept
    removeHarmonicGhosts (notes);
    String got;
    for (const auto& n : notes) got << n.pitch << " ";
    check (got == "60 48 60 50 62 50 52 64 ", "harmonic ghosts: " + got);
}

void checkQuantizeRules()
{
    std::vector<CapturedNote> notes { { 0.13, 0.36, 60, 90 }, { 0.9, 0.95, 62, 90 }, { 3.9, 4.6, 64, 90 }, { 1.37, 1.38, 65, 90 } };
    auto q = notes;
    quantize (q, 0.25, 4.0);
    // 0.13 -> 0.25, end 0.36 -> 0.25 => one step: 0.25-0.5; 0.9-0.95 -> 1.0-1.0 => 1.0-1.25; 3.9 -> 4.0 = the end => out;
    // 1.37-1.38 -> 1.25-1.5
    check (describe (q) == "60@0.250-0.500 62@1.000-1.250 65@1.250-1.500", "1/16 grid: " + describe (q));

    auto eighth = notes;
    quantize (eighth, 0.5, 4.0);
    check (describe (eighth) == "60@0.000-0.500 62@1.000-1.500 65@1.500-2.000", "1/8 grid: " + describe (eighth));

    auto triplets = std::vector<CapturedNote> { { 0.30, 0.70, 60, 90 } };
    quantize (triplets, 1.0 / 3.0, 4.0);
    check (std::abs (triplets[0].start - 1.0 / 3.0) < 1.0e-9 && std::abs (triplets[0].end - 2.0 / 3.0) < 1.0e-9, "1/8T grid: " + describe (triplets));

    auto off = notes;
    quantize (off, 0.0, 4.0, 1.0 / 16.0);
    check (describe (off) == "60@0.130-0.360 64@3.900-4.000", "grid OFF: " + describe (off));   // short notes go, the last one is cut

    // Clean-up: a pitch twice at the same time -> one note, the louder; overlapping -> the first stops
    std::vector<CapturedNote> twice { { 0.0, 1.0, 60, 70 }, { 0.02, 0.6, 60, 110 }, { 0.5, 2.0, 62, 80 }, { 1.0, 3.0, 62, 80 } };
    quantize (twice, 0.25, 4.0);
    check (describe (twice) == "60@0.000-1.000 62@0.500-1.000 62@1.000-3.000", "clean-up: " + describe (twice));
    check (twice[0].velocity == 110, "clean-up keeps the louder velocity");

    // Velocities: louder amplitude, higher velocity, inside 1-127
    check (velocityFor (0.1f) < velocityFor (0.5f) && velocityFor (0.5f) < velocityFor (0.9f), "velocity order");
    check (velocityFor (0.0f) >= 1 && velocityFor (1.0f) <= 127, "velocity range");
}

void checkChords()
{
    // C | Am | F | G as block chords with the root in the bass, a bar each
    std::vector<CapturedNote> notes;
    const std::vector<std::vector<int>> chords { { 48, 64, 67, 72 }, { 45, 60, 64, 69 }, { 41, 60, 65, 69 }, { 43, 59, 62, 67 } };
    for (size_t bar = 0; bar < chords.size(); ++bar)
        for (int p : chords[bar])
            notes.push_back ({ (double) bar * 4.0, (double) bar * 4.0 + 3.75, p, 90 });
    const auto key = detectKey (notes, 16.0);
    check (key.tonic == 0 && ! key.minor, "key of C Am F G: " + String (key.tonic) + (key.minor ? "m" : ""));
    const auto prog = detectChords (notes, 16.0, key);
    StringArray names;
    for (const auto& c : prog) names.add (ChordEngine::chordName (c, 0, 0) + "/" + String (c.beats));
    check (names.joinIntoString (" ") == "C/4 Am/4 F/4 G/4", "chords: " + names.joinIntoString (" "));

    // A minor riff (arpeggios): A minor key, chords Am then Dm
    std::vector<CapturedNote> riff;
    for (int i = 0; i < 8; ++i) riff.push_back ({ i * 0.5, i * 0.5 + 0.5, std::array<int, 4> { 45, 57, 60, 64 }[(size_t) (i % 4)], 90 });
    for (int i = 0; i < 8; ++i) riff.push_back ({ 4.0 + i * 0.5, 4.5 + i * 0.5, std::array<int, 4> { 50, 57, 62, 65 }[(size_t) (i % 4)], 90 });
    const auto riffKey = detectKey (riff, 8.0);
    const auto riffProg = detectChords (riff, 8.0, riffKey);
    StringArray riffNames;
    for (const auto& c : riffProg) riffNames.add (ChordEngine::chordName (c, 9, 1));
    check (riffKey.tonic == 9 && riffKey.minor, "key of the Am riff: " + String (riffKey.tonic) + (riffKey.minor ? "m" : ""));
    check (riffNames.joinIntoString (" ") == "Am Dm", "riff chords: " + riffNames.joinIntoString (" "));

    // Deleted notes do not count
    auto muted = notes;
    for (auto& n : muted) if (n.start >= 12.0) n.muted = true;
    const auto shorter = detectChords (muted, 16.0, key);
    check (shorter.size() == 3 && shorter.back().beats == 8.0, "deleted notes: the last chord holds over the silent bar");
}

void checkMidiFile()
{
    std::vector<CapturedNote> notes { { 0.0, 1.0, 60, 100 }, { 1.0, 1.5, 64, 80, true }, { 2.0, 4.0, 67, 64 } };
    MemoryOutputStream out;
    check (writeMidi (out, notes, 92.0, 8.0), "writeMidi");
    MemoryInputStream in (out.getData(), out.getDataSize(), false);
    MidiFile file;
    check (file.readFrom (in), "MIDI file reads back");
    check (file.getNumTracks() == 1 && file.getTimeFormat() == ChordEngine::midiTicksPerQuarter, "one track, ticks per quarter");
    const auto* track = file.getTrack (0);
    std::vector<std::pair<int, double>> ons;
    double tempo = 0.0, endOfTrack = 0.0;
    for (const auto* e : *track)
    {
        if (e->message.isNoteOn()) ons.emplace_back (e->message.getNoteNumber(), e->message.getTimeStamp() / ChordEngine::midiTicksPerQuarter);
        if (e->message.isTempoMetaEvent()) tempo = 60.0 / e->message.getTempoSecondsPerQuarterNote();
        if (e->message.isEndOfTrackMetaEvent()) endOfTrack = e->message.getTimeStamp() / ChordEngine::midiTicksPerQuarter;
    }
    check (ons.size() == 2 && ons[0] == std::make_pair (60, 0.0) && ons[1] == std::make_pair (67, 2.0), "notes of the file (deleted one left out)");
    check (std::abs (tempo - 92.0) < 0.01, "tempo of the file: " + String (tempo));
    check (std::abs (endOfTrack - 8.0) < 1.0e-6, "the file lasts the selection: " + String (endOfTrack));

    std::vector<CapturedNote> allDeleted { { 0.0, 1.0, 60, 100, true } };
    MemoryOutputStream none;
    check (! writeMidi (none, allDeleted, 120.0, 4.0), "nothing to write when every note is deleted");
}

void checkTempoFromName()
{
    check (tempoFromFileName ("Gtr_Loop_92bpm_Am") == 92.0, "92bpm");
    check (tempoFromFileName ("Keys 120 BPM Cmaj") == 120.0, "120 BPM");
    check (tempoFromFileName ("loop-87.5-bpm") == 87.5, "87.5-bpm");
    check (tempoFromFileName ("vocal take 3") == 0.0, "no tempo");
    check (tempoFromFileName ("bpm_loop") == 0.0, "bpm without a number");
}

//==============================================================================
// Through the processor: a WAV file is decoded and transcribed on the background thread, the notes are
// saved in the project, a deletion is undoable, DRAG MIDI writes the file, CHORDS -> PROGRESSION fills it
void waitReady (CaptureEngine& engine)
{
    for (int i = 0; i < 600; ++i)
    {
        engine.update();
        if (engine.getStatus() == CaptureEngine::Status::ready || engine.getStatus() == CaptureEngine::Status::failed) return;
        std::this_thread::sleep_for (std::chrono::milliseconds (20));
    }
    throw std::runtime_error ("transcription did not finish");
}

void checkProcessor (const File& folder)
{
    const auto wav = folder.getChildFile ("Arp_Loop_120bpm.wav");
    {
        const auto audio = synthetic (44100.0);
        AudioBuffer<float> buffer (2, (int) audio.size());
        for (int c = 0; c < 2; ++c) buffer.copyFrom (c, 0, audio.data(), (int) audio.size());
        WavAudioFormat format;
        std::unique_ptr<AudioFormatWriter> writer (format.createWriterFor (new FileOutputStream (wav), 44100.0, 2, 24, {}, 0));
        check (writer != nullptr && writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()), "write the test WAV");
    }
    check (CaptureEngine::canLoad (wav.getFullPathName()) && ! CaptureEngine::canLoad ("notes.txt"), "file types");

    SwellChordMotionProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    auto& engine = proc.capture;
    engine.setBars (2);
    engine.loadFile (wav);
    waitReady (engine);
    check (engine.getStatus() == CaptureEngine::Status::ready, "status: " + engine.getError());
    check (std::abs (engine.getTempo() - 120.0) < 1.0e-9, "tempo read from the file name");
    check (engine.getSource() != nullptr && std::abs (engine.getSource()->seconds() - 4.5) < 0.01, "decoded length");
    checkAgainstExpected (engine.getNotes(), "processor");

    // Delete a note, undo brings it back
    engine.toggleNote (0);
    check (engine.countDeleted() == 1 && engine.getNotes()[0].muted, "deleted with a click");
    proc.undoManager.undo();
    check (engine.countDeleted() == 0, "undo brings the note back");
    engine.toggleNote (1);

    // Grid change: notes rebuilt (the deletion goes with the old notes)
    engine.setGrid (6);   // OFF
    check (engine.countDeleted() == 0 && ! engine.getNotes().empty(), "grid OFF rebuilds the notes");
    engine.setGrid (defaultGrid);

    // Kind of source: Melody keeps one note at a time; Piano gives the 7 notes back, and is saved with the project
    engine.setSourceKind (SourceKind::melody);
    const auto line = engine.getNotes();
    check (line.size() >= 4, "melody: notes: " + describe (line));
    for (size_t i = 1; i < line.size(); ++i)
        check (line[i].start >= line[i - 1].end - 1.0e-9, "melody: one note at a time: " + describe (line));
    engine.setSourceKind (SourceKind::piano);
    checkAgainstExpected (engine.getNotes(), "piano");
    engine.toggleNote (1);

    // DRAG MIDI: a file with the notes not deleted
    const auto midi = engine.exportMidi (folder);
    check (midi.existsAsFile() && midi.getFileName().startsWith ("SwellCapture_Arp_Loop_120bpm_120bpm"), "MIDI file: " + midi.getFileName());
    FileInputStream in (midi);
    MidiFile file;
    check (file.readFrom (in), "dropped MIDI reads");
    int ons = 0;
    for (const auto* e : *file.getTrack (0)) ons += e->message.isNoteOn() ? 1 : 0;
    int playable = 0;
    for (const auto& n : engine.getNotes()) playable += n.muted ? 0 : 1;
    check (ons == playable && ons >= 6, "dropped MIDI has the notes left: " + String (ons));

    // Listening: the audio thread gets the notes and plays them with the instrument
    engine.listen = true;
    AudioBuffer<float> out (4, 512);   // 2 capture inputs (silent here) + stereo out share the buffer
    MidiBuffer midiOut;
    int noteOns = 0;
    for (int block = 0; block < 200; ++block)
    {
        out.clear();
        midiOut.clear();
        proc.processBlock (out, midiOut);
        for (const auto m : midiOut) noteOns += m.getMessage().isNoteOn() ? 1 : 0;
    }
    engine.listen = false;
    // Without a licence the plug-in stays silent: the test only checks it when the processor plays
    if (proc.licence->isUnlocked())
        check (noteOns >= 6, "listening plays the notes: " + String (noteOns));

    // Saved with the project: notes and deletion come back, the sample is reloaded without changing them
    MemoryBlock state;
    proc.getStateInformation (state);
    SwellChordMotionProcessor other;
    other.setStateInformation (state.getData(), (int) state.getSize());
    check (other.capture.getNotes() == engine.getNotes(), "notes saved with the project");
    check (other.capture.getSourceKind() == SourceKind::piano, "kind of source saved with the project");
    waitReady (other.capture);
    check (other.capture.getNotes() == engine.getNotes(), "reloading the sample keeps the saved notes and deletions");

    // CHORDS -> PROGRESSION
    const auto found = proc.applyCaptureChords();
    check (found.isNotEmpty() && ! proc.getProgression().empty(), "chords -> progression: " + found);
    std::cout << "Chords found: " << found << std::endl;

    // A missing sample: notes kept, the name is shown
    wav.deleteFile();
    SwellChordMotionProcessor third;
    third.setStateInformation (state.getData(), (int) state.getSize());
    check (third.capture.getMissingFile() == "Arp_Loop_120bpm.wav" && third.capture.getNotes() == engine.getNotes(), "missing sample");

    // The capture inputs: off, mono or stereo
    auto layout = proc.getBusesLayout();
    check (layout.inputBuses.size() == 2, "two capture inputs");
    layout.inputBuses.getReference (1) = AudioChannelSet::disabled();
    check (proc.checkBusesLayoutSupported (layout), "side-chain off");
    layout.inputBuses.getReference (0) = AudioChannelSet::mono();
    check (proc.checkBusesLayoutSupported (layout), "mono input");
    layout.inputBuses.getReference (0) = AudioChannelSet::create5point1();
    check (! proc.checkBusesLayoutSupported (layout), "5.1 input refused");
}

// REC without a DAW transport: starts with the first sound, stops after the bars at the plug-in tempo
void checkRecording()
{
    SwellChordMotionProcessor proc;
    auto& engine = proc.capture;
    engine.setBars (1);
    engine.setRecording (true, 48000.0);
    check (engine.getRecState() == CaptureEngine::RecState::waiting, "armed");

    CaptureEngine::HostInfo host;
    host.bpm = 120.0;   // 1 bar = 2 s = 96000 samples
    AudioBuffer<float> in (2, 480);
    in.clear();
    engine.recordBlock (in, 480, host);
    check (engine.getRecState() == CaptureEngine::RecState::waiting, "silence does not start the recording");
    for (int block = 0; block < 300; ++block)
    {
        for (int i = 0; i < 480; ++i)
            for (int c = 0; c < 2; ++c)
                in.setSample (c, i, 0.3f * (float) std::sin ((block * 480 + i) * 0.05));
        engine.recordBlock (in, 480, host);
    }
    check (engine.getRecState() == CaptureEngine::RecState::finished, "stops after one bar");
    check (std::abs (engine.getRecordedSeconds() - 2.0) < 0.01, "one bar at 120 BPM: " + String (engine.getRecordedSeconds()));

    // With the DAW playing: waits for the next downbeat
    engine.update();   // the take becomes the sample (saved as WAV in Documents/Swell Chord Motion/Captures)
    const auto take = File (proc.apvts.state.getChildWithName ("CAPTURE")["file"].toString());
    check (take.existsAsFile() && take.getParentDirectory() == CaptureEngine::getCaptureFolder(), "take saved: " + take.getFullPathName());
    take.deleteFile();
    waitReady (engine);

    engine.setRecording (true, 48000.0);
    host.playing = true;
    host.ppq = 3.5;   // half a beat before bar 2
    engine.recordBlock (in, 480, host);   // 480 samples = 0.02 beat: no downbeat yet
    check (engine.getRecState() == CaptureEngine::RecState::waiting, "waits for the downbeat");
    host.ppq = 3.99;
    engine.recordBlock (in, 480, host);
    check (engine.getRecState() == CaptureEngine::RecState::recording, "starts on the downbeat");
    host.playing = false;
    engine.recordBlock (in, 480, host);
    check (engine.getRecState() == CaptureEngine::RecState::finished, "stopping the DAW ends the take");
    engine.setRecording (false, 48000.0);
}
// SwellCapture --snapshot out.png: the editor on the CAPTURE tab with a transcribed riff, drawn off screen
// (used for the README picture, not part of ctest)
int snapshot (const File& png, int lang)
{
    const auto folder = File::getSpecialLocation (File::tempDirectory).getChildFile ("SwellCaptureSnapshot");
    folder.createDirectory();
    CaptureEngine::setCaptureFolderForTesting (folder);
    const auto wav = folder.getChildFile ("Keys_Riff_100bpm.wav");
    {
        // 4 bars at 100 BPM: Am F C G, a chord on beat 1 and an arpeggio on top
        const double rate = 44100.0, beat = 0.6;
        std::vector<float> audio;
        const int chords[4][3] { { 57, 60, 64 }, { 53, 57, 60 }, { 48, 55, 64 }, { 55, 59, 62 } };
        const int tops[4][4] { { 69, 72, 76, 72 }, { 69, 72, 77, 72 }, { 67, 72, 76, 79 }, { 67, 71, 74, 79 } };
        for (int bar = 0; bar < 4; ++bar)
        {
            for (int p : chords[bar]) addTone (audio, rate, p, bar * 4 * beat, 4 * beat, 0.12f);
            for (int i = 0; i < 4; ++i) addTone (audio, rate, tops[bar][i], (bar * 4 + i) * beat, beat, 0.2f);
        }
        audio.resize ((size_t) (16.5 * beat * rate), 0.0f);
        AudioBuffer<float> buffer (2, (int) audio.size());
        for (int c = 0; c < 2; ++c) buffer.copyFrom (c, 0, audio.data(), (int) audio.size());
        wav.deleteFile();
        WavAudioFormat format;
        std::unique_ptr<AudioFormatWriter> writer (format.createWriterFor (new FileOutputStream (wav), rate, 2, 24, {}, 0));
        writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    }
    SwellChordMotionProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    proc.capture.setBars (4);
    swell::setLanguageOverride (lang);   // in memory only: the user's settings are not touched
    SwellColours::applyTheme (0);         // the README pictures are in Swell orange
    std::unique_ptr<AudioProcessorEditor> base (proc.createEditor());
    auto* editor = dynamic_cast<SwellChordMotionEditor*> (base.get());
    editor->closeTutorial (false);

    // Clicks a tab of the editor and draws the window (or a part of it) into a PNG
    std::function<void (Component&, const String&)> clickTab = [&] (Component& parent, const String& name)
    {
        for (auto* child : parent.getChildren())
        {
            if (auto* b = dynamic_cast<TextButton*> (child); b != nullptr && b->getButtonText().equalsIgnoreCase (name) && b->onClick)
                b->onClick();
            clickTab (*child, name);
        }
    };
    auto write = [] (const Image& image, const File& file)
    {
        file.deleteFile();
        FileOutputStream out (file);
        return PNGImageFormat().writeImageToStream (image, out);
    };
    auto shoot = [&] (const String& tab, const String& suffix, Rectangle<int> area = {}, float scale = 2.0f)
    {
        if (tab.isNotEmpty()) clickTab (*base, tab);
        proc.capture.update();
        return write (base->createComponentSnapshot (area.isEmpty() ? base->getLocalBounds() : area, true, scale),
                      png.getSiblingFile (png.getFileNameWithoutExtension() + suffix + ".png"));
    };
    const auto tabCapture = String ("Capture"), tabChords = swell::tr ("Chords", "Accords", "Acordes");
    bool ok = shoot (tabCapture, "-drop");                                  // empty: the drop zone
    ok = ok && shoot ({}, "-sliders", { 0, 56, 1000, 84 }, 3.0f);           // VOL, VEL up close
    proc.capture.loadFile (wav);
    waitReady (proc.capture);
    clickTab (*base, tabChords);   // the panel refreshes when it shows again
    ok = ok && shoot (tabCapture, "") && shoot (tabChords, "-palette");
    for (int step = 0; step < 6; ++step)
    {
        editor->startTutorial (step);
        ok = ok && shoot ({}, "-tutorial-" + String (step + 1));
    }
    editor->closeTutorial (false);

    // The Settings menu, in its own window
    base->addToDesktop (0);
    base->setVisible (true);
    auto menu = editor->createSettingsMenu();
    menu.setLookAndFeel (&base->getLookAndFeel());   // as when opened from the gear button
    menu.showMenuAsync (PopupMenu::Options().withTargetScreenArea ({ 100, 100, 10, 10 }));
    for (int i = 0; i < Desktop::getInstance().getNumComponents(); ++i)
        if (auto* window = Desktop::getInstance().getComponent (i); window != nullptr && window != base.get())
            ok = ok && write (window->createComponentSnapshot (window->getLocalBounds(), true, 2.0f),
                              png.getSiblingFile (png.getFileNameWithoutExtension() + "-menu.png"));
    PopupMenu::dismissAllActiveMenus();
    base.reset();
    folder.deleteRecursively();
    std::cout << (ok ? "Snapshot: " : "Snapshot failed: ") << png.getFullPathName() << std::endl;
    return ok ? 0 : 1;
}
} // namespace

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    swell::Licence::unlockForTesting();   // offline, no licence file
    if (argc >= 3 && String (argv[1]) == "--snapshot")   // --snapshot out.png [en|fr|es]
        return snapshot (File::getCurrentWorkingDirectory().getChildFile (argv[2]), swell::languageFromCode (argc > 3 ? argv[3] : "en"));
    const auto folder = File::getSpecialLocation (File::tempDirectory).getChildFile ("SwellCaptureTest_" + String (Random().nextInt (1 << 30)));
    folder.createDirectory();
    CaptureEngine::setCaptureFolderForTesting (folder.getChildFile ("Captures"));
    try
    {
        checkModelLoads();
        checkQuantizeRules();
        checkHarmonicGhosts();
        checkSourceKinds();
        checkChords();
        checkMidiFile();
        checkTempoFromName();
        checkTranscription();
        checkProcessor (folder);
        checkRecording();
    }
    catch (const std::exception& e)
    {
        std::cerr << "FAILED: " << e.what() << std::endl;
        folder.deleteRecursively();
        return 1;
    }
    folder.deleteRecursively();
    std::cout << "Capture: all checks passed" << std::endl;
    return 0;
}
