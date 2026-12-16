#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "SwellLookAndFeel.h"
#include "SwellLang.h"

// CAPTURE tab: drop a sample or record the side-chain input, pick the bars, the notes come out on the grid.
// Click a note to delete it, LISTEN plays them with the plug-in's instrument, DRAG MIDI drops them in the DAW,
// CHORDS -> PROGRESSION turns them into chords of the progression.
class CapturePanel : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit CapturePanel (SwellChordMotionProcessor&);
    ~CapturePanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    int getWaveBottom() const { return waveArea.getBottom(); }   // the guided tour frames the panel down to here
    void visibilityChanged() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    void setDropHighlight (bool);   // an audio file is dragged over the window
    void openFile (const juce::File&);

private:
    struct DragButton : public juce::Component
    {
        explicit DragButton (CapturePanel& p) : panel (p) {}
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { dragging = false; }
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        CapturePanel& panel;
        bool dragging = false;
    };

    void timerCallback() override;
    void refresh();
    void chooseFile();
    void toggleRecording();
    void chordsToProgression();
    void updateButtons();
    void flash (const juce::String&);

    // Waveform view, in seconds of the sample
    float xForSeconds (double) const;
    double secondsForX (float) const;
    void fitView();
    void renderWaveform();

    // Note roll
    juce::Rectangle<float> noteBounds (const swell::capture::CapturedNote&) const;
    juce::Rectangle<float> gridArea() const;
    int noteAt (juce::Point<float>) const;

    SwellChordMotionProcessor& proc;
    swell::capture::CaptureEngine& engine;

    juce::TextButton openButton { swell::tr ("OPEN...", "OUVRIR...", "ABRIR...") },
                     recButton { juce::String::fromUTF8 ("\xe2\x97\x8f REC") },
                     sourceButton { "SOURCE" },
                     restoreButton,
                     dawTempoButton { "DAW" },
                     chordsButton { swell::tr ("CHORDS", "ACCORDS", "ACORDES") + juce::String::fromUTF8 (" \xe2\x86\x92 PROGRESSION") };
    IconButton listenButton { swell::tr ("Listen with the plug-in's instrument (at the sample tempo)",
                                         "Écouter avec l'instrument du plugin (au tempo du sample)",
                                         "Escuchar con el instrumento del plugin (al tempo del sample)"), SwellIcons::play, SwellIcons::stop };
    std::array<juce::TextButton, 5> barButtons;   // 1, 2, 4, 8, FREE
    juce::Slider tempoSlider;
    juce::ComboBox gridBox, notesBox, kindBox;
    DragButton dragButton { *this };
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Rectangle<int> titleArea, statusArea, waveArea, controlsArea, rollArea, meterArea;
    juce::Rectangle<int> barsLabel, tempoLabel, gridLabel, notesLabel, kindLabel;

    std::shared_ptr<const swell::capture::CaptureEngine::Source> shownSource;
    std::vector<swell::capture::CapturedNote> notes;
    double length = 0.0, viewStart = 0.0, viewEnd = 10.0;
    int low = 48, high = 72, hovered = -1, shownVersion = -1;
    juce::Image waveImage;
    juce::String waveKey, hoverText, flashText;
    juce::uint32 flashUntil = 0;
    bool dropHighlight = false, draggingRegion = false;
    double dragAnchor = 0.0;
    float meter = 0.0f;
};
