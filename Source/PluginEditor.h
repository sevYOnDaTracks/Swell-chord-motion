#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "SwellLookAndFeel.h"
#include "SwellLang.h"
#include "CapturePanel.h"
#include "TutorialOverlay.h"

// Plays a chord in the current style while the mouse is held
class ChordPreview
{
public:
    explicit ChordPreview (SwellChordMotionProcessor& p) : proc (p) {}
    ~ChordPreview() { stop(); }

    void start (const ChordEngine::ChordItem&);
    void stop();

private:
    SwellChordMotionProcessor& proc;
    bool held = false;
};

// One cell of the "Chords in <scale>" palette: click to hear, drag it into the progression to add it
class PaletteCell : public juce::Component, public juce::SettableTooltipClient
{
public:
    PaletteCell (SwellChordMotionProcessor& p, bool isTriadRow) : preview (p), bold (isTriadRow) {}

    void setChord (std::optional<ChordEngine::ChordItem>, const juce::String& name, const juce::String& degree = {},
                   juce::Colour tint = {});

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    ChordPreview preview;
    std::optional<ChordEngine::ChordItem> chord;
    juce::String name, degree;
    juce::Colour tint;
public:
    void release();
    std::function<void (PaletteCell*)> onPress;
    bool hold = false;
private:
    bool bold, pressed = false;
};

// The chord progression lane: one block per chord, width = duration
class ProgressionLane : public juce::Component, public juce::DragAndDropTarget
{
public:
    explicit ProgressionLane (SwellChordMotionProcessor&);

    void refresh();
    void setPlaying (int index);
    void editSelected() { if (selected >= 0) showMenu (selected); }
    int getSelected() const { return selected; }
    std::function<void()> onSelectionChanged;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;   // Cmd+Z, Cmd+Shift+Z, Delete, Cmd+D, arrows

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    juce::Rectangle<float> blockBounds (int index) const;
    float pixelsPerBeat() const;
    int blockAt (juce::Point<float>) const;
    int edgeAt (juce::Point<float>) const;   // block whose right edge is under the mouse (drag it to resize)
    int insertIndexFor (float x) const;
    void select (int index);
    void showMenu (int index);

    SwellChordMotionProcessor& proc;
    ChordPreview preview;
    ChordEngine::Progression items;
    int selected = -1, playing = -1, insertMarker = -1, hoverEdge = -1;
    int resizing = -1;                // block being resized by its right edge
    double resizeStartBeats = 0.0;
    float frozenPixelsPerBeat = 0.0f; // the scale stays put while a block is resized
};

// [ CAPTION  -  value  + ]: changes a setting of the selected chord (duration, octave, inversion)
class ValueStepper : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ValueStepper (const juce::String& captionText) : caption (captionText) {}
    const juce::String& getCaption() const { return caption; }
    void setCaption (const juce::String& t) { caption = t; repaint(); }
    void setValueText (const juce::String& t) { if (t != value) { value = t; repaint(); } }
    std::function<void (int direction)> onStep;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent& e) override { setHover (zoneAt (e.position.x)); }
    void mouseExit (const juce::MouseEvent&) override { setHover (0); }
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void enablementChanged() override { repaint(); }

private:
    int zoneAt (float x) const;   // -1 = minus, +1 = plus, 0 = elsewhere
    void setHover (int zone) { if (zone != hover) { hover = zone; repaint(); } }
    juce::Rectangle<float> minusArea() const, plusArea() const;
    juce::String caption, value;
    int hover = 0;
    float wheel = 0.0f;
};

// Drag this into the DAW to drop the progression as a .mid file; click to show the file
class MidiDragButton : public juce::Component
{
public:
    explicit MidiDragButton (SwellChordMotionProcessor& p) : proc (p) {}

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { dragging = false; }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    SwellChordMotionProcessor& proc;
    bool dragging = false;
};

