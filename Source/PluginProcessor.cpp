#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "DisplayNames.h"
#include "SwellLookAndFeel.h"

using namespace juce;

namespace
{
const Identifier progressionId ("PROGRESSION"), chordId ("CHORD"), rootId ("root"), intervalsId ("intervals"), beatsId ("beats"), baseKeyId ("baseKey"), symbolId ("symbol"),
                 inversionId ("inversion"), octaveId ("octave"), mutedId ("muted"), dragContentId ("dragContent"), captureId ("CAPTURE");

ValueTree toTree (const ChordEngine::ChordItem& c)
{
    StringArray iv;
    for (int i : c.intervals)
        iv.add (String (i));
    StringArray muted;
    for (int k : c.muted)
        muted.add (String (k));
    return ValueTree (chordId, { { rootId, c.root }, { intervalsId, iv.joinIntoString (",") }, { beatsId, c.beats }, { symbolId, c.symbol },
                                 { inversionId, c.inversion }, { octaveId, c.octave }, { mutedId, muted.joinIntoString (",") } });
}

ChordEngine::ChordItem fromTree (const ValueTree& t)
{
    ChordEngine::ChordItem c;
    c.root = jlimit (0, 11, (int) t[rootId]);
    c.symbol = t[symbolId].toString();
    c.beats = ChordEngine::snapBeats ((double) t[beatsId]);
    c.inversion = jlimit (0, 3, (int) t.getProperty (inversionId, 0));
    c.octave = jlimit (-2, 2, (int) t.getProperty (octaveId, 0));
    for (const auto& s : StringArray::fromTokens (t.getProperty (mutedId).toString(), ",", {}))
        c.muted.push_back (s.getIntValue());
    for (const auto& s : StringArray::fromTokens (t[intervalsId].toString(), ",", {}))
        c.intervals.push_back (s.getIntValue());
    return c;
}
} // namespace

SwellChordMotionProcessor::SwellChordMotionProcessor()
    : AudioProcessor (BusesProperties()
                          // CAPTURE records what these inputs receive: the main one (track audio in some DAWs,
                          // the audio input in the Standalone) and the side-chain (Logic, Live, Cubase, Studio One...)
                          .withInput ("Capture In", AudioChannelSet::stereo(), true)
                          .withInput ("Side-chain", AudioChannelSet::stereo(), true)
                          .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SwellChordMotion", createLayout()),
      capture ([this] { return apvts.state.getOrCreateChildWithName (captureId, nullptr); }, undoManager,
               [this] { return getTempo(); })
{
    capturePlayback.notes.reserve (4096);
    volumeParam     = apvts.getRawParameterValue ("vol");
    instrumentParam = apvts.getRawParameterValue ("instr");
    styleParam      = apvts.getRawParameterValue ("style");
    bpmParam        = apvts.getRawParameterValue ("bpm");
    playParam       = apvts.getRawParameterValue ("play");
    effectParam     = apvts.getRawParameterValue ("effect");
    keyParam        = apvts.getRawParameterValue ("key");
    scaleParam      = apvts.getRawParameterValue ("scale");
    chordRangeParam = apvts.getRawParameterValue ("chordRange");
    bassRangeParam  = apvts.getRawParameterValue ("bassRange");
    velocityParam   = apvts.getRawParameterValue ("velocity");
    arpParam        = apvts.getRawParameterValue ("arp");
    arpStepParam    = apvts.getRawParameterValue ("arpStep");
    arpMirrorParam  = apvts.getRawParameterValue ("arpMirror");
    followHostParam = apvts.getRawParameterValue ("followHost");
    voicingParam    = apvts.getRawParameterValue ("voicing");
    humanizeParam   = apvts.getRawParameterValue ("humanize");
    strumParam      = apvts.getRawParameterValue ("strum");

    for (int i = 0; i < 16; ++i)
        synth.addVoice (new SwellVoice (instrumentParam, synth.channelState));
    synth.addSound (new SwellSound());

    events.reserve (4096);

    ensureProgression();
    apvts.state.addListener (this);
    publishProgression();
}

SwellChordMotionProcessor::~SwellChordMotionProcessor()
{
    apvts.state.removeListener (this);
}

AudioProcessorValueTreeState::ParameterLayout SwellChordMotionProcessor::createLayout()
{
    SwellSettings::loadTheme();   // the language chosen in the plug-in names the parameters too
    AudioProcessorValueTreeState::ParameterLayout layout;
    auto choice = [&layout] (const String& id, const String& name, const StringArray& items, int def)
    {
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def));
    };

    layout.add (std::make_unique<AudioParameterInt> (ParameterID { "vol", 1 }, "Vol", 0, 100, 80));
    choice ("instr", swell::tr ("Instrument", "Instrument", "Instrumento"), DisplayNames::instrumentNames(), Instruments::piano);
    choice ("style", swell::tr ("Style", "Style", "Estilo"), DisplayNames::styleNames(), ChordEngine::styleNames().indexOf ("Dance 1"));
    choice ("arp", swell::tr ("Arpeggio", "Arpège", "Arpegio"), DisplayNames::arpNames(), 0);
    choice ("arpStep", swell::tr ("Arp step", "Pas d'arpège", "Paso de arpegio"), ChordEngine::arpStepNames, 1);
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "arpMirror", 1 }, swell::tr ("Arp mirror", "Arpège miroir", "Arpegio espejo"), false));
    choice ("key", swell::tr ("Key", "Tonalité", "Tonalidad"), ChordEngine::keyNames, 0);
    choice ("scale", swell::tr ("Scale", "Gamme", "Escala"), DisplayNames::scaleNames(), 0);
    choice ("effect", swell::tr ("Effect", "Effet", "Efecto"), DisplayNames::effectNames(), 1);
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "bpm", 1 }, "Tempo", NormalisableRange<float> { 40.0f, 240.0f, 1.0f }, 100.0f,
                    AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " BPM"; })));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "play", 1 }, swell::tr ("Play", "Lecture", "Reproducir"), false));
    // On: plays along with the DAW transport. Off: plays only with PLAY (still at the DAW tempo).
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "followHost", 4 }, swell::tr ("Follow DAW", "Suivre le DAW", "Seguir el DAW"), true));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { "velocity", 2 }, swell::tr ("Velocity", "Vélocité", "Velocidad"), 1, 127, ChordEngine::defaultVelocity));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { "chordRange", 3 }, swell::tr ("Chord range shift", "Décalage du registre des accords", "Desplazamiento del registro de acordes"), -12, 12, ChordEngine::referenceRangeShift));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "voicing", 5 }, swell::tr ("Voicing", "Voicing", "Voicing"),
                                                        DisplayNames::voiceModeNames(), ChordEngine::closeVoicing));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { "humanize", 5 }, swell::tr ("Humanize", "Humanisation", "Humanizar"), 0, 100, 0,
                    AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return String (v) + " %"; })));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { "strum", 5 }, swell::tr ("Strum", "Strum", "Rasgueo"), 0, 100, 0,
                    AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return String (v) + " %"; })));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { "bassRange", 3 }, swell::tr ("Bass range shift", "Décalage du registre de basse", "Desplazamiento del registro de bajo"), -12, 12, ChordEngine::referenceRangeShift));
    return layout;
}

