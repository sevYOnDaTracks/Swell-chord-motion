#pragma once

// Audio to notes with Spotify's Basic Pitch model (Apache-2.0, see ThirdParty/basic-pitch).
// The windowing, the time of each frame and the note decoding follow basic_pitch/inference.py and
// basic_pitch/note_creation.py (output_to_notes_polyphonic), ported to C++. Pitch bends are left out.

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace swell::capture
{
class OnnxLite;

// Same units as Basic Pitch: seconds, MIDI pitch, amplitude 0-1
struct DetectedNote
{
    double start = 0.0, end = 0.0;
    int pitch = 60;
    float amplitude = 0.5f;
};

// Note and onset activations, one row of 88 keys (A0..C8) per frame of 256 samples at 22050 Hz
struct Activations
{
    int frames = 0;
    std::vector<float> note, onset;
    double frameSeconds (int frame) const;
};

struct NoteSettings
{
    float onsetThreshold = 0.5f;   // Basic Pitch defaults
    float frameThreshold = 0.3f;
    int minNoteFrames = 11;        // 127 ms
    bool inferOnsets = true;
    bool melodiaTrick = true;
    int minPitch = 21, maxPitch = 108;

    // Three settings for the UI: fewer notes (only clear ones), normal, more notes (quiet ones too)
    static NoteSettings forSensitivity (int level);
};

class BasicPitch
{
public:
    static constexpr int sampleRate = 22050, hop = 256, keys = 88, lowestPitch = 21;
    static constexpr int windowSamples = sampleRate * 2 - hop;   // 43844
    static constexpr int overlapFrames = 30, framesPerWindow = 172;
    static constexpr int windowHop = windowSamples - overlapFrames * hop;   // 36164

    BasicPitch (const void* modelData, size_t modelSize);
    ~BasicPitch();

    // Mono audio at 22050 Hz. Runs the windows on `threads` threads. progress (0-1) returns false to stop:
    // the result is then empty. Never call from the audio thread.
    Activations predict (const std::vector<float>& audio, int threads = 1,
                         const std::function<bool (float)>& progress = {}) const;

    static std::vector<DetectedNote> notes (const Activations&, const NoteSettings& = {});

private:
    std::unique_ptr<OnnxLite> model;
};

// Band-limited resampling (Kaiser-windowed sinc), for any pair of rates
std::vector<float> resample (const float* input, size_t length, double fromRate, double toRate);
} // namespace swell::capture
