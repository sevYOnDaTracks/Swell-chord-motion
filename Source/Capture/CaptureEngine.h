#pragma once

// CAPTURE mode: an audio sample (dropped file or audio recorded from the side-chain input) becomes notes.
// Decoding and transcription run on a background thread; everything else on the message thread, except
// recordBlock() and pullPlayback(), called by the audio thread. The notes are saved with the project.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>
#include "CaptureTools.h"

namespace swell::capture
{
class CaptureEngine : private juce::Thread, private juce::Timer
{
public:
    static constexpr double maxSeconds = 180.0;    // longer files: the first 3 minutes
    static constexpr int beatsPerBar = 4;          // the capture works in 4/4
    static constexpr int blockPeaks = 256;         // waveform: one min/max pair per 256 samples

    CaptureEngine (std::function<juce::ValueTree()> stateTree, juce::UndoManager&, std::function<double()> currentTempo);
    ~CaptureEngine() override;

    // The decoded sample: mono, at its own rate
    struct Source
    {
        juce::AudioBuffer<float> audio;
        double sampleRate = 44100.0;
        juce::String name;
        juce::File file;
        bool truncated = false;
        std::vector<std::pair<float, float>> peaks;   // min / max per blockPeaks samples
        double seconds() const { return audio.getNumSamples() / sampleRate; }
    };
    std::shared_ptr<const Source> getSource() const;

    enum class Status { empty, decoding, transcribing, ready, failed };
    Status getStatus() const { return status.load(); }
    float getProgress() const { return progress.load(); }
    juce::String getError() const;
    juce::String getMissingFile() const { return missingFile; }   // saved project whose sample is gone

    void loadFile (const juce::File&);   // starts decoding + transcription; the notes follow when it ends
    static bool canLoad (const juce::String& path);   // wav, aif(f), mp3, flac, ogg (+ m4a on Mac)

    //==========================================================================
    // Settings of the selection, all saved with the project. Each change rebuilds the notes.
    int getBars() const;            // 1, 2, 4 or 8; 0 = FREE (start to end)
    double getStart() const;        // seconds into the sample
    double getEnd() const;          // FREE only
    double getTempo() const;        // tempo of the sample, the notes are placed in beats at this tempo
    int getGrid() const;            // gridNames() index
    int getSensitivity() const;     // 0 fewer notes, 1 normal, 2 more notes
    SourceKind getSourceKind() const;   // what the sample is: range of the notes, one at a time or not
    void setBars (int);
    void setRegion (double start, double end);   // end only counts in FREE
    void setTempo (double bpm);
    void setGrid (int);
    void setSensitivity (int);
    void setSourceKind (SourceKind);

    double getLengthBeats() const;  // of the selection
    double getRegionSeconds() const { return getLengthBeats() * 60.0 / getTempo(); }

    // The notes of the selection (with the deleted ones, flagged)
    std::vector<CapturedNote> getNotes() const;
    void toggleNote (int index);    // undoable
    void restoreNotes();
    int countDeleted() const;
    int getVersion() const { return version.load(); }   // changes when anything shown changes

    // .mid in the folder (immutable name, as DRAG MIDI does), or an invalid File when nothing to write
    juce::File exportMidi (const juce::File& folder) const;
    juce::String getExportName() const;

    //==========================================================================
    // REC: records the audio received on the input buses. In a playing DAW it starts at the next bar
    // and stops after the bars of the selection (FREE: when the transport stops or REC is pressed again).
    // Without a running transport it starts with the first sound.
    enum class RecState { idle, waiting, recording, finished };
    void setRecording (bool shouldRecord, double sampleRate);
    RecState getRecState() const { return recState.load(); }
    float takeInputLevel() { return inputLevel.exchange (0.0f); }
    double getRecordedSeconds() const { return recWritten.load() / recRate; }
    static juce::File getCaptureFolder();   // recordings are kept there as WAV files
    static void setCaptureFolderForTesting (const juce::File& folder);   // tests keep Documents untouched