ChordEngine::Voicing SwellChordMotionProcessor::getVoicing() const
{
    return { roundToInt (keyParam->load()), roundToInt (scaleParam->load()),
             roundToInt (chordRangeParam->load()), roundToInt (bassRangeParam->load()),
             roundToInt (voicingParam->load()), roundToInt (humanizeParam->load()), roundToInt (strumParam->load()) };
}

ChordEngine::ArpSettings SwellChordMotionProcessor::getArpSettings() const
{
    return { roundToInt (arpParam->load()), roundToInt (arpStepParam->load()), arpMirrorParam->load() > 0.5f };
}

//==============================================================================
ValueTree SwellChordMotionProcessor::progressionTree()
{
    return apvts.state.getOrCreateChildWithName (progressionId, nullptr);
}

void SwellChordMotionProcessor::ensureProgression()
{
    if (auto saved = apvts.state.getChildWithName (progressionId); saved.isValid())
    {
        // Roots in earlier sessions were absolute. Anchor them at the saved tonic.
        if (! saved.hasProperty (baseKeyId)) saved.setProperty (baseKeyId, ChordEngine::keyPitch (getChoice ("key")), nullptr);
        return;
    }

    // Same starting point as a blank song: C - Em7 - Am - F
    auto tree = progressionTree();
    tree.setProperty (baseKeyId, 0, nullptr);
    for (auto c : { ChordEngine::ChordItem { 0, { 0, 4, 7 }, 4, {} }, ChordEngine::ChordItem { 4, { 0, 3, 7, 10 }, 4, "m7" },
                    ChordEngine::ChordItem { 9, { 0, 3, 7 }, 4, "m" }, ChordEngine::ChordItem { 5, { 0, 4, 7 }, 4, {} } })
        tree.appendChild (toTree (c), nullptr);
}

ChordEngine::Progression SwellChordMotionProcessor::getProgression() const
{
    return progressionInKey (ChordEngine::keyPitch (getChoice ("key")));
}

ChordEngine::Progression SwellChordMotionProcessor::progressionInKey (int tonic) const
{
    ChordEngine::Progression prog;
    auto tree = apvts.state.getChildWithName (progressionId);
    const int offset = tonic - (int) tree.getProperty (baseKeyId, tonic);
    for (const auto& child : tree)
    {
        auto chord = fromTree (child);
        chord.root = (chord.root + offset + 12) % 12;
        prog.push_back (std::move (chord));
    }
    return prog;
}

