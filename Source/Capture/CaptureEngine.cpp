#include "CaptureEngine.h"
#include "BinaryData.h"
#include "../SwellLang.h"

using namespace juce;

namespace swell::capture
{
namespace
{
const Identifier noteId ("NOTE"), fileId ("file"), bpmId ("bpm"), barsId ("bars"), startId ("start"), endId ("end"),
                 gridId ("grid"), sensId ("sens"), kindId ("kind"), lengthId ("length");

const BasicPitch& model()
{
    static const BasicPitch instance (BinaryData::nmp_onnx, (size_t) BinaryData::nmp_onnxSize);
    return instance;
}

AudioFormatManager& formats()
{
    static AudioFormatManager manager;
    static const bool registered = [] { manager.registerBasicFormats(); return true; }();
    ignoreUnused (registered);
    return manager;
}

std::vector<std::pair<float, float>> peaksOf (const AudioBuffer<float>& audio)
{
    std::vector<std::pair<float, float>> peaks;
    const int n = audio.getNumSamples();
    const float* data = audio.getReadPointer (0);
    for (int from = 0; from < n; from += CaptureEngine::blockPeaks)
    {
        const auto range = FloatVectorOperations::findMinAndMax (data + from, jmin (CaptureEngine::blockPeaks, n - from));
        peaks.emplace_back (range.getStart(), range.getEnd());
    }
    return peaks;
}
} // namespace

CaptureEngine::CaptureEngine (std::function<ValueTree()> treeGetter, UndoManager& um, std::function<double()> tempo)
    : Thread ("Swell Capture"), stateTree (std::move (treeGetter)), undo (um), currentTempo (std::move (tempo))
{
    sharedNotes.reserve (4096);
    startThread (Thread::Priority::low);
    startTimerHz (20);
}

CaptureEngine::~CaptureEngine()
{
    stopTimer();
    signalThreadShouldExit();
    notify();
    stopThread (10000);
}

ValueTree CaptureEngine::tree() const { return stateTree(); }

std::shared_ptr<const CaptureEngine::Source> CaptureEngine::getSource() const { return source; }

String CaptureEngine::getError() const { return error; }

bool CaptureEngine::canLoad (const String& path)
{
    const auto ext = File (path).getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".mp3" || ext == ".flac" || ext == ".ogg"
          #if JUCE_MAC
           || ext == ".m4a" || ext == ".caf"
          #endif
        ;
}

static File& captureFolderOverride()
{
    static File folder;
    return folder;
}

void CaptureEngine::setCaptureFolderForTesting (const File& folder) { captureFolderOverride() = folder; }

File CaptureEngine::getCaptureFolder()
{
    auto folder = captureFolderOverride() != File() ? captureFolderOverride() : File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Swell Chord Motion").getChildFile ("Captures");
    folder.createDirectory();
    return folder;
}

//==============================================================================
int CaptureEngine::getBars() const
{
    const int bars = (int) tree().getProperty (barsId, 4);
    return bars == 0 || bars == 1 || bars == 2 || bars == 8 ? bars : 4;
}

double CaptureEngine::getStart() const { return jmax (0.0, (double) tree().getProperty (startId, 0.0)); }
double CaptureEngine::getEnd() const { return jmax (getStart() + 0.05, (double) tree().getProperty (endId, getStart() + 8.0)); }
double CaptureEngine::getTempo() const { return jlimit (40.0, 240.0, (double) tree().getProperty (bpmId, currentTempo())); }
int CaptureEngine::getGrid() const { return jlimit (0, gridNames().size() - 1, (int) tree().getProperty (gridId, defaultGrid)); }
int CaptureEngine::getSensitivity() const { return jlimit (0, 2, (int) tree().getProperty (sensId, 1)); }
SourceKind CaptureEngine::getSourceKind() const { return (SourceKind) jlimit (0, numSourceKinds - 1, (int) tree().getProperty (kindId, 0)); }

double CaptureEngine::getLengthBeats() const
{
    const int bars = getBars();
    if (bars > 0) return bars * (double) beatsPerBar;
    return (getEnd() - getStart()) * getTempo() / 60.0;
}

void CaptureEngine::setBars (int bars)
{
    if (bars == getBars() && tree().hasProperty (barsId)) return;
    auto t = tree();
    if (bars == 0 && getBars() > 0)
        t.setProperty (endId, getStart() + getRegionSeconds(), nullptr);   // FREE starts from the current selection
    t.setProperty (barsId, bars, nullptr);
    rebuildNotes();
}

void CaptureEngine::setRegion (double start, double end)
{
    const double length = source != nullptr ? source->seconds() : jmax (start, end);
    start = jlimit (0.0, jmax (0.0, length - 0.05), start);
    auto t = tree();
    t.setProperty (startId, start, nullptr);
    if (getBars() == 0) t.setProperty (endId, jlimit (start + 0.05, jmax (start + 0.05, length), end), nullptr);
    rebuildNotes();
}

void CaptureEngine::setTempo (double bpm) { tree().setProperty (bpmId, jlimit (40.0, 240.0, bpm), nullptr); rebuildNotes(); }
void CaptureEngine::setGrid (int index) { tree().setProperty (gridId, index, nullptr); rebuildNotes(); }
void CaptureEngine::setSensitivity (int level) { tree().setProperty (sensId, level, nullptr); rebuildNotes(); }
void CaptureEngine::setSourceKind (SourceKind kind) { tree().setProperty (kindId, (int) kind, nullptr); rebuildNotes(); }

//==============================================================================
std::vector<CapturedNote> CaptureEngine::getNotes() const
{
    std::vector<CapturedNote> notes;
    for (const auto& n : tree())
        if (n.hasType (noteId))
            notes.push_back ({ (double) n["s"], (double) n["e"], (int) n["p"], (int) n["v"], (bool) n["m"] });
    return notes;
}

void CaptureEngine::toggleNote (int index)
{
    int k = 0;
    for (auto n : tree())
        if (n.hasType (noteId) && k++ == index)
        {
            undo.beginNewTransaction();
            n.setProperty ("m", ! (bool) n["m"], &undo);
            return;
        }
}

void CaptureEngine::restoreNotes()
{
    undo.beginNewTransaction();
    for (auto n : tree())
        if (n.hasType (noteId) && (bool) n["m"])
            n.setProperty ("m", false, &undo);
}

int CaptureEngine::countDeleted() const
{
    int count = 0;
    for (const auto& n : getNotes()) count += n.muted ? 1 : 0;
    return count;
}

String CaptureEngine::getExportName() const
{
    auto name = File (tree()[fileId].toString()).getFileNameWithoutExtension();
    if (name.isEmpty()) name = "capture";
    return "SwellCapture_" + name.substring (0, 40) + "_" + String (roundToInt (getTempo())) + "bpm";
}

File CaptureEngine::exportMidi (const File& folder) const
{
    const auto notes = getNotes();
    const auto file = folder.getChildFile (File::createLegalFileName (getExportName()) + "_" + Uuid().toString().substring (0, 12) + ".mid");
    TemporaryFile temp (file);
    {
        FileOutputStream stream (temp.getFile());
        if (! stream.openedOk() || ! writeMidi (stream, notes, getTempo(), getLengthBeats())) return {};
        stream.flush();
        if (stream.getStatus().failed()) return {};
    }
    return temp.overwriteTargetFileWithTemporary() ? file : File();
}

//==============================================================================
void CaptureEngine::loadFile (const File& file)
{
    auto t = tree();
    t.setProperty (fileId, file.getFullPathName(), nullptr);
    const double named = tempoFromFileName (file.getFileNameWithoutExtension());
    t.setProperty (bpmId, named > 0.0 ? named : jlimit (40.0, 240.0, currentTempo()), nullptr);
    t.setProperty (startId, 0.0, nullptr);
    missingFile = {};
    startJob (file, {}, 0.0, false);
}

void CaptureEngine::startJob (const File& file, AudioBuffer<float> recorded, double recordedRate, bool keepNotes)
{
    listen = false;
    {
        const ScopedLock sl (jobLock);
        Job job { file, std::move (recorded), recordedRate, keepNotes, ++jobCounter };
        currentJob = job.id;
        pendingJob = std::move (job);
    }
    status = Status::decoding;
    progress = 0.0f;
    error = {};
    ++version;
    notify();
}

void CaptureEngine::run()
{
    while (! threadShouldExit())
    {
        std::optional<Job> job;
        {
            const ScopedLock sl (jobLock);
            job.swap (pendingJob);
        }
        if (! job)
        {
            wait (-1);
            continue;
        }

        Result result;
        result.id = job->id;
        result.keepNotes = job->keepNotes;
        try
        {
            auto src = std::make_shared<Source>();
            src->file = job->file;
            src->name = job->file.getFileName();
            if (job->rate > 0.0)
            {
                src->audio = std::move (job->audio);
                src->sampleRate = job->rate;
            }
            else
            {
                std::unique_ptr<AudioFormatReader> reader (formats().createReaderFor (job->file));
                if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
                    throw std::runtime_error ("unreadable");
                const auto maxSamples = (int64) (maxSeconds * reader->sampleRate);
                src->truncated = reader->lengthInSamples > maxSamples;
                const int n = (int) jmin (reader->lengthInSamples, maxSamples);
                const int channels = (int) jlimit (1u, 8u, reader->numChannels);
                AudioBuffer<float> all (channels, n);
                reader->read (&all, 0, n, 0, true, channels > 1);
                src->audio.setSize (1, n);
                src->audio.clear();
                for (int c = 0; c < channels; ++c)
                    src->audio.addFrom (0, 0, all, c, 0, n, 1.0f / (float) channels);
                src->sampleRate = reader->sampleRate;
            }
            src->peaks = peaksOf (src->audio);
            result.source = src;

            if (threadShouldExit() || currentJob != job->id) continue;
            status = Status::transcribing;
            auto audio = resample (src->audio.getReadPointer (0), (size_t) src->audio.getNumSamples(), src->sampleRate, BasicPitch::sampleRate);
            const int threads = jlimit (1, 4, SystemStats::getNumCpus() - 1);
            const int id = job->id;
            result.activations = model().predict (audio, threads, [this, id] (float p)
            {
                progress = p;
                return ! threadShouldExit() && currentJob == id;
            });
            if (threadShouldExit() || currentJob != job->id) continue;
            result.modelAudio = std::move (audio);
        }
        catch (const std::exception& e)
        {
            result.error = String (e.what()) == "unreadable"
                               ? swell::tr ("This file could not be read (WAV, AIFF, MP3, FLAC or OGG).",
                                            "Impossible de lire ce fichier (WAV, AIFF, MP3, FLAC ou OGG).",
                                            "No se pudo leer este archivo (WAV, AIFF, MP3, FLAC u OGG).")
                               : swell::tr ("The transcription failed: ", "La transcription a échoué : ", "La transcripción falló: ") + e.what();
        }

        const ScopedLock sl (jobLock);
        if (currentJob == result.id) finished = std::move (result);
    }
}

//==============================================================================
void CaptureEngine::setRecording (bool shouldRecord, double sampleRate)
{
    const auto state = recState.load();
    if (! shouldRecord)
    {
        if (state == RecState::waiting) recState = RecState::idle;
        else if (state == RecState::recording) recState = RecState::finished;
        ++version;
        return;
    }
    if (state != RecState::idle || sampleRate <= 0.0) return;

    const int capacity = (int) (maxSeconds * sampleRate);
    if (recBuffer.getNumSamples() != capacity) recBuffer.setSize (1, capacity);
    recRate = sampleRate;
    recFree = getBars() == 0;
    recBars = jmax (1, getBars());
    recTarget = recFree ? capacity : jmin (capacity, (int) (getBars() * beatsPerBar * 60.0 / jlimit (40.0, 240.0, currentTempo()) * sampleRate));
    recWritten = 0;
    listen = false;
    recState = RecState::waiting;
    ++version;
}

void CaptureEngine::recordBlock (const AudioBuffer<float>& inputs, int numSamples, const HostInfo& host) noexcept
{
    const int channels = inputs.getNumChannels();
    if (channels == 0 || numSamples <= 0) return;

    float peak = 0.0f;
    for (int c = 0; c < channels; ++c) peak = jmax (peak, inputs.getMagnitude (c, 0, numSamples));
    for (float seen = inputLevel.load(); peak > seen && ! inputLevel.compare_exchange_weak (seen, peak);) {}

    auto state = recState.load();
    if (state != RecState::waiting && state != RecState::recording) return;

    int from = 0;
    if (state == RecState::waiting)
    {
        from = -1;
        const double bpm = jlimit (40.0, 240.0, host.bpm);
        if (host.playing)
        {
            // From the next downbeat of the DAW
            const double barLength = host.numerator * 4.0 / jmax (1, host.denominator);
            const double perSample = bpm / 60.0 / recRate;
            const double nextBar = std::ceil (host.ppq / barLength - 1.0e-6) * barLength;
            if (nextBar < host.ppq + numSamples * perSample)
                from = jlimit (0, numSamples - 1, (int) std::lround ((nextBar - host.ppq) / perSample));
            recByTransport = true;
        }
        else
        {
            // From the first sound (about -34 dBFS)
            for (int i = 0; i < numSamples && from < 0; ++i)
                for (int c = 0; c < channels; ++c)
                    if (std::abs (inputs.getSample (c, i)) > 0.02f) { from = i; break; }
            recByTransport = false;
        }
        if (from < 0) return;
        recBpm = bpm;
        if (! recFree)
            recTarget = jmin (recBuffer.getNumSamples(), (int) (recBars * beatsPerBar * 60.0 / bpm * recRate));
        recWritten = 0;
        recState = state = RecState::recording;
    }

    if (recByTransport && ! host.playing)
    {
        recState = RecState::finished;
        return;
    }

    int written = recWritten.load();
    const int count = jmin (numSamples - from, recTarget - written);
    float* dest = recBuffer.getWritePointer (0, written);
    const float scale = 1.0f / (float) channels;
    for (int i = 0; i < count; ++i)
    {
        float sum = 0.0f;
        for (int c = 0; c < channels; ++c) sum += inputs.getSample (c, from + i);
        dest[i] = sum * scale;
    }
    written += jmax (0, count);
    recWritten = written;
    if (written >= recTarget) recState = RecState::finished;
}

//==============================================================================
bool CaptureEngine::pullPlayback (Playback& p) noexcept
{
    const SpinLock::ScopedTryLockType lock (playbackLock);
    if (! lock.isLocked() || audioVersion == sharedVersion) return false;
    p.notes = sharedNotes;   // the processor reserves enough room: no allocation here in practice
    p.lengthBeats = sharedLength;
    p.bpm = sharedBpm;
    p.source = regionAudio.get();
    audioHeld = p.source;
    audioVersion = sharedVersion;
    audioSeen = sharedVersion;
    return true;
}

void CaptureEngine::publish()
{
    std::vector<CapturedNote> playable;
    for (const auto& n : getNotes())
        if (! n.muted) playable.push_back (n);
    std::sort (playable.begin(), playable.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    const double length = getLengthBeats(), bpm = getTempo();
    {
        const SpinLock::ScopedLockType lock (playbackLock);
        sharedNotes = std::move (playable);
        sharedLength = length;
        sharedBpm = bpm;
        ++sharedVersion;
    }
    ++version;
}

void CaptureEngine::rebuildNotes()
{
    if (haveActivations)
    {
        if (detectedSensitivity != getSensitivity() || detectedKind != (int) getSourceKind())
        {
            detectedSensitivity = getSensitivity();
            detectedKind = (int) getSourceKind();
            detected = findNotes (activations, modelAudio, detectedSensitivity, getSourceKind());
        }
        const double bpm = getTempo(), start = getStart(), length = getLengthBeats();
        auto notes = selectNotes (detected, start, start + length * 60.0 / bpm, bpm);
        const double grid = gridBeats (getGrid());
        quantize (notes, grid, length, grid > 0.0 ? 0.0 : 1.0 / 16.0);

        auto t = tree();
        for (int i = t.getNumChildren(); --i >= 0;)
            if (t.getChild (i).hasType (noteId)) t.removeChild (i, nullptr);
        for (const auto& n : notes)
            t.appendChild (ValueTree (noteId, { { "s", n.start }, { "e", n.end }, { "p", n.pitch }, { "v", n.velocity }, { "m", false } }), nullptr);
        t.setProperty (lengthId, length, nullptr);
    }
    publish();
}

void CaptureEngine::rebuildRegionAudio()
{
    const double rate = hostRate.load();
    if (source == nullptr || rate <= 0.0) return;
    const double start = getStart(), seconds = getRegionSeconds();
    const auto key = String ((pointer_sized_int) source.get()) + "/" + String (start, 4) + "/" + String (seconds, 4) + "/" + String (rate);
    if (key == regionAudioKey) return;
    regionAudioKey = key;

    const int from = jlimit (0, source->audio.getNumSamples(), (int) (start * source->sampleRate));
    const int count = jlimit (0, source->audio.getNumSamples() - from, (int) (seconds * source->sampleRate));
    auto resampled = resample (source->audio.getReadPointer (0, from), (size_t) count, source->sampleRate, rate);
    auto buffer = std::make_shared<AudioBuffer<float>> (1, jmax (1, (int) resampled.size()));
    buffer->clear();
    if (! resampled.empty()) buffer->copyFrom (0, 0, resampled.data(), (int) resampled.size());

    const SpinLock::ScopedLockType lock (playbackLock);
    if (regionAudio != nullptr) retired.push_back (regionAudio);
    regionAudio = std::move (buffer);
    ++sharedVersion;
}

void CaptureEngine::stateReplaced()
{
    listen = false;
    {
        const ScopedLock sl (jobLock);
        pendingJob.reset();
        finished.reset();
        ++jobCounter;
        currentJob = jobCounter;
    }
    source = nullptr;
    haveActivations = false;
    regionAudioKey = {};
    status = Status::empty;
    missingFile = {};

    const File file (tree()[fileId].toString());
    if (tree()[fileId].toString().isNotEmpty())
    {
        if (file.existsAsFile())
        {
            // Reload the sample to show it and allow new settings, but keep the saved notes (and deletions)
            startJob (file, {}, 0.0, true);
        }
        else
            missingFile = file.getFileName();
    }
    publish();
}

void CaptureEngine::update()
{
    // A finished recording becomes the sample: saved as WAV, then transcribed
    if (recState.load() == RecState::finished)
    {
        const int n = recWritten.load();
        recState = RecState::idle;
        if (n > (int) (0.25 * recRate))
        {
            AudioBuffer<float> take (1, n);
            take.copyFrom (0, 0, recBuffer, 0, 0, n);
            const auto file = getCaptureFolder().getNonexistentChildFile ("Capture " + Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"), ".wav", false);
            {
                std::unique_ptr<OutputStream> out = std::make_unique<FileOutputStream> (file);
                WavAudioFormat wav;
                if (auto* writer = wav.createWriterFor (out.get(), recRate, 1, 24, {}, 0))
                {
                    out.release();
                    std::unique_ptr<AudioFormatWriter> w (writer);
                    w->writeFromAudioSampleBuffer (take, 0, n);
                }
            }
            auto t = tree();
            t.setProperty (fileId, file.getFullPathName(), nullptr);
            t.setProperty (bpmId, recBpm, nullptr);
            t.setProperty (startId, 0.0, nullptr);
            if (recFree) t.setProperty (endId, n / recRate, nullptr);
            missingFile = {};
            startJob (file, std::move (take), recRate, false);
        }
        ++version;
    }

    std::optional<Result> result;
    {
        const ScopedLock sl (jobLock);
        result.swap (finished);
    }
    if (result)
    {
        if (result->error.isNotEmpty())
        {
            error = result->error;
            status = Status::failed;
            if (result->source != nullptr) source = result->source;
        }
        else
        {
            source = result->source;
            activations = std::move (result->activations);
            modelAudio = std::move (result->modelAudio);
            haveActivations = true;
            status = Status::ready;
            // A new sample: FREE selects up to 4 bars from the start
            if (! result->keepNotes && getBars() == 0)
                tree().setProperty (endId, jmin (source->seconds(), getStart() + 16.0 * 60.0 / getTempo()), nullptr);
        }
        regionAudioKey = {};
        detectedSensitivity = detectedKind = -1;
        if (result->keepNotes || ! haveActivations) publish();
        else rebuildNotes();
    }

    // The original audio of the selection, only made while SOURCE is on (it takes a resampling)
    if (sourceMonitor.load()) rebuildRegionAudio();

    const SpinLock::ScopedLockType lock (playbackLock);
    // Buffers replaced since: free them, except the one the audio thread may still read
    retired.erase (std::remove_if (retired.begin(), retired.end(), [this] (const auto& b) { return b.get() != audioHeld; }), retired.end());
}
} // namespace swell::capture
