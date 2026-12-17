#pragma once

// From detected notes (seconds) to MIDI on the grid: selection, quantization, clean-up, key and chords,
// and the .mid file dropped in the DAW. Pure functions, used by the processor, the editor and the tests.

#include <juce_audio_basics/juce_audio_basics.h>
#include "BasicPitch.h"
#include "../ChordEngine.h"

namespace swell::capture
{
// A note of the capture, in beats from the start of the selection
struct CapturedNote
{
    double start = 0.0, end = 0.0;
    int pitch = 60, velocity = 100;
    bool muted = false;   // deleted with a click: kept, drawn as a ghost, not played nor exported

    bool operator== (const CapturedNote& o) const
    {
        return start == o.start && end == o.end && pitch == o.pitch && velocity == o.velocity && muted == o.muted;
    }
};

// GRID menu: index -> length in beats (0 = no quantization)
inline const juce::StringArray& gridNames()
{
    static const juce::StringArray names { "1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T", "OFF" };
    return names;
}
inline double gridBeats (int index)
{
    static constexpr double beats[] { 1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0, 0.0 };
    return beats[juce::jlimit (0, 6, index)];
}
constexpr int defaultGrid = 2;   // 1/16

// Amplitude (0-1) to a MIDI velocity: Basic Pitch rounds 127 * amplitude; most notes then sit
// between 35 and 110, spread them a little over 30-120
inline int velocityFor (float amplitude)
{
    const double v = 30.0 + 90.0 * std::pow (juce::jlimit (0.0, 1.0, (double) amplitude * 1.15), 0.8);
    return juce::jlimit (1, 127, (int) std::lround (v));
}

// Basic Pitch often adds a quieter note an octave, a twelfth or two octaves above a played note: its
// harmonics. Such a note is removed when it does not outlast the note under it and either starts with it
// (within 60 ms) below 3/4 of its level, or starts while it rings below half of its level. A doubling
// played about as loud is kept. "More notes" skips this clean-up.
inline void removeHarmonicGhosts (std::vector<DetectedNote>& notes)
{
    std::vector<bool> ghost (notes.size(), false);
    for (size_t i = 0; i < notes.size(); ++i)
        for (const auto& low : notes)
        {
            const auto& n = notes[i];
            const int above = n.pitch - low.pitch;
            if ((above != 12 && above != 19 && above != 24) || n.end > low.end + 0.1) continue;
            const bool together = std::abs (n.start - low.start) <= 0.06 && n.amplitude < 0.75f * low.amplitude;
            const bool during = n.start > low.start && n.start < low.end && n.amplitude < 0.5f * low.amplitude;
            if (together || during)
            {
                ghost[i] = true;
                break;
            }
        }
    size_t k = 0;
    for (size_t i = 0; i < notes.size(); ++i)
        if (! ghost[i]) notes[k++] = notes[i];
    notes.resize (k);
}

//==============================================================================
// What the sample is. Sets the range of the notes, and whether a single note sounds at a time.
enum class SourceKind { automatic, piano, bass, guitar, melody };
constexpr int numSourceKinds = 5;

struct KindProfile { int minPitch = 21, maxPitch = 108; bool oneAtATime = false; };
inline KindProfile profileFor (SourceKind kind)
{
    switch (kind)
    {
        case SourceKind::bass:   return { 21, 60, true };    // A0 - C4 (deeper 808s: findBassFundamentals)
        case SourceKind::guitar: return { 40, 88, false };   // E2 - E6
        case SourceKind::melody: return { 36, 96, true };    // a voice, a lead, a flute...
        case SourceKind::piano:
        case SourceKind::automatic:
        default:                 return {};
    }
}

// Level of a note in the audio, in dB: a Hann-windowed DFT at its pitch over its first half second
// (at least 4 periods), read as a sine amplitude. Basic Pitch scales each 2 s window of audio to its own
// loudest sound, so it hears the leftovers of a stem from source separation (the 808 in a piano stem,
// a bit of piano in a quiet part) as clearly as the instrument: the real level tells them apart.
inline float noteLevel (const std::vector<float>& audio, double sampleRate, const DetectedNote& n)
{
    const double f = 440.0 * std::pow (2.0, (n.pitch - 69) / 12.0);
    const double length = juce::jmax (juce::jlimit (0.06, 0.5, n.end - n.start), 4.0 / f);
    const auto from = (size_t) juce::jmax (0.0, n.start * sampleRate);
    if (from >= audio.size()) return -120.0f;
    const size_t count = juce::jmin ((size_t) (length * sampleRate), audio.size() - from);
    if (count < 32) return -120.0f;

    const double coeff = 2.0 * std::cos (juce::MathConstants<double>::twoPi * f / sampleRate);
    double s1 = 0.0, s2 = 0.0, windowSum = 0.0;
    for (size_t i = 0; i < count; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (double) i / (double) (count - 1));
        windowSum += w;
        const double s = audio[from + i] * w + coeff * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    const double power = juce::jmax (0.0, s1 * s1 + s2 * s2 - coeff * s1 * s2);
    return (float) (20.0 * std::log10 (2.0 * std::sqrt (power) / juce::jmax (1.0e-9, windowSum) + 1.0e-9));
}

// Notes far under the loudest notes of the file (gateDb under the 95th percentile of the levels) are
// leftovers or noise: removed. So are notes far under (maskDb) a note that sounds through most of them.
// Returns the levels of the notes kept, in their order.
inline std::vector<float> keepAudibleNotes (std::vector<DetectedNote>& notes, const std::vector<float>& audio, double sampleRate,
                                            float gateDb, float maskDb)
{
    std::vector<float> levels;
    if (notes.empty() || audio.empty()) return levels;
    for (const auto& n : notes) levels.push_back (noteLevel (audio, sampleRate, n));
    auto sorted = levels;
    const auto at = (size_t) std::floor (0.95 * (double) (sorted.size() - 1));
    std::nth_element (sorted.begin(), sorted.begin() + (std::ptrdiff_t) at, sorted.end());
    const float reference = sorted[at];

    std::vector<bool> keep (notes.size());
    for (size_t i = 0; i < notes.size(); ++i) keep[i] = levels[i] >= reference - gateDb;
    std::vector<bool> masked (notes.size(), false);
    for (size_t i = 0; i < notes.size(); ++i)
    {
        if (! keep[i]) continue;
        const auto& n = notes[i];
        for (size_t j = 0; j < notes.size(); ++j)
        {
            if (j == i || ! keep[j]) continue;
            const double overlap = juce::jmin (n.end, notes[j].end) - juce::jmax (n.start, notes[j].start);
            if (overlap > 0.5 * (n.end - n.start) && levels[i] < levels[j] - maskDb) { masked[i] = true; break; }
        }
    }
    size_t k = 0;
    for (size_t i = 0; i < notes.size(); ++i)
        if (keep[i] && ! masked[i]) { notes[k] = notes[i]; levels[k] = levels[i]; ++k; }
    notes.resize (k);
    levels.resize (k);
    return levels;
}

// A bass or a melody: one note at a time. Notes starting together (60 ms): the louder one stays; the bass
// takes the lower one unless it is 6 dB quieter (Basic Pitch also hears the octave of an 808). A note that
// starts while another sounds cuts it, unless it is 12 dB quieter: then it is the tail of a harmonic, gone.
inline void oneNoteAtATime (std::vector<DetectedNote>& notes, std::vector<float> levels, bool preferLow)
{
    std::vector<size_t> order (notes.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort (order.begin(), order.end(), [&] (size_t a, size_t b)
               { return notes[a].start != notes[b].start ? notes[a].start < notes[b].start : notes[a].pitch < notes[b].pitch; });
    std::vector<DetectedNote> line;
    std::vector<float> lineLevels;
    for (auto i : order)
    {
        const auto& n = notes[i];
        const float level = levels[i];
        if (! line.empty() && line.back().end > n.start)
        {
            auto& last = line.back();
            if (n.start - last.start < 0.06)
            {
                const bool wins = preferLow ? (n.pitch < last.pitch ? level >= lineLevels.back() - 6.0f : level > lineLevels.back() + 6.0f)
                                            : level > lineLevels.back();
                if (wins) { last = n; lineLevels.back() = level; }
                continue;
            }
            if (level < lineLevels.back() - 12.0f) continue;
            last.end = n.start;
        }
        line.push_back (n);
        lineLevels.push_back (level);
    }
    notes = std::move (line);
}

// Basic Pitch stops at A0 (27.5 Hz). A deeper 808 (G#0 is 26 Hz, common in trap and drill) comes out on its
// octave or its twelfth, where its harmonics are: the note goes down to the real fundamental when the audio
// has it, at most 12 dB under the note found (for the twelfth, the octave between must sound too).
constexpr int lowestBassPitch = 16;   // E0, 20.6 Hz

inline void findBassFundamentals (std::vector<DetectedNote>& notes, const std::vector<float>& levels, const std::vector<float>& audio, double sampleRate)
{
    for (size_t i = 0; i < notes.size(); ++i)
    {
        auto& n = notes[i];
        auto levelAt = [&] (int pitch) { auto probe = n; probe.pitch = pitch; return noteLevel (audio, sampleRate, probe); };
        const float level = levels[i];
        if (n.pitch - 19 >= lowestBassPitch && levelAt (n.pitch - 19) >= level - 12.0f && levelAt (n.pitch - 7) >= level - 12.0f)
            n.pitch -= 19;
        for (int octaves = 0; octaves < 2 && n.pitch - 12 >= lowestBassPitch && levelAt (n.pitch - 12) >= level - 12.0f; ++octaves)
            n.pitch -= 12;
    }
}

// The whole clean-up after Basic Pitch, for a sensitivity (0 fewer notes, 1 normal, 2 more notes) and a kind
// of source. `audio` is what the model heard (mono, BasicPitch::sampleRate).
inline std::vector<DetectedNote> findNotes (const Activations& act, const std::vector<float>& audio, int sensitivity, SourceKind kind)
{
    const auto profile = profileFor (kind);
    auto settings = NoteSettings::forSensitivity (sensitivity);
    settings.minPitch = profile.minPitch;
    settings.maxPitch = profile.maxPitch;
    auto notes = BasicPitch::notes (act, settings);
    if (sensitivity < 2) removeHarmonicGhosts (notes);
    static constexpr float gate[] { 30.0f, 35.0f, 40.0f }, mask[] { 20.0f, 25.0f, 30.0f };
    const int s = juce::jlimit (0, 2, sensitivity);
    auto levels = keepAudibleNotes (notes, audio, BasicPitch::sampleRate, gate[s], mask[s]);
    if (kind == SourceKind::bass && levels.size() == notes.size())
        findBassFundamentals (notes, levels, audio, BasicPitch::sampleRate);
    if (profile.oneAtATime && levels.size() == notes.size())
        oneNoteAtATime (notes, std::move (levels), kind == SourceKind::bass);
    std::sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.start != b.start ? a.start < b.start : a.pitch < b.pitch; });
    return notes;
}