void SwellChordMotionProcessor::insertChord (const ChordEngine::ChordItem& chord, int index)
{
    undoManager.beginNewTransaction();
    auto tree = progressionTree();
    auto stored = chord;
    stored.root = (chord.root + (int) tree[baseKeyId] - ChordEngine::keyPitch (getChoice ("key")) + 12) % 12;
    tree.addChild (toTree (stored), index, &undoManager);
}

void SwellChordMotionProcessor::removeChord (int index)
{
    undoManager.beginNewTransaction();
    progressionTree().removeChild (index, &undoManager);
}

void SwellChordMotionProcessor::moveChord (int from, int insertIndex)
{
    auto tree = progressionTree();
    const int to = jlimit (0, tree.getNumChildren() - 1, insertIndex > from ? insertIndex - 1 : insertIndex);
    if (to == from)
        return;

    undoManager.beginNewTransaction();
    tree.moveChild (from, to, &undoManager);
}

void SwellChordMotionProcessor::replaceChord (int index, const ChordEngine::ChordItem& chord)
{
    auto tree = progressionTree();
    if (! isPositiveAndBelow (index, tree.getNumChildren())) return;
    undoManager.beginNewTransaction();
    auto stored = chord;
    stored.root = (chord.root + (int) tree[baseKeyId] - ChordEngine::keyPitch (getChoice ("key")) + 12) % 12;
    auto target = tree.getChild (index);
    target.copyPropertiesFrom (toTree (stored), &undoManager);
}

void SwellChordMotionProcessor::setChordBeats (int index, double beats)
{
    undoManager.beginNewTransaction();
    progressionTree().getChild (index).setProperty (beatsId, ChordEngine::snapBeats (beats), &undoManager);
}

void SwellChordMotionProcessor::toggleNote (int chordIndex, int key)
{
    auto chord = progressionTree().getChild (chordIndex);
    if (! chord.isValid()) return;
    auto muted = StringArray::fromTokens (chord.getProperty (mutedId).toString(), ",", {});
    if (muted.contains (String (key))) muted.removeString (String (key));
    else muted.add (String (key));
    undoManager.beginNewTransaction();
    chord.setProperty (mutedId, muted.joinIntoString (","), &undoManager);
}

void SwellChordMotionProcessor::restoreNotes()
{
    undoManager.beginNewTransaction();
    for (auto chord : progressionTree())
        if (chord.getProperty (mutedId).toString().isNotEmpty())
            chord.setProperty (mutedId, String(), &undoManager);
}

int SwellChordMotionProcessor::countDeletedNotes() const
{
    int count = 0;
    for (const auto& chord : getProgression())
        count += (int) chord.muted.size();
    return count;
}

void SwellChordMotionProcessor::setProgression (const ChordEngine::Progression& prog)
{
    undoManager.beginNewTransaction();
    auto tree = progressionTree();
    tree.removeAllChildren (&undoManager);
    for (const auto& chord : prog)
    {
        auto stored = chord;
        stored.root = (chord.root + (int) tree[baseKeyId] - ChordEngine::keyPitch (getChoice ("key")) + 12) % 12;
        tree.appendChild (toTree (stored), &undoManager);
    }
}

void SwellChordMotionProcessor::loadFactory (const Progressions::Factory& f)
{
    if (auto* scale = apvts.getParameter ("scale"))
    {
        scale->beginChangeGesture();
        scale->setValueNotifyingHost (scale->convertTo0to1 (f.minor ? 1.0f : 0.0f));   // scaleNames: 0 = Major, 1 = Minor
        scale->endChangeGesture();
    }
    setProgression (Progressions::build (f, ChordEngine::keyPitch (getChoice ("key"))));
}

namespace
{
// What a user preset keeps, besides the progression (not the volume, tempo, PLAY or FOLLOW DAW)
const char* const presetParams[] { "key", "scale", "style", "arp", "arpStep", "arpMirror", "voicing", "humanize", "strum",
                                   "instr", "effect", "velocity", "chordRange", "bassRange" };
const Identifier presetTag ("SWELLCHORDS");
}

File SwellChordMotionProcessor::getPresetFolder()
{
    auto folder = getExportFolder().getChildFile ("Presets");
    folder.createDirectory();
    return folder;
}

File SwellChordMotionProcessor::saveUserPreset (const String& name, const File& folder) const
{
    ValueTree preset (presetTag, { { "version", 1 } });
    for (const auto* id : presetParams)
        preset.appendChild (ValueTree ("PARAM", { { "id", id }, { "value", getChoice (id) } }), nullptr);
    preset.appendChild (apvts.state.getChildWithName (progressionId).createCopy(), nullptr);

    const auto file = folder.getChildFile (File::createLegalFileName (name.trim()) + presetExtension);
    if (auto xml = preset.createXml(); xml != nullptr && xml->writeTo (file))
        return file;
    return {};
}