    struct HostInfo { bool playing = false; double ppq = 0.0, bpm = 120.0; int numerator = 4, denominator = 4; };
    void recordBlock (const juce::AudioBuffer<float>& inputs, int numSamples, const HostInfo&) noexcept;   // audio thread

    //==========================================================================
    // Playback in the plug-in, with its instruments: the notes of the selection loop at the sample tempo,
    // with the original audio of the selection when SOURCE is on
    std::atomic<bool> listen { false }, sourceMonitor { false };
    std::atomic<double> playhead { -1.0 };   // beats into the selection, -1 when stopped
    void setPlaybackRate (double hostSampleRate) { hostRate = hostSampleRate; }

    struct Playback
    {
        std::vector<CapturedNote> notes;   // not deleted, sorted by start
        double lengthBeats = 0.0, bpm = 120.0;
        const juce::AudioBuffer<float>* source = nullptr;   // the selection at the host rate, may be null
    };
    bool pullPlayback (Playback&) noexcept;   // audio thread: true when it changed

    // Call after the processor state was replaced (project loaded): notes are kept, the sample reloaded
    void stateReplaced();
    void publish();   // the tree changed (undo / redo)

    // Message-thread work: called by the timer, and by the tests (no message loop there)
    void update();

private:
    void run() override;
    void timerCallback() override { update(); }

    juce::ValueTree tree() const;
    void rebuildNotes();            // from the transcription and the settings, not undoable
    void rebuildRegionAudio();      // the selection at the host rate, for SOURCE
    void startJob (const juce::File&, juce::AudioBuffer<float> recorded, double recordedRate, bool keepNotes);

    std::function<juce::ValueTree()> stateTree;
    juce::UndoManager& undo;
    std::function<double()> currentTempo;

    // Background job
    struct Job { juce::File file; juce::AudioBuffer<float> audio; double rate = 0.0; bool keepNotes = false; int id = 0; };
    juce::CriticalSection jobLock;
    std::optional<Job> pendingJob;
    int jobCounter = 0;
    struct Result { std::shared_ptr<const Source> source; Activations activations; std::vector<float> modelAudio; juce::String error; bool keepNotes = false; int id = 0; };
    std::optional<Result> finished;
    std::atomic<int> currentJob { 0 };

    std::atomic<Status> status { Status::empty };
    std::atomic<float> progress { 0.0f };
    juce::String error, missingFile;
    std::shared_ptr<const Source> source;
    Activations activations;
    std::vector<float> modelAudio;   // what the model heard: mono at BasicPitch::sampleRate, for the note levels
    std::vector<DetectedNote> detected;
    bool haveActivations = false;
    int detectedSensitivity = -1, detectedKind = -1;
    std::atomic<int> version { 0 };

    // Recording
    juce::AudioBuffer<float> recBuffer;
    std::atomic<RecState> recState { RecState::idle };
    std::atomic<int> recWritten { 0 };
    int recTarget = 0, recBars = 4;
    bool recByTransport = false, recFree = false;
    double recRate = 44100.0, recBpm = 120.0;
    std::atomic<float> inputLevel { 0.0f };

    // Audio thread hand-over
    juce::SpinLock playbackLock;
    std::vector<CapturedNote> sharedNotes;
    double sharedLength = 0.0, sharedBpm = 120.0;
    std::shared_ptr<juce::AudioBuffer<float>> regionAudio;
    std::vector<std::shared_ptr<juce::AudioBuffer<float>>> retired;
    int sharedVersion = 0, audioVersion = -1;
    const juce::AudioBuffer<float>* audioHeld = nullptr;
    std::atomic<int> audioSeen { -1 };
    std::atomic<double> hostRate { 0.0 };
    juce::String regionAudioKey;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CaptureEngine)
};
} // namespace swell::capture