class ChordKeyboard : public juce::MidiKeyboardComponent
{
public:
    explicit ChordKeyboard (juce::MidiKeyboardState& stateToUse)
        : juce::MidiKeyboardComponent (stateToUse, horizontalKeyboard), notes (stateToUse) {}
    void drawWhiteNote (int, juce::Graphics&, juce::Rectangle<float>, bool, bool, juce::Colour, juce::Colour) override;
    void drawBlackNote (int, juce::Graphics&, juce::Rectangle<float>, bool, bool, juce::Colour) override;
private:
    juce::MidiKeyboardState& notes;
};

// A vertical time view of the MIDI that will be dropped into the host.
class ResultRoll : public juce::Component
{
public:
    explicit ResultRoll (SwellChordMotionProcessor& p) : proc (p) {}
    void refresh();
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;   // deletes the note, or brings a deleted one back
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String selection;
private:
    struct Note { double start, end; int pitch, velocity, channel, chord, key; bool muted; };
    juce::Rectangle<float> boundsFor (const Note&) const;
    int noteAt (juce::Point<float>) const;
    SwellChordMotionProcessor& proc;
    std::vector<Note> notes;
    int hovered = -1;
    int low = 24, high = 72;
    double offset = 0, length = 0;
    juce::String signature;
};