// Notes that start inside [from, to) seconds, in beats from `from` at `bpm`. Notes are cut at the end.
inline std::vector<CapturedNote> selectNotes (const std::vector<DetectedNote>& notes, double from, double to, double bpm)
{
    std::vector<CapturedNote> result;
    const double beatsPerSecond = bpm / 60.0, length = (to - from) * beatsPerSecond;
    for (const auto& n : notes)
    {
        // A little before the start still counts: a note played just ahead of the beat
        if (n.start < from - 0.03 || n.start >= to - 0.02) continue;
        CapturedNote c;
        c.start = juce::jmax (0.0, (n.start - from) * beatsPerSecond);
        c.end = juce::jmin (length, (n.end - from) * beatsPerSecond);
        c.pitch = n.pitch;
        c.velocity = velocityFor (n.amplitude);
        if (c.end > c.start) result.push_back (c);
    }
    std::sort (result.begin(), result.end(), [] (const auto& a, const auto& b) { return a.start != b.start ? a.start < b.start : a.pitch < b.pitch; });
    return result;
}

// Starts and ends to the nearest grid line (grid in beats, 0 = untouched), at least one grid step long,
// inside [0, length]. Then the clean-up: notes shorter than minBeats go, and a pitch never overlaps itself.
inline void quantize (std::vector<CapturedNote>& notes, double grid, double length, double minBeats = 0.0)
{
    for (auto& n : notes)
    {
        if (grid > 0.0)
        {
            const double start = std::round (n.start / grid) * grid;
            double end = std::round (n.end / grid) * grid;
            if (end - start < grid - 1.0e-9) end = start + grid;
            n.start = start;
            n.end = end;
        }
        n.start = juce::jlimit (0.0, length, n.start);
        n.end = juce::jlimit (n.start, length, n.end);
    }

    notes.erase (std::remove_if (notes.begin(), notes.end(), [&] (const CapturedNote& n)
                 { return n.end - n.start < juce::jmax (1.0e-6, minBeats) - 1.0e-9 || n.start >= length - 1.0e-9; }),
                 notes.end());

    std::sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.start != b.start ? a.start < b.start : a.pitch < b.pitch; });
    // Same pitch at the same time: keep one (the loudest); same pitch overlapping: the first one stops
    std::vector<CapturedNote> kept;
    for (const auto& n : notes)
    {
        bool merged = false;
        for (auto it = kept.rbegin(); it != kept.rend(); ++it)
        {
            if (it->pitch != n.pitch) continue;
            if (std::abs (it->start - n.start) < 1.0e-9)
            {
                it->end = juce::jmax (it->end, n.end);
                it->velocity = juce::jmax (it->velocity, n.velocity);
                merged = true;
            }
            else if (it->end > n.start)
                it->end = n.start;
            break;
        }
        if (! merged) kept.push_back (n);
    }
    notes = std::move (kept);
}