bool SwellChordMotionProcessor::loadUserPreset (const File& file)
{
    const auto preset = ValueTree::fromXml (file.loadFileAsString());
    const auto prog = preset.getChildWithName (progressionId);
    if (! preset.hasType (presetTag) || ! prog.isValid())
        return false;

    for (const auto* id : presetParams)
        if (auto saved = preset.getChildWithProperty ("id", id); saved.isValid())
            if (auto* param = apvts.getParameter (id))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (param->convertTo0to1 ((float) (int) saved["value"]));
                param->endChangeGesture();
            }

    undoManager.beginNewTransaction();
    auto tree = progressionTree();
    tree.removeAllChildren (&undoManager);
    tree.setProperty (baseKeyId, prog.getProperty (baseKeyId, 0), &undoManager);
    for (const auto& chord : prog)
        if (chord.hasType (chordId))
            tree.appendChild (chord.createCopy(), &undoManager);
    return true;
}

void SwellChordMotionProcessor::clearProgression()
{
    undoManager.beginNewTransaction();
    progressionTree().removeAllChildren (&undoManager);
}

void SwellChordMotionProcessor::startPreview (const ChordEngine::ChordItem& chord)
{
    const SpinLock::ScopedLockType lock (previewLock);
    sharedPreview = chord;
    sharedPreview.beats = 16;   // long enough for the 4-bar patterns
    sharedPreviewOn = true;
    ++sharedPreviewVersion;
}

void SwellChordMotionProcessor::stopPreview()
{
    const SpinLock::ScopedLockType lock (previewLock);
    sharedPreviewOn = false;
    ++sharedPreviewVersion;
}

bool SwellChordMotionProcessor::isCapture (const ValueTree& tree)
{
    return tree.hasType (captureId) || tree.getParent().hasType (captureId);
}

void SwellChordMotionProcessor::valueTreePropertyChanged (ValueTree& tree, const Identifier&)
{
    // A capture note deleted or brought back, by a click or by undo / redo
    if (tree.getParent().hasType (captureId))
    {
        capture.publish();
        return;
    }

    // Parameter values also live in this tree; only chord edits (and the tonic they hang on) matter here
    if (tree.hasType (chordId) || tree.hasType (progressionId))
        publishProgression();
}

void SwellChordMotionProcessor::publishProgression()
{
    auto prog = progressionInKey (0);
    {
        const SpinLock::ScopedLockType lock (progressionLock);
        sharedProgression = std::move (prog);
        ++sharedVersion;
    }
    ++progressionVersion;
}

//==============================================================================
void SwellChordMotionProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    synth.setCurrentPlaybackSampleRate (sampleRate);
    reverb.setSampleRate (sampleRate);
    reverb.reset();
    gain.reset (sampleRate, 0.05);
    capture.setPlaybackRate (sampleRate);
    generated.ensureSize (4096);
    // Keep the note counts: the next block sends their note-offs. Clearing them here would leave
    // the notes of the MIDI out hanging when the host restarts the audio (new sample rate or buffer size).
    flushPending = true;
    keyboardState.reset();
    wasPlaying = internalRunning = false;
}

bool SwellChordMotionProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != AudioChannelSet::stereo() && out != AudioChannelSet::mono())
        return false;
    // The capture inputs are optional: off, mono or stereo
    for (const auto& in : layouts.inputBuses)
        if (! in.isDisabled() && in != AudioChannelSet::mono() && in != AudioChannelSet::stereo())
            return false;
    return true;
}

void SwellChordMotionProcessor::noteOn (MidiBuffer& buffer, int channel, int note, int velocity, int sample)
{
    if (! isPositiveAndBelow (note, 128))
        return;

    channel = jlimit (1, 2, channel);
    ++noteCounts[(size_t) channel - 1][(size_t) note];
    buffer.addEvent (MidiMessage::noteOn (channel, note, (uint8) jlimit (1, 127, velocity)), sample);
}

void SwellChordMotionProcessor::emit (MidiBuffer& buffer, const ChordEngine::NoteEvent& e, int sample)
{
    using Kind = ChordEngine::NoteEvent::Kind;
    if (e.kind == Kind::expression)
        buffer.addEvent (MidiMessage::controllerEvent (e.channel, 11, e.value), sample);
    else if (e.kind == Kind::pitchBend)
        buffer.addEvent (MidiMessage::pitchWheel (e.channel, e.value), sample);
    else if (e.on)
        noteOn (buffer, e.channel, e.note, ChordEngine::scaledVelocity (e.value, roundToInt (velocityParam->load())), sample);
    else
        noteOff (buffer, e.channel, e.note, sample);
}

void SwellChordMotionProcessor::noteOff (MidiBuffer& buffer, int channel, int note, int sample)
{
    channel = jlimit (1, 2, channel);
    auto& counts = noteCounts[(size_t) channel - 1];
    if (! isPositiveAndBelow (note, 128) || counts[(size_t) note] == 0)
        return;

    if (--counts[(size_t) note] == 0)
        buffer.addEvent (MidiMessage::noteOff (channel, note), sample);
}