class SwellChordMotionEditor : public juce::AudioProcessorEditor,
                               public juce::DragAndDropContainer,
                               public juce::FileDragAndDropTarget,
                               private juce::Timer
{
public:
    explicit SwellChordMotionEditor (SwellChordMotionProcessor&);
    ~SwellChordMotionEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // A chord dragged out of the window (palette or progression) drops as a MIDI file in the DAW
    bool shouldDropFilesWhenDraggedExternally (const juce::DragAndDropTarget::SourceDetails&,
                                               juce::StringArray& files, bool& canMoveFiles) override;

    // Everything is laid out at this size, then scaled to the window (resizable, same proportions)
    static constexpr int baseWidth = 1000, baseHeight = 610;

    // An audio file dropped anywhere on the window goes to CAPTURE
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    // Guided tour: shown at the first opening, and again from Settings
    void startTutorial (int step = 0);
    void closeTutorial (bool remember);
    bool isTutorialShowing() const { return tutorial != nullptr; }

    // Settings: theme colour, window size, language, tutorial, licences
    juce::PopupMenu createSettingsMenu();

    // The texts of the window in the current language (after a change in this window or another one)
    void applyLanguage();

private:
    struct ScaledContent : public juce::Component
    {
        std::function<void (juce::Graphics&)> painter;
        void paint (juce::Graphics& g) override { if (painter) painter (g); }
    };
    ScaledContent content;
    bool sizeRestored = false;
    void layoutContent();
    void paintContent (juce::Graphics&);

    void showPresets();
    void askPresetName();
    void showDragContent();
    void showSettings();       // theme colour, window size, language, tutorial
    void applyThemeColours();
    int lastThemeVersion = -1;
    swell::Lang shownLanguage = swell::language();
    std::unique_ptr<TutorialOverlay> tutorial;
    int viewBeforeTutorial = 0;
    void stepSelected (int what, int direction);   // 0 = duration, 1 = octave, 2 = inversion

    void timerCallback() override;
    void refreshPalette();
    void updateEditButtons();
    void showRanges();

    void setupCombo (juce::ComboBox&, const juce::StringArray& items, const juce::String& paramId);
    void setupBar (juce::Slider&, const juce::String& paramId);
    void setupCaption (juce::Label&, const juce::String& text);

    SwellChordMotionProcessor& proc;
    SwellLookAndFeel lnf;
    juce::TooltipWindow tooltipWindow { this, 600 };   // without it, setTooltip() shows nothing

    IconButton playButton { swell::tr ("Play / stop", "Lecture / arrêt", "Reproducir / parar"), SwellIcons::play, SwellIcons::stop },
               undoButton { swell::tr ("Undo (Cmd+Z)", "Annuler (Cmd+Z)", "Deshacer (Cmd+Z)"), SwellIcons::undo },
               redoButton { swell::tr ("Redo (Cmd+Shift+Z)", "Rétablir (Cmd+Maj+Z)", "Rehacer (Cmd+Mayús+Z)"), SwellIcons::redo },
               settingsButton { swell::tr ("Settings: theme colour, window size, language, tutorial",
                                           "Paramètres : couleur du thème, taille de la fenêtre, langue, tutoriel",
                                           "Ajustes: color del tema, tamaño de la ventana, idioma, tutorial"), SwellIcons::gear };
    juce::Slider volSlider, bpmSlider, velocitySlider;
    juce::ComboBox instrBox, styleBox, keyBox, scaleBox, effectBox;
    juce::Label volLabel, instrLabel, styleLabel, scaleLabel, effectLabel, bpmLabel, velocityLabel;
    juce::Label hostBpmDisplay;

    // Arpeggio (replaces the chord part of the style, the style keeps its bass)
    juce::ComboBox arpBox, arpStepBox;
    juce::Label arpLabel, arpStepLabel;
    juce::TextButton arpMirrorButton { swell::tr ("MIRROR", "MIROIR", "ESPEJO") };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> arpMirrorAttachment;

    // Plays along with the DAW transport, or only with PLAY (plug-in only, hidden in the Standalone)
    juce::TextButton followHostButton { swell::tr ("FOLLOW DAW", "SUIVRE DAW", "SEGUIR DAW") };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> followHostAttachment;

    // Takes the key found by Swell Key (see SwellLink.h)
    juce::TextButton swellKeyButton { swell::tr ("LINK TO SWELL KEY", "LIER À SWELL KEY", "VINCULAR A SWELL KEY") };
    juce::uint32 swellKeyFlashUntil = 0;
    void useSwellKey();

    ChordKeyboard keyboard;

    juce::TextButton chordsTab { swell::tr ("Chords", "Accords", "Acordes") }, resultTab { swell::tr ("Result", "Résultat", "Resultado") },
                     captureTab { "Capture" },
                     holdButton { swell::tr ("Hold", "Tenir", "Mantener") }, rangesButton { swell::tr ("Ranges", "Registres", "Registros") },
                     restoreButton;   // Result view: brings back the deleted notes

    // PRESETS menu, VOICING, HUMAN and STRUM, and what DRAG MIDI drops
    juce::TextButton presetsButton { juce::String ("PRESETS ") + juce::String::fromUTF8 ("\xe2\x96\xbe") },
                     dragContentButton { juce::String::fromUTF8 ("\xe2\x96\xbe") };
    juce::ComboBox voicingBox;
    juce::Slider humanizeSlider, strumSlider;
    juce::Label voicingLabel, humanizeLabel, strumLabel;
    juce::String paletteTitle;
    void showResult (bool show) { showView (show ? 1 : 0); }
    void showView (int);   // 0 = chord palette, 1 = Result, 2 = CAPTURE
    void showLicences();
    int view = 0;
    bool resultVisible = false;
    CapturePanel capturePanel;
    ResultRoll resultRoll;
    std::vector<std::unique_ptr<PaletteCell>> cells;   // 4 rows x 7 degrees

    juce::TextButton editButton { swell::tr ("EDIT", "MODIFIER", "EDITAR") }, clearButton { swell::tr ("CLEAR", "EFFACER", "LIMPIAR") };
    IconButton deleteButton { swell::tr ("Delete the selected chord (Delete key)", "Supprimer l'accord choisi (touche Suppr)",
                                         "Borrar el acorde elegido (tecla Supr)"), SwellIcons::trash };
    ValueStepper durationStepper { swell::tr ("LENGTH", "DURÉE", "DURACIÓN") }, octaveStepper { "OCTAVE" },
                 inversionStepper { swell::tr ("INV.", "RENV.", "INV.") };
    ProgressionLane lane;
    MidiDragButton midiButton;

    juce::Rectangle<int> headerArea, paletteArea, paletteTitleArea, progressionTitleArea;
    juce::String paletteSignature;
    int lastProgressionVersion = -1;

    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAttachments;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAttachments;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> playAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SwellChordMotionEditor)
};