//==============================================================================
// Weight of each pitch class: how long it sounds, louder notes count more, the bass note of each beat more
inline std::array<double, 12> pitchClassWeights (const std::vector<CapturedNote>& notes, double from, double to)
{
    std::array<double, 12> w {};
    for (const auto& n : notes)
    {
        if (n.muted) continue;
        const double overlap = juce::jmin (to, n.end) - juce::jmax (from, n.start);
        if (overlap <= 0.0) continue;
        w[(size_t) (n.pitch % 12)] += overlap * (0.5 + n.velocity / 127.0);
    }
    // Lowest note sounding in each beat of the range
    for (double beat = from; beat < to - 1.0e-9; beat += 1.0)
    {
        int lowest = 128;
        for (const auto& n : notes)
            if (! n.muted && n.start < juce::jmin (to, beat + 1.0) && n.end > beat) lowest = juce::jmin (lowest, n.pitch);
        if (lowest < 128) w[(size_t) (lowest % 12)] += 0.6 * juce::jmin (1.0, to - beat);
    }
    return w;
}

// Krumhansl-Kessler key profiles. Returns the tonic (0-11) and whether the key is minor.
struct DetectedKey { int tonic = 0; bool minor = false; double score = 0.0; };

inline DetectedKey detectKey (const std::vector<CapturedNote>& notes, double length)
{
    static constexpr double majorProfile[] { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static constexpr double minorProfile[] { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    const auto w = pitchClassWeights (notes, 0.0, juce::jmax (length, 1.0e-3));
    auto correlate = [&w] (const double* profile, int tonic)
    {
        double mw = 0, mp = 0;
        for (int i = 0; i < 12; ++i) { mw += w[(size_t) i]; mp += profile[i]; }
        mw /= 12; mp /= 12;
        double num = 0, dw = 0, dp = 0;
        for (int i = 0; i < 12; ++i)
        {
            const double a = w[(size_t) ((i + tonic) % 12)] - mw, b = profile[i] - mp;
            num += a * b; dw += a * a; dp += b * b;
        }
        return dw > 0 && dp > 0 ? num / std::sqrt (dw * dp) : 0.0;
    };
    // Loops mostly open on their tonic: the bass of the first beat tips close calls (Am | Dm is A minor)
    int firstBass = -1;
    for (const auto& n : notes)
        if (! n.muted && n.start < 1.0 && (firstBass < 0 || n.pitch < firstBass)) firstBass = n.pitch;
    DetectedKey best { 0, false, -2.0 };
    for (int tonic = 0; tonic < 12; ++tonic)
        for (bool minor : { false, true })
        {
            double s = correlate (minor ? minorProfile : majorProfile, tonic);
            if (firstBass >= 0 && firstBass % 12 == tonic) s += 0.08;
            if (s > best.score + 1.0e-9) best = { tonic, minor, s };
        }
    return best;
}

// The chord heard over each stretch of `step` beats (2 = half a bar in 4/4), from a short list of common
// chords; repeated chords merge, silent stretches extend the chord before. Roots are pitch classes.
inline ChordEngine::Progression detectChords (const std::vector<CapturedNote>& notes, double length, const DetectedKey& key, double step = 2.0)
{
    struct Shape { const char* symbol; std::vector<int> intervals; double cost; };
    static const std::vector<Shape> shapes {
        { "", { 0, 4, 7 }, 0.0 }, { "m", { 0, 3, 7 }, 0.0 }, { "7", { 0, 4, 7, 10 }, 0.35 }, { "maj7", { 0, 4, 7, 11 }, 0.35 },
        { "m7", { 0, 3, 7, 10 }, 0.3 }, { "dim", { 0, 3, 6 }, 0.45 }, { "sus2", { 0, 2, 7 }, 0.4 }, { "sus4", { 0, 5, 7 }, 0.4 },
        { "5", { 0, 7 }, 0.5 }
    };
    const int major[] { 0, 2, 4, 5, 7, 9, 11 }, minor[] { 0, 2, 3, 5, 7, 8, 10 };
    auto inKey = [&] (int pc)
    {
        const int* scale = key.minor ? minor : major; // MSVC: no range-for over a ternary of arrays
        for (int i = 0; i < 7; ++i)
            if ((key.tonic + scale[i]) % 12 == pc) return true;
        return false;
    };

    ChordEngine::Progression result;
    for (double from = 0.0; from < length - 1.0e-6; from += step)
    {
        const double to = juce::jmin (length, from + step);
        const auto w = pitchClassWeights (notes, from, to);
        double total = 0.0;
        for (double v : w) total += v;
        if (total <= 1.0e-6)
        {
            if (! result.empty()) result.back().beats += to - from;
            continue;
        }

        // Lowest note of the stretch: a chord on it is more likely
        int bass = 128;
        for (const auto& n : notes)
            if (! n.muted && n.start < to && n.end > from) bass = juce::jmin (bass, n.pitch);

        double bestScore = -1.0e9;
        ChordEngine::ChordItem best;
        for (int root = 0; root < 12; ++root)
            for (const auto& shape : shapes)
            {
                double inside = 0.0;
                for (int iv : shape.intervals) inside += w[(size_t) ((root + iv) % 12)];
                double score = (2.0 * inside - total) / total - shape.cost * 0.25;
                if (w[(size_t) root] <= 0.0) score -= 0.5;                 // the root must sound
                if (bass < 128 && bass % 12 == root) score += 0.15;
                bool diatonic = true;
                for (int iv : shape.intervals) diatonic = diatonic && inKey ((root + iv) % 12);
                if (diatonic) score += 0.1;
                if (score > bestScore + 1.0e-9)
                {
                    bestScore = score;
                    best = ChordEngine::ChordItem { root, shape.intervals, 0.0, shape.symbol };
                }
            }
        best.beats = to - from;
        if (! result.empty() && result.back().root == best.root && result.back().intervals == best.intervals)
            result.back().beats += best.beats;
        else
            result.push_back (best);
    }
    // Durations of the progression go by half beats, 0.5 to 16
    ChordEngine::Progression fitted;
    for (auto c : result)
    {
        for (double left = c.beats; left > 1.0e-6; left -= 16.0)
        {
            auto part = c;
            part.beats = ChordEngine::snapBeats (juce::jmin (16.0, left));
            fitted.push_back (part);
        }
    }
    return fitted;
}

//==============================================================================
// The notes (not the deleted ones) as a type 0 MIDI file, channel 1, with the tempo and the bar length
inline bool writeMidi (juce::OutputStream& dest, const std::vector<CapturedNote>& notes, double bpm, double lengthBeats,
                       int numerator = 4, int denominator = 4)
{
    constexpr int ticks = ChordEngine::midiTicksPerQuarter;
    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / juce::jlimit (20.0, 400.0, bpm))), 0.0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (numerator, denominator), 0.0);
    seq.addEvent (juce::MidiMessage::textMetaEvent (3, "Swell Capture"), 0.0);
    int count = 0;
    for (const auto& n : notes)
    {
        if (n.muted || ! juce::isPositiveAndBelow (n.pitch, 128)) continue;
        seq.addEvent (juce::MidiMessage::noteOn (1, n.pitch, (juce::uint8) juce::jlimit (1, 127, n.velocity)), n.start * ticks);
        seq.addEvent (juce::MidiMessage::noteOff (1, n.pitch), n.end * ticks);
        ++count;
    }
    if (count == 0) return false;
    seq.addEvent (juce::MidiMessage::endOfTrack(), juce::jmax (lengthBeats, notes.empty() ? 0.0 : notes.back().end) * ticks);
    seq.updateMatchedPairs();
    juce::MidiFile file;
    file.setTicksPerQuarterNote (ticks);
    file.addTrack (seq);
    return file.writeTo (dest, 0);
}

// Pulls a tempo out of a sample's file name, as sample packs write it: "Gtr_Loop_92bpm_Am", "Keys 120 BPM"
inline double tempoFromFileName (const juce::String& name)
{
    const auto lower = name.toLowerCase();
    for (int at = lower.indexOf ("bpm"); at >= 0; at = lower.indexOf (at + 3, "bpm"))
    {
        int end = at;
        while (end > 0 && (lower[end - 1] == ' ' || lower[end - 1] == '_' || lower[end - 1] == '-')) --end;
        int begin = end;
        while (begin > 0 && (juce::CharacterFunctions::isDigit (lower[begin - 1]) || lower[begin - 1] == '.')) --begin;
        if (begin < end)
            if (const double bpm = lower.substring (begin, end).getDoubleValue(); bpm >= 40.0 && bpm <= 240.0)
                return bpm;
    }
    return 0.0;
}
} // namespace swell::capture