bool SwellChordMotionProcessor::hasHangingNotes() const
{
    for (const auto& counts : noteCounts)
        for (int n : counts)
            if (n > 0)
                return true;
    return false;
}

void SwellChordMotionProcessor::flushNotes (MidiBuffer& buffer, int sample)
{
    for (int channel = 1; channel <= 2; ++channel)
    {
        auto& counts = noteCounts[(size_t) channel - 1];
        for (int note = 0; note < 128; ++note)
        {
            if (counts[(size_t) note] > 0)
            {
                counts[(size_t) note] = 0;
                buffer.addEvent (MidiMessage::noteOff (channel, note), sample);
            }
        }

        // Mod styles move the expression and the pitch: put them back
        buffer.addEvent (MidiMessage::controllerEvent (channel, 11, 127), sample);
        buffer.addEvent (MidiMessage::pitchWheel (channel, 8192), sample);
    }
}

void SwellChordMotionProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    // CAPTURE: the input buses come first in the buffer, take them before it becomes the output
    if (const int inputs = jmin (getTotalNumInputChannels(), buffer.getNumChannels()); inputs > 0 && numSamples > 0 && licence->isUnlocked())
    {
        swell::capture::CaptureEngine::HostInfo host;
        host.bpm = bpmParam->load();
        if (wrapperType != wrapperType_Standalone)
            if (auto* ph = getPlayHead())
                if (auto pos = ph->getPosition())
                {
                    if (auto b = pos->getBpm()) host.bpm = *b;
                    if (auto sig = pos->getTimeSignature()) { host.numerator = sig->numerator; host.denominator = sig->denominator; }
                    if (auto ppq = pos->getPpqPosition(); ppq && pos->getIsPlaying()) { host.playing = true; host.ppq = *ppq; }
                }
        const AudioBuffer<float> in (buffer.getArrayOfWritePointers(), inputs, numSamples);
        capture.recordBlock (in, numSamples, host);
    }

    buffer.clear();
    generated.clear();

    if (numSamples == 0)
        return;

    if (flushPending || ! licence->isUnlocked())
    {
        // Notes still held in the MIDI out get their note-off (restarted audio, or a licence that
        // ends while playing), then silence until the licence is active
        if (hasHangingNotes())
            flushNotes (generated, 0);
        flushPending = false;

        if (! licence->isUnlocked())
        {
            midi.addEvents (generated, 0, numSamples, 0);
            wasPlaying = internalRunning = hostWasPlaying = false;
            hostPlayingNow = false;
            currentChord = -1;
            return;
        }
    }

    const auto voicing = getVoicing();
    const int tonic = ChordEngine::keyPitch (voicing.key);

    // Pick up chord edits; old notes would never get their note-off otherwise
    {
        const SpinLock::ScopedTryLockType lock (progressionLock);
        if (lock.isLocked() && (sharedVersion != audioVersion || audioTonic != tonic))
        {
            audioProgression = sharedProgression;
            for (auto& chord : audioProgression) chord.root = (chord.root + tonic) % 12;
            audioTonic = tonic;
            audioVersion = sharedVersion;
            flushNotes (generated, 0);
        }
    }

    {
        const SpinLock::ScopedTryLockType lock (previewLock);
        if (lock.isLocked() && sharedPreviewVersion != audioPreviewVersion)
        {
            audioPreviewVersion = sharedPreviewVersion;
            previewOn = sharedPreviewOn;
            previewProgression = { sharedPreview };
            previewPpq = 0.0;
            flushNotes (generated, 0);
        }
    }

    const int style = roundToInt (styleParam->load());
    const auto arp = getArpSettings();
    const bool voicingChanged = voicing != lastVoicing;
    if (style != lastStyle || arp != lastArp || voicingChanged)
    {
        flushNotes (generated, 0);
        lastStyle = style;
        lastArp = arp;
        lastVoicing = voicing;
    }

    double bpm = bpmParam->load();
    double startPpq = 0.0;
    bool playing = false, hostPlaying = false, inHost = false;

    if (wrapperType != wrapperType_Standalone)
    {
        if (auto* ph = getPlayHead())
        {
            if (auto pos = ph->getPosition())
            {
                if (auto hostBpm = pos->getBpm())
                {
                    bpm = *hostBpm;
                    inHost = true;
                }

                if (followHostParam->load() > 0.5f && pos->getIsPlaying())
                {
                    if (auto ppq = pos->getPpqPosition())
                    {
                        // Each new play starts where the DAW is. A jump back while it keeps playing is a loop
                        // (FL Studio plays an empty pattern as 1 bar): carry on through the progression,
                        // still on the DAW's beat (the offset is a whole number of sixteenths).
                        if (! hostWasPlaying)
                            hostOffset = 0.0;
                        else if (*ppq < lastHostEndPpq - 0.05)
                            hostOffset += std::round ((lastHostEndPpq - *ppq) * 4.0) / 4.0;
                        lastHostEndPpq = *ppq + numSamples * bpm / 60.0 / sr;
                        startPpq = *ppq + hostOffset;
                        playing = hostPlaying = true;
                    }
                }
            }
        }
    }

    hostWasPlaying = hostPlaying;
    hostPlayingNow = hostPlaying;

    // The play button runs an internal clock whenever the host transport is stopped
    const bool internalPlay = playParam->load() > 0.5f;
    if (! playing && internalPlay)
    {
        if (! internalRunning)
        {
            internalPpq = 0.0;
            internalRunning = true;
        }
        startPpq = internalPpq;
        playing = true;
    }
    if (! internalPlay)
        internalRunning = false;

    const double ppqPerSample = bpm / 60.0 / sr;

    // CAPTURE listening replaces the progression and the palette while it runs
    capture.pullPlayback (capturePlayback);
    const bool listenCapture = capture.listen.load() && capturePlayback.lengthBeats > 0.0;
    if (listenCapture != captureActive)
    {
        flushNotes (generated, 0);
        captureActive = listenCapture;
        capturePpq = 0.0;
    }
    const double captureStart = capturePpq;

    if (listenCapture)
    {
        playCapture (numSamples);
        currentChord = -1;
        playing = false;
    }
    else if (previewOn)
    {
        // Once is a single attack on pressing the pad, even mid-bar in the DAW.
        // Rhythmic patterns continue to follow the running host's grid.
        const bool rhythmicPreview = arp.pattern != 0 || ChordEngine::styleDef (style).name != "Once";
        const double start = hostPlaying && rhythmicPreview ? startPpq : previewPpq;
        const double end = start + numSamples * ppqPerSample;
        previewRenderer.collect (start, end, previewProgression, voicing, style, arp, events);

        for (const auto& e : events)
            emit (generated, e, jlimit (0, numSamples - 1, (int) ((e.ppq - start) / ppqPerSample)));

        previewPpq = end;
        currentChord = -1;
        playing = false;   // the progression restarts cleanly once the chord is released
    }
    else if (playing)
    {
        const double endPpq = startPpq + numSamples * ppqPerSample;
        const bool continuous = wasPlaying && std::abs (startPpq - lastEndPpq) < 0.05;

        if (! continuous)
            flushNotes (generated, 0);

        audioRenderer.collect (continuous ? lastEndPpq : startPpq, endPpq, audioProgression, voicing, style, arp, events);

        for (const auto& e : events)
            emit (generated, e, jlimit (0, numSamples - 1, (int) ((e.ppq - startPpq) / ppqPerSample)));

        lastEndPpq = endPpq;
        if (! hostPlaying)
            internalPpq = endPpq;

        currentChord = audioRenderer.chordAt (startPpq);
    }
    else
    {
        if (wasPlaying)
            flushNotes (generated, 0);
        currentChord = -1;
    }

    wasPlaying = playing;
    hostSynced = inHost;
    currentBpm = bpm;

    // MIDI out = incoming MIDI + generated chords + notes clicked in the editor
    midi.addEvents (generated, 0, numSamples, 0);
    keyboardState.processNextMidiBuffer (midi, 0, numSamples, true);
    synth.renderNextBlock (buffer, midi, 0, numSamples);

    if (roundToInt (instrumentParam->load()) == Instruments::midiOut)
    {
        buffer.clear();
        return;
    }

    const int effect = roundToInt (effectParam->load());
    if (effect > 0)
    {
        static constexpr float rooms[] { 0.0f, 0.5f, 0.8f, 0.95f };
        Reverb::Parameters rp;
        rp.roomSize = rooms[effect];
        rp.damping = 0.45f;
        rp.wetLevel = 0.12f + 0.08f * (float) effect;
        rp.dryLevel = 0.9f;
        rp.width = 1.0f;
        reverb.setParameters (rp);

        if (buffer.getNumChannels() >= 2)
            reverb.processStereo (buffer.getWritePointer (0), buffer.getWritePointer (1), numSamples);
        else
            reverb.processMono (buffer.getWritePointer (0), numSamples);
    }

    if (listenCapture && capture.sourceMonitor.load())
        mixCaptureSource (buffer, captureStart);

    const float vol = volumeParam->load() / 100.0f;
    gain.setTargetValue (vol * vol * 1.4f);
    gain.applyGain (buffer, numSamples);
}

