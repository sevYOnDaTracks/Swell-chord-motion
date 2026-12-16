#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Licence/SwellLicence.h"
#include "StyleEngine.h"
#include "SwellSynth.h"
#include "Progressions.h"
#include "Capture/CaptureEngine.h"

class SwellChordMotionProcessor : public juce::AudioProcessor,
                                  private juce::ValueTree::Listener
{
public:
    // Licence Swell : partagée par toutes les instances ; silence tant que le plugin n'est pas activé.
    juce::SharedResourcePointer<swell::Licence> licence;

public:
    SwellChordMotionProcessor();
    ~SwellChordMotionProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    int getChoice (const juce::String& paramId) const { return juce::roundToInt (apvts.getRawParameterValue (paramId)->load()); }
    ChordEngine::ArpSettings getArpSettings() const;
    ChordEngine::Voicing getVoicing() const;
    juce::String chordName (const ChordEngine::ChordItem& c) const { const auto v = getVoicing(); return ChordEngine::chordName (c, v.key, v.scale); }

    // Chord progression editing, message thread only (undoable)
    ChordEngine::Progression getProgression() const;
    void insertChord (const ChordEngine::ChordItem&, int index);   // index < 0 appends
    void removeChord (int index);
    void moveChord (int from, int insertIndex);
    void replaceChord (int index, const ChordEngine::ChordItem&);
    void setChordBeats (int index, double beats);   // snapped to half beats

    // Result view: one click deletes a note of the loop (it stays with its chord), another brings it back
    void toggleNote (int chordIndex, int key);
    void restoreNotes();
    int countDeletedNotes() const;
    void clearProgression();

    // Plays one chord in the current style while held (palette / lane clicks), message thread only
    void startPreview (const ChordEngine::ChordItem&);
    void stopPreview();

    // What DRAG MIDI drops: chords and bass in one track (channels 1 and 2), in two tracks, or one part.
    // Saved with the project.
    enum class MidiContent { chordsAndBass, twoTracks, chordsOnly, bassOnly };
    MidiContent getDragContent() const;
    void setDragContent (MidiContent);

    // Writes the progression (or the given chords) as a .mid file in the export folder and returns it
    juce::File exportMidiFile (const juce::File& folder = getExportFolder()) const;   // as set in getDragContent()
    juce::File exportMidi (MidiContent, const ChordEngine::Progression* only = nullptr, const juce::File& folder = getExportFolder()) const;
    bool writeMidiTo (juce::OutputStream&, MidiContent = MidiContent::chordsAndBass, const ChordEngine::Progression* only = nullptr) const;
    // One loop as dropped in the DAW, velocities scaled; keepMuted adds the deleted notes, flagged
    std::vector<ChordEngine::NoteEvent> renderLoop (const ChordEngine::Progression* only = nullptr, bool keepMuted = false) const;
    juce::String getExportFileName (const ChordEngine::Progression* only = nullptr, MidiContent = MidiContent::chordsAndBass) const;
    static juce::File getExportFolder();

    // Replaces the whole progression in one undo step (presets). Roots are pitch classes in the current key.
    void setProgression (const ChordEngine::Progression&);

    // PRESETS menu: factory progressions (in the current key), and the user's own presets
    // (progression + sound settings) as files in Documents/Swell Chord Motion/Presets
    void loadFactory (const Progressions::Factory&);
    static juce::File getPresetFolder();
    juce::File saveUserPreset (const juce::String& name, const juce::File& folder = getPresetFolder()) const;
    bool loadUserPreset (const juce::File&);
    static constexpr const char* presetExtension = ".swellchords";

    juce::AudioProcessorValueTreeState apvts;
    juce::UndoManager undoManager;
    juce::MidiKeyboardState keyboardState;

    // CAPTURE: audio (dropped file or side-chain input) to notes, see Capture/CaptureEngine.h
    swell::capture::CaptureEngine capture;
    // Detects the key and the chords of the capture, sets KEY and SCALE and replaces the progression.
    // Returns what was found ("A minor: Am F C G"), empty when there are no notes.
    juce::String applyCaptureChords();
    double getTempo() const { return hostSynced.load() ? currentBpm.load() : (double) bpmParam->load(); }

    std::atomic<int> currentChord { -1 };
    std::atomic<int> progressionVersion { 0 };
    std::atomic<double> currentBpm { 100.0 };
    std::atomic<bool> hostSynced { false };
    std::atomic<bool> hostPlayingNow { false };   // the progression follows the DAW, which is playing

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    juce::ValueTree progressionTree();
    void ensureProgression();
    ChordEngine::Progression progressionInKey (int tonic) const;
    void publishProgression();

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree&) override { if (! isCapture (parent)) publishProgression(); }
    void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree&, int) override { if (! isCapture (parent)) publishProgression(); }
    static bool isCapture (const juce::ValueTree&);
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { publishProgression(); }
    void valueTreeRedirected (juce::ValueTree&) override { publishProgression(); }

    void noteOn (juce::MidiBuffer&, int channel, int note, int velocity, int sample);
    void emit (juce::MidiBuffer&, const ChordEngine::NoteEvent&, int sample);
    void noteOff (juce::MidiBuffer&, int channel, int note, int sample);
    void flushNotes (juce::MidiBuffer&, int sample);
    bool hasHangingNotes() const;
    bool flushPending = false;

    std::atomic<float> *volumeParam, *instrumentParam, *styleParam, *bpmParam, *playParam, *effectParam;

    SwellSynth synth;
    juce::Reverb reverb;
    juce::SmoothedValue<float> gain;
    juce::MidiBuffer generated;

    // Progression handed from the message thread to the audio thread
    juce::SpinLock progressionLock;
    ChordEngine::Progression sharedProgression;
    int sharedVersion = 0;
    ChordEngine::Progression audioProgression;
    int audioVersion = -1, audioTonic = -1;

    // Previewed chord handed from the message thread to the audio thread
    juce::SpinLock previewLock;
    ChordEngine::ChordItem sharedPreview;
    bool sharedPreviewOn = false;
    int sharedPreviewVersion = 0, audioPreviewVersion = 0;
    ChordEngine::Progression previewProgression;
    bool previewOn = false;
    double previewPpq = 0.0;

    // CAPTURE playback, audio thread
    swell::capture::CaptureEngine::Playback capturePlayback;
    double capturePpq = 0.0;
    bool captureActive = false;
    void playCapture (int numSamples);
    void mixCaptureSource (juce::AudioBuffer<float>&, double startPpq);

    std::array<std::array<int, 128>, 2> noteCounts {};   // chords on channel 1, bass on channel 2
    std::vector<ChordEngine::NoteEvent> events;
    ChordEngine::StyleRenderer previewRenderer, audioRenderer;

    double sr = 44100.0;
    double internalPpq = 0.0, lastEndPpq = 0.0;
    bool wasPlaying = false, internalRunning = false;
    // The DAW loops back while playing (FL Studio's 1-bar pattern, a loop region): the progression goes on
    // instead of restarting on its first chord. hostOffset is added to the DAW position until it stops.
    double hostOffset = 0.0, lastHostEndPpq = 0.0;
    bool hostWasPlaying = false;
    int lastStyle = -1;
    ChordEngine::ArpSettings lastArp { -1, -1, false };
    ChordEngine::Voicing lastVoicing { -1, -1 };
    std::atomic<float>* followHostParam = nullptr;
    std::atomic<float> *voicingParam = nullptr, *humanizeParam = nullptr, *strumParam = nullptr;
    std::atomic<float> *keyParam, *scaleParam, *velocityParam, *chordRangeParam, *bassRangeParam, *arpParam, *arpStepParam, *arpMirrorParam;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SwellChordMotionProcessor)
};
