// Developer tool, not a test: runs the CAPTURE transcription on an audio file, as the plug-in does, and
// writes what it finds, to compare with Basic Pitch in Python and to tune the clean-up on real files.
//   SwellCaptureCli in.wav out-prefix [auto|piano|bass|guitar|melody]
// writes out-prefix.act (int32 frames, then note and onset activations, float32 frames x 88 each) and
// out-prefix-s<0|1|2>.csv (start,end,pitch,amplitude) for each sensitivity, after the clean-up of the plug-in.
#include "Capture/CaptureTools.h"
#include "BinaryData.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>

using namespace juce;
using namespace swell::capture;

int main (int argc, char** argv)
{
    if (argc < 3)
    {
        std::cerr << "usage: SwellCaptureCli in.wav out-prefix [auto|piano|bass|guitar|melody]\n";
        return 2;
    }
    const File in = File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[1]));
    const String prefix = File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[2])).getFullPathName();
    const StringArray kinds { "auto", "piano", "bass", "guitar", "melody" };
    const auto kind = (SourceKind) jmax (0, kinds.indexOf (argc > 3 ? argv[3] : "auto"));

    AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (in));
    if (reader == nullptr) { std::cerr << "unreadable\n"; return 1; }
    const int n = (int) reader->lengthInSamples, channels = (int) jlimit (1u, 8u, reader->numChannels);
    AudioBuffer<float> all (channels, n), mono (1, n);
    reader->read (&all, 0, n, 0, true, channels > 1);
    mono.clear();
    for (int c = 0; c < channels; ++c) mono.addFrom (0, 0, all, c, 0, n, 1.0f / (float) channels);

    const auto t0 = Time::getMillisecondCounterHiRes();
    const auto audio = resample (mono.getReadPointer (0), (size_t) n, reader->sampleRate, BasicPitch::sampleRate);
    const BasicPitch model (BinaryData::nmp_onnx, (size_t) BinaryData::nmp_onnxSize);
    const auto act = model.predict (audio, jlimit (1, 4, SystemStats::getNumCpus() - 1));
    std::cerr << "model: " << (Time::getMillisecondCounterHiRes() - t0) / 1000.0 << " s for " << n / reader->sampleRate << " s of audio\n";

    {
        FileOutputStream out (File (prefix + ".act"));
        out.setPosition (0);
        out.truncate();
        out.writeInt (act.frames);
        out.write (act.note.data(), act.note.size() * sizeof (float));
        out.write (act.onset.data(), act.onset.size() * sizeof (float));
    }
    for (int s = 0; s <= 2; ++s)
    {
        const auto notes = findNotes (act, audio, s, kind);
        String csv;
        for (const auto& d : notes)
            csv << String (d.start, 4) << "," << String (d.end, 4) << "," << d.pitch << "," << String (d.amplitude, 4) << "\n";
        File (prefix + "-s" + String (s) + ".csv").replaceWithText (csv);
        std::cerr << "sensitivity " << s << ": " << notes.size() << " notes\n";
    }
    return 0;
}