//==============================================================================
void SwellChordMotionProcessor::playCapture (int numSamples)
{
    const auto& p = capturePlayback;
    const double perSample = p.bpm / 60.0 / sr;
    int done = 0;
    while (done < numSamples)
    {
        const int count = jlimit (0, numSamples - done, (int) std::ceil ((p.lengthBeats - capturePpq) / perSample - 1.0e-9));
        if (count > 0)
        {
            const double from = capturePpq, to = from + count * perSample;
            auto sampleOf = [&] (double beat) { return jlimit (done, numSamples - 1, done + (int) ((beat - from) / perSample)); };
            // Note-offs first: a note can end where the next one of the same pitch starts
            for (const auto& n : p.notes)
                if (n.end >= from && n.end < to) noteOff (generated, 1, n.pitch, sampleOf (n.end));
            for (const auto& n : p.notes)
            {
                if (n.start >= to) break;
                if (n.start >= from) noteOn (generated, 1, n.pitch, n.velocity, sampleOf (n.start));
            }
            capturePpq = to;
            done += count;
        }
        if (capturePpq >= p.lengthBeats - 1.0e-9)
        {
            // Back to the start of the selection
            flushNotes (generated, jmin (done, numSamples - 1));
            capturePpq = 0.0;
        }
    }
    capture.playhead = capturePpq;
}

void SwellChordMotionProcessor::mixCaptureSource (AudioBuffer<float>& buffer, double startPpq)
{
    const auto* source = capturePlayback.source;
    if (source == nullptr || capturePlayback.lengthBeats <= 0.0) return;
    const double samplesPerBeat = 60.0 / capturePlayback.bpm * sr;
    const int loop = jmax (1, (int) std::lround (capturePlayback.lengthBeats * samplesPerBeat));
    int pos = (int) std::lround (startPpq * samplesPerBeat) % loop;
    const float* src = source->getReadPointer (0);
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const float v = pos < source->getNumSamples() ? 0.8f * src[pos] : 0.0f;
        for (int c = 0; c < buffer.getNumChannels(); ++c) buffer.addSample (c, i, v);
        if (++pos >= loop) pos = 0;
    }
}

String SwellChordMotionProcessor::applyCaptureChords()
{
    using namespace swell::capture;
    const auto notes = capture.getNotes();
    const double length = capture.getLengthBeats();
    const auto key = detectKey (notes, length);
    const auto prog = detectChords (notes, length, key);
    if (prog.empty()) return {};

    for (const auto& [id, value] : { std::pair<const char*, int> { "key", key.tonic }, std::pair<const char*, int> { "scale", key.minor ? 1 : 0 } })
        if (auto* param = apvts.getParameter (id))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 ((float) value));   // keyNames 0-11 = pitch classes; scaleNames 0 Major, 1 Minor
            param->endChangeGesture();
        }
    setProgression (prog);

    StringArray names;
    for (const auto& c : getProgression()) names.add (chordName (c));
    return ChordEngine::keyNames[key.tonic] + " " + (key.minor ? swell::tr ("minor", "mineur", "menor") : swell::tr ("major", "majeur", "mayor"))
           + ":  " + names.joinIntoString ("  ");
}

//==============================================================================
File SwellChordMotionProcessor::getExportFolder()
{
    auto folder = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Swell Chord Motion");
    folder.createDirectory();
    return folder;
}

String SwellChordMotionProcessor::getExportFileName (const ChordEngine::Progression* only, MidiContent content) const
{
    StringArray names;
    for (const auto& c : only != nullptr ? *only : getProgression())
        names.add (chordName (c).replace ("#", "s"));

    auto name = names.joinIntoString ("-").substring (0, 60);
    const double bpm = hostSynced.load() ? currentBpm.load() : bpmParam->load();
    const char* part = content == MidiContent::chordsOnly ? "_chords" : content == MidiContent::bassOnly ? "_bass" : "";
    return "SwellChordMotion_" + (name.isEmpty() ? String ("empty") : name) + part + "_" + String (roundToInt (bpm)) + "bpm.mid";
}

SwellChordMotionProcessor::MidiContent SwellChordMotionProcessor::getDragContent() const
{
    return (MidiContent) jlimit (0, 3, (int) apvts.state.getProperty (dragContentId, 0));
}

void SwellChordMotionProcessor::setDragContent (MidiContent content)
{
    apvts.state.setProperty (dragContentId, (int) content, nullptr);
}

bool SwellChordMotionProcessor::writeMidiTo (OutputStream& dest, MidiContent content, const ChordEngine::Progression* only) const
{
    const int style = getChoice ("style");
    const auto voicing = getVoicing();
    const auto prog = only != nullptr ? *only : progressionInKey (ChordEngine::keyPitch (voicing.key));
    if (prog.empty()) return false;
    const auto evs = renderLoop (&prog);
    const double length = ChordEngine::loopLength (prog, style);

    constexpr int ticksPerBeat = ChordEngine::midiTicksPerQuarter;
    const auto& ts = ChordEngine::styleDef (style).time;
    const double bpm = hostSynced.load() ? currentBpm.load() : bpmParam->load();

    // Like OneMotion's export, chords on channel 1 and bass on channel 2, in one track by default
    const bool twoTracks = content == MidiContent::twoTracks;
    std::array<MidiMessageSequence, 2> tracks;
    for (int t = 0; t < (twoTracks ? 2 : 1); ++t)
    {
        tracks[(size_t) t].addEvent (MidiMessage::tempoMetaEvent (roundToInt (60000000.0 / bpm)), 0.0);
        tracks[(size_t) t].addEvent (MidiMessage::timeSignatureMetaEvent (ts.numerator, ts.denominator), 0.0);
        if (twoTracks)
            tracks[(size_t) t].addEvent (MidiMessage::textMetaEvent (3, t == 0 ? "Chords" : "Bass"), 0.0);
    }

    using Kind = ChordEngine::NoteEvent::Kind;
    for (const auto& e : evs)
    {
        if ((content == MidiContent::chordsOnly && e.channel != 1) || (content == MidiContent::bassOnly && e.channel != 2))
            continue;
        auto& seq = tracks[twoTracks && e.channel == 2 ? 1 : 0];
        const double t = e.ppq * ticksPerBeat;
        if (e.kind == Kind::expression)     seq.addEvent (MidiMessage::controllerEvent (e.channel, 11, e.value), t);
        else if (e.kind == Kind::pitchBend) seq.addEvent (MidiMessage::pitchWheel (e.channel, e.value), t);
        else if (e.on)                      seq.addEvent (MidiMessage::noteOn (e.channel, e.note, (uint8) e.value), t);
        else                                seq.addEvent (MidiMessage::noteOff (e.channel, e.note), t);
    }

    MidiFile midiFile;
    midiFile.setTicksPerQuarterNote (ticksPerBeat);
    for (int t = 0; t < (twoTracks ? 2 : 1); ++t)
    {
        auto& seq = tracks[(size_t) t];
        seq.addEvent (MidiMessage::endOfTrack(), length * ticksPerBeat);
        seq.updateMatchedPairs();
        midiFile.addTrack (seq);
    }
    return midiFile.writeTo (dest, twoTracks ? 1 : 0);
}

std::vector<ChordEngine::NoteEvent> SwellChordMotionProcessor::renderLoop (const ChordEngine::Progression* only, bool keepMuted) const
{
    const int style = getChoice ("style");
    const int strength = getChoice ("velocity");
    const auto voicing = getVoicing();
    const auto prog = only != nullptr ? *only : progressionInKey (ChordEngine::keyPitch (voicing.key));
    if (prog.empty()) return {};
    // Same render as the live loop (StyleRenderer), from 0 to the end of one loop
    auto loop = ChordEngine::renderProgression (prog, voicing, style, getArpSettings(), 1, keepMuted);
    for (auto& e : loop)
        if (e.kind == ChordEngine::NoteEvent::noteEvent && e.on)
            e.value = ChordEngine::scaledVelocity (e.value, strength);
    return loop;
}

File SwellChordMotionProcessor::exportMidiFile (const File& folder) const
{
    return exportMidi (getDragContent(), nullptr, folder);
}

File SwellChordMotionProcessor::exportMidi (MidiContent content, const ChordEngine::Progression* only, const File& folder) const
{
    // Each drag gets an immutable file. Hosts can continue reading a previous drop.
    const auto name = File::createLegalFileName (getExportFileName (only, content)).upToLastOccurrenceOf (".mid", false, true);
    const auto file = folder.getChildFile (name + "_" + Uuid().toString().substring (0, 12) + ".mid");
    TemporaryFile temp (file);
    {
        FileOutputStream stream (temp.getFile());
        if (! stream.openedOk() || ! writeMidiTo (stream, content, only)) return {};
        stream.flush();
        if (stream.getStatus().failed()) return {};
    }
    return temp.overwriteTargetFileWithTemporary() ? file : File();
}

void SwellChordMotionProcessor::getStateInformation (MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void SwellChordMotionProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = ValueTree::fromXml (*xml);
            // Older projects miss later parameters. Always use their defaults when opening one, even
            // if the project loaded before had other values: ranges (1.4.0 projects),
            // Follow DAW (before 1.5.1), voicing, humanize and strum (before 1.6.0).
            for (const auto& [id, value] : { std::pair<const char*, int> { "chordRange", ChordEngine::referenceRangeShift },
                                             std::pair<const char*, int> { "bassRange", ChordEngine::referenceRangeShift },
                                             std::pair<const char*, int> { "followHost", 1 },
                                             std::pair<const char*, int> { "voicing", ChordEngine::closeVoicing },
                                             std::pair<const char*, int> { "humanize", 0 },
                                             std::pair<const char*, int> { "strum", 0 } })
                if (! state.getChildWithProperty ("id", id).isValid())
                    state.appendChild (ValueTree ("PARAM", {{ "id", id }, { "value", value }}), nullptr);
            apvts.replaceState (state);
            ensureProgression();
            undoManager.clearUndoHistory();
            publishProgression();
            capture.stateReplaced();
        }
    }
}

AudioProcessorEditor* SwellChordMotionProcessor::createEditor()
{
    return swell::LicenceGuard::attach (new SwellChordMotionEditor (*this));
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SwellChordMotionProcessor();
}
