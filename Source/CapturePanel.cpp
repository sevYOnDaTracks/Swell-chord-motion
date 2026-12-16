#include "CapturePanel.h"

using namespace juce;
using namespace SwellColours;
using swell::capture::CaptureEngine;

namespace
{
constexpr int rollGutter = 34;
const Colour recRed { 0xffe5484d };

String honestHint()
{
    return swell::tr ("Best on one instrument alone (guitar, voice, piano). On a full mix the notes are approximate.",
                      "Très bon sur un instrument seul (guitare, voix, piano). Sur un morceau complet, les notes sont approximatives.",
                      "Muy bueno con un instrumento solo (guitarra, voz, piano). En una mezcla completa, las notas son aproximadas.");
}

String timeText (double seconds)
{
    const int s = (int) std::floor (seconds);
    return String (s / 60) + ":" + String (s % 60).paddedLeft ('0', 2) + "." + String ((int) ((seconds - s) * 10.0));
}

String pitchName (int pitch)
{
    static const char* names[] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return String (names[pitch % 12]) + String (pitch / 12 - 1);
}
} // namespace

CapturePanel::CapturePanel (SwellChordMotionProcessor& p) : proc (p), engine (p.capture)
{
    openButton.setTooltip (swell::tr ("Open an audio file (WAV, AIFF, MP3, FLAC). You can also drop it on the window.",
                                      "Ouvrir un fichier audio (WAV, AIFF, MP3, FLAC). Tu peux aussi le déposer sur la fenêtre.",
                                      "Abrir un archivo de audio (WAV, AIFF, MP3, FLAC). También puedes soltarlo en la ventana."));
    openButton.onClick = [this] { chooseFile(); };

    recButton.setTooltip (swell::tr ("Records the audio sent to the plug-in's side-chain input (or the audio input in the Standalone). "
                                     "DAW playing: from the next bar, for the bars chosen. Otherwise from the first sound; press again to stop.",
                                     "Enregistre l'audio envoyé sur l'entrée side-chain du plugin (ou l'entrée audio en Standalone). "
                                     "DAW en lecture : à partir de la mesure suivante, sur les mesures choisies. Sinon dès le premier son ; reclique pour arrêter.",
                                     "Graba el audio enviado a la entrada side-chain del plugin (o la entrada de audio en Standalone). "
                                     "DAW en reproducción: desde el compás siguiente, durante los compases elegidos. Si no, desde el primer sonido; vuelve a pulsar para parar."));
    recButton.setColour (TextButton::buttonOnColourId, recRed);
    recButton.onClick = [this] { toggleRecording(); };

    listenButton.setClickingTogglesState (true);
    listenButton.onClick = [this] { engine.listen = listenButton.getToggleState(); };

    sourceButton.setClickingTogglesState (true);
    sourceButton.setTooltip (swell::tr ("Also plays the original audio of the selection while listening",
                                        "Joue aussi l'audio d'origine de la sélection pendant l'écoute",
                                        "Toca también el audio original de la selección durante la escucha"));
    sourceButton.onClick = [this] { engine.sourceMonitor = sourceButton.getToggleState(); };

    restoreButton.onClick = [this] { engine.restoreNotes(); };

    static const int bars[] { 1, 2, 4, 8, 0 };
    for (size_t i = 0; i < barButtons.size(); ++i)
    {
        auto& b = barButtons[i];
        b.setButtonText (bars[i] == 0 ? swell::tr ("FREE", "LIBRE", "LIBRE") : String (bars[i]));
        b.setRadioGroupId (4021);
        b.setClickingTogglesState (true);
        b.setTooltip (bars[i] == 0 ? swell::tr ("Free selection: drag on the waveform", "Sélection libre : fais glisser sur la forme d'onde",
                                                "Selección libre: arrastra sobre la forma de onda")
                                   : swell::tr ("Bars to transcribe from the start of the selection (click the waveform to move it)",
                                                "Mesures à transcrire depuis le début de la sélection (clique sur la forme d'onde pour la déplacer)",
                                                "Compases a transcribir desde el inicio de la selección (haz clic en la forma de onda para moverla)"));
        b.onClick = [this, v = bars[i]] { if (engine.getBars() != v) engine.setBars (v); };
        b.setConnectedEdges ((i > 0 ? Button::ConnectedOnLeft : 0) | (i + 1 < barButtons.size() ? Button::ConnectedOnRight : 0));
        addAndMakeVisible (b);
    }

    tempoSlider.setSliderStyle (Slider::LinearBar);
    tempoSlider.setRange (40.0, 240.0, 0.5);
    tempoSlider.setTextValueSuffix (" BPM");
    tempoSlider.setColour (Slider::textBoxTextColourId, SwellColours::text);
    tempoSlider.setTooltip (swell::tr ("Tempo of the sample: the notes are placed in beats at this tempo. Read from the file name when it has one (\"92bpm\").",
                                       "Tempo du sample : les notes sont placées en temps à ce tempo. Lu dans le nom du fichier quand il y figure (« 92bpm »).",
                                       "Tempo del sample: las notas se colocan en tiempos a este tempo. Se lee del nombre del archivo cuando lo tiene (\"92bpm\")."));
    tempoSlider.onDragEnd = [this] { engine.setTempo (tempoSlider.getValue()); };
    tempoSlider.onValueChange = [this] { if (! tempoSlider.isMouseButtonDown()) engine.setTempo (tempoSlider.getValue()); };
    dawTempoButton.setTooltip (swell::tr ("Use the tempo of the DAW", "Prendre le tempo du DAW", "Usar el tempo del DAW"));
    dawTempoButton.onClick = [this] { engine.setTempo (proc.getTempo()); };

    gridBox.addItemList (swell::capture::gridNames(), 1);
    gridBox.setTooltip (swell::tr ("Quantize the notes to this grid (OFF: as played)", "Quantifier les notes sur cette grille (OFF : comme joué)",
                                   "Cuantizar las notas a esta rejilla (OFF: como se tocó)"));
    gridBox.onChange = [this] { if (gridBox.getSelectedItemIndex() >= 0) engine.setGrid (gridBox.getSelectedItemIndex()); };

    notesBox.addItemList ({ swell::tr ("Fewer notes", "Moins de notes", "Menos notas"), swell::tr ("Normal", "Normal", "Normal"),
                            swell::tr ("More notes", "Plus de notes", "Más notas") }, 1);
    notesBox.setTooltip (swell::tr ("Fewer: only clear notes. More: quiet notes too (and more mistakes).",
                                    "Moins : seulement les notes nettes. Plus : aussi les notes faibles (et plus d'erreurs).",
                                    "Menos: solo notas claras. Más: también notas suaves (y más errores)."));
    notesBox.onChange = [this] { if (notesBox.getSelectedItemIndex() >= 0) engine.setSensitivity (notesBox.getSelectedItemIndex()); };

    kindBox.addItemList ({ swell::tr ("Auto", "Auto", "Auto"), swell::tr ("Piano", "Piano", "Piano"), swell::tr ("Bass", "Basse", "Bajo"),
                           swell::tr ("Guitar", "Guitare", "Guitarra"), swell::tr ("Melody", "Mélodie", "Melodía") }, 1);
    kindBox.setTooltip (swell::tr ("What the sample is. Each type keeps the notes of its range. Bass and Melody keep one note at a time; "
                                   "Bass also finds 808s deeper than the piano's lowest A.",
                                   "Ce qu'est le sample. Chaque type garde les notes de sa tessiture. Basse et Mélodie gardent une note à la fois ; "
                                   "Basse trouve aussi les 808 plus graves que le la le plus grave du piano.",
                                   "Qué es el sample. Cada tipo conserva las notas de su registro. Bajo y Melodía conservan una nota a la vez; "
                                   "Bajo también encuentra los 808 más graves que el la más grave del piano."));
    kindBox.onChange = [this] { if (kindBox.getSelectedItemIndex() >= 0) engine.setSourceKind ((swell::capture::SourceKind) kindBox.getSelectedItemIndex()); };

    chordsButton.setTooltip (swell::tr ("Finds the key and the chords of these notes, and puts them in the progression (styles and arpeggios then apply)",
                                        "Trouve la tonalité et les accords de ces notes, et les met dans la progression (styles et arpèges s'y appliquent ensuite)",
                                        "Encuentra la tonalidad y los acordes de estas notas, y los pone en la progresión (estilos y arpegios se aplican después)"));
    chordsButton.onClick = [this] { chordsToProgression(); };

    for (auto* c : std::initializer_list<Component*> { &openButton, &recButton, &listenButton, &sourceButton, &dawTempoButton,
                                                       &tempoSlider, &gridBox, &notesBox, &kindBox, &chordsButton, &dragButton })
        addAndMakeVisible (c);
    addChildComponent (restoreButton);
    setTooltip (honestHint());
}

CapturePanel::~CapturePanel()
{
    stopTimer();
}

void CapturePanel::visibilityChanged()
{
    if (isVisible()) { refresh(); startTimerHz (30); }
    else stopTimer();
}

void CapturePanel::setDropHighlight (bool on)
{
    if (on != dropHighlight) { dropHighlight = on; repaint(); }
}

void CapturePanel::openFile (const File& file)
{
    engine.loadFile (file);
    shownVersion = -1;
    refresh();
}

void CapturePanel::chooseFile()
{
    chooser = std::make_unique<FileChooser> (swell::tr ("Audio to turn into MIDI", "Audio à transformer en MIDI", "Audio para convertir en MIDI"),
                                             File::getSpecialLocation (File::userMusicDirectory),
                                             "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.ogg;*.m4a");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [safe = Component::SafePointer<CapturePanel> (this)] (const FileChooser& fc)
    {
        if (safe != nullptr && fc.getResult().existsAsFile())
            safe->openFile (fc.getResult());
    });
}

void CapturePanel::toggleRecording()
{
    if (engine.getRecState() == CaptureEngine::RecState::idle)
    {
        if (proc.getSampleRate() <= 0.0 || proc.getTotalNumInputChannels() == 0)
        {
            flash (swell::tr ("No audio input: route a track to the plug-in's side-chain input in the DAW.",
                              "Pas d'entrée audio : envoie une piste sur l'entrée side-chain du plugin dans le DAW.",
                              "Sin entrada de audio: envía una pista a la entrada side-chain del plugin en el DAW."));
            updateButtons();
            return;
        }
        engine.setRecording (true, proc.getSampleRate());
    }
    else
        engine.setRecording (false, proc.getSampleRate());
    updateButtons();
}

void CapturePanel::chordsToProgression()
{
    const auto found = proc.applyCaptureChords();
    flash (found.isEmpty() ? swell::tr ("No notes to read chords from.", "Pas de notes pour trouver des accords.", "No hay notas para encontrar acordes.")
                           : swell::tr ("Progression: ", "Progression : ", "Progresión: ") + found);
}

void CapturePanel::flash (const String& message)
{
    flashText = message;
    flashUntil = Time::getMillisecondCounter() + 6000;
    repaint();
}

//==============================================================================
void CapturePanel::timerCallback()
{
    meter = jmax (engine.takeInputLevel(), meter * 0.85f);
    if (flashUntil != 0 && Time::getMillisecondCounter() > flashUntil) { flashUntil = 0; flashText = {}; }
    refresh();
    repaint();   // playhead, progress, meter
}

void CapturePanel::refresh()
{
    if (engine.getVersion() == shownVersion && engine.getSource() == shownSource) { updateButtons(); return; }
    shownVersion = engine.getVersion();
    if (engine.getSource() != shownSource)
    {
        shownSource = engine.getSource();
        fitView();
    }

    notes = engine.getNotes();
    length = engine.getLengthBeats();
    hovered = -1;
    low = 127;
    high = 0;
    for (const auto& n : notes) { low = jmin (low, n.pitch); high = jmax (high, n.pitch); }
    if (notes.empty()) { low = 48; high = 72; }
    low = jlimit (0, 120, low - 1);
    high = jlimit (low + 12, 127, high + 1);
    if (high - low < 12) high = low + 12;

    tempoSlider.setValue (engine.getTempo(), dontSendNotification);
    gridBox.setSelectedItemIndex (engine.getGrid(), dontSendNotification);
    notesBox.setSelectedItemIndex (engine.getSensitivity(), dontSendNotification);
    kindBox.setSelectedItemIndex ((int) engine.getSourceKind(), dontSendNotification);
    static const int bars[] { 1, 2, 4, 8, 0 };
    for (size_t i = 0; i < barButtons.size(); ++i)
        barButtons[i].setToggleState (engine.getBars() == bars[i], dontSendNotification);
    updateButtons();
    repaint();
}

void CapturePanel::updateButtons()
{
    const auto rec = engine.getRecState();
    const bool recording = rec == CaptureEngine::RecState::waiting || rec == CaptureEngine::RecState::recording;
    recButton.setToggleState (recording, dontSendNotification);
    recButton.setButtonText (recording ? String::fromUTF8 ("\xe2\x96\xa0 STOP") : String::fromUTF8 ("\xe2\x97\x8f REC"));

    int playable = 0;
    for (const auto& n : notes) playable += n.muted ? 0 : 1;
    listenButton.setEnabled (playable > 0);
    if (playable == 0 && listenButton.getToggleState()) { listenButton.setToggleState (false, dontSendNotification); engine.listen = false; }
    listenButton.setToggleState (engine.listen.load(), dontSendNotification);
    sourceButton.setEnabled (shownSource != nullptr);
    chordsButton.setEnabled (playable > 0);
    dragButton.setEnabled (playable > 0);

    const int deleted = engine.countDeleted();
    restoreButton.setVisible (deleted > 0);
    restoreButton.setButtonText (swell::tr ("RESTORE ", "REMETTRE ", "RECUPERAR ") + String (deleted));
}

//==============================================================================
void CapturePanel::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    auto rowA = area.removeFromTop (26);
    titleArea = rowA.removeFromLeft (112);
    dragButton.setBounds (rowA.removeFromRight (140));
    rowA.removeFromRight (6);
    sourceButton.setBounds (rowA.removeFromRight (76));
    rowA.removeFromRight (4);
    listenButton.setBounds (rowA.removeFromRight (42));
    rowA.removeFromRight (12);
    recButton.setBounds (rowA.removeFromRight (82));
    meterArea = rowA.removeFromRight (10).reduced (2, 3);
    rowA.removeFromRight (4);
    openButton.setBounds (rowA.removeFromRight (88));
    rowA.removeFromRight (12);
    kindBox.setBounds (rowA.removeFromRight (96));
    kindLabel = rowA.removeFromRight (roundToInt (GlyphArrangement::getStringWidth (swellFont (11.5f, true), swell::tr ("TYPE", "TYPE", "TIPO"))) + 12);
    rowA.removeFromRight (10);
    statusArea = rowA;

    area.removeFromTop (6);
    waveArea = area.removeFromTop (58);
    area.removeFromTop (6);

    auto rowB = area.removeFromTop (26);
    controlsArea = rowB;
    // Captions as wide as their text in the current language (MESURES, COMPASES...), plus the gap to the control
    auto caption = [] (const String& t) { return roundToInt (GlyphArrangement::getStringWidth (swellFont (11.5f, true), t)) + 12; };
    barsLabel = rowB.removeFromLeft (caption (swell::tr ("BARS", "MESURES", "COMPASES")));
    for (auto& b : barButtons) b.setBounds (rowB.removeFromLeft (b.getButtonText().length() > 2 ? 52 : 32));
    rowB.removeFromLeft (12);
    tempoLabel = rowB.removeFromLeft (caption ("TEMPO"));
    tempoSlider.setBounds (rowB.removeFromLeft (92));
    rowB.removeFromLeft (4);
    dawTempoButton.setBounds (rowB.removeFromLeft (44));
    rowB.removeFromLeft (12);
    gridLabel = rowB.removeFromLeft (caption (swell::tr ("GRID", "GRILLE", "REJILLA")));
    gridBox.setBounds (rowB.removeFromLeft (72));
    rowB.removeFromLeft (12);
    notesLabel = rowB.removeFromLeft (caption ("NOTES"));
    notesBox.setBounds (rowB.removeFromLeft (124));
    rowB.removeFromLeft (10);
    chordsButton.setBounds (rowB);   // the rest of the row

    area.removeFromTop (6);
    rollArea = area;
    restoreButton.setBounds (rollArea.getRight() - 118, rollArea.getY() + 4, 112, 20);
    waveKey = {};
}

//==============================================================================
float CapturePanel::xForSeconds (double s) const
{
    return (float) waveArea.getX() + (float) ((s - viewStart) / jmax (1.0e-6, viewEnd - viewStart)) * (float) waveArea.getWidth();
}

double CapturePanel::secondsForX (float x) const
{
    return viewStart + (double) (x - (float) waveArea.getX()) / jmax (1, waveArea.getWidth()) * (viewEnd - viewStart);
}

void CapturePanel::fitView()
{
    const double duration = shownSource != nullptr ? shownSource->seconds() : jmax (8.0, engine.getStart() + engine.getRegionSeconds());
    if (duration <= 30.0)
    {
        viewStart = 0.0;
        viewEnd = jmax (1.0, duration);
    }
    else
    {
        const double region = engine.getRegionSeconds();
        viewStart = jmax (0.0, engine.getStart() - 1.0);
        viewEnd = jmin (duration, viewStart + jmax (20.0, region * 2.0));
    }
    waveKey = {};
}

void CapturePanel::renderWaveform()
{
    const auto key = String ((pointer_sized_int) shownSource.get()) + "/" + String (viewStart, 3) + "/" + String (viewEnd, 3)
                     + "/" + String (waveArea.getWidth()) + "x" + String (waveArea.getHeight());
    if (key == waveKey) return;
    waveKey = key;
    waveImage = Image (Image::ARGB, jmax (1, waveArea.getWidth()), jmax (1, waveArea.getHeight()), true);
    if (shownSource == nullptr || shownSource->peaks.empty()) return;

    Graphics g (waveImage);
    const auto& peaks = shownSource->peaks;
    const double blocksPerSecond = shownSource->sampleRate / CaptureEngine::blockPeaks;
    float top = 0.0f;
    for (const auto& pk : peaks) top = jmax (top, std::abs (pk.first), std::abs (pk.second));
    const float scale = top > 0.0f ? 0.95f / top : 1.0f;
    const float mid = (float) waveImage.getHeight() * 0.5f, half = (float) waveImage.getHeight() * 0.5f - 1.0f;
    g.setColour (dim.withAlpha (0.75f));
    for (int x = 0; x < waveImage.getWidth(); ++x)
    {
        const double t0 = viewStart + (double) x / waveImage.getWidth() * (viewEnd - viewStart);
        const double t1 = viewStart + (double) (x + 1) / waveImage.getWidth() * (viewEnd - viewStart);
        const int b0 = (int) (t0 * blocksPerSecond), b1 = jmax (b0 + 1, (int) (t1 * blocksPerSecond));
        if (b0 >= (int) peaks.size() || b1 <= 0) continue;
        float lo = 0.0f, hi = 0.0f;
        for (int b = jmax (0, b0); b < jmin ((int) peaks.size(), b1); ++b)
        {
            lo = jmin (lo, peaks[(size_t) b].first);
            hi = jmax (hi, peaks[(size_t) b].second);
        }
        g.drawVerticalLine (x, mid - hi * scale * half, mid - lo * scale * half + 1.0f);
    }
}

//==============================================================================
Rectangle<float> CapturePanel::noteBounds (const swell::capture::CapturedNote& n) const
{
    const auto r = gridArea();
    const float rowH = r.getHeight() / (float) (high - low + 1);
    const float perBeat = r.getWidth() / (float) jmax (1.0e-3, length);
    // On a wide range the rows get thin: a note keeps at least 4 px, centred on its row
    const float h = jmax (4.0f, rowH - 1.0f);
    const float centre = r.getBottom() - ((float) (n.pitch - low) + 0.5f) * rowH;
    return { r.getX() + (float) n.start * perBeat, centre - h * 0.5f, jmax (2.0f, (float) (n.end - n.start) * perBeat - 1.0f), h };
}

// The grid of the roll: the note names on the left, the hint line under it
Rectangle<float> CapturePanel::gridArea() const
{
    return rollArea.toFloat().withTrimmedLeft ((float) rollGutter).withTrimmedBottom (16.0f).reduced (0.0f, 4.0f);
}

int CapturePanel::noteAt (Point<float> pos) const
{
    for (int i = (int) notes.size(); --i >= 0;)
        if (noteBounds (notes[(size_t) i]).expanded (1.0f, 1.5f).contains (pos))
            return i;
    return -1;
}

void CapturePanel::paint (Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setGradientFill (ColourGradient (panel.withAlpha (0.95f), 0.0f, 0.0f, backgroundLow.withAlpha (0.95f), 0.0f, bounds.getBottom(), false));
    g.fillRoundedRectangle (bounds, 10.0f);
    g.setColour (dropHighlight ? accent : border.withAlpha (0.7f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, dropHighlight ? 2.0f : 1.0f);

    // Title, with the small bar of the theme
    g.setGradientFill (ColourGradient (accent, 0.0f, (float) titleArea.getY(), accent2, 0.0f, (float) titleArea.getBottom(), false));
    g.fillRoundedRectangle ((float) titleArea.getX(), (float) titleArea.getCentreY() - 7.0f, 3.0f, 14.0f, 1.5f);
    g.setColour (SwellColours::text);
    g.setFont (swellFont (15.0f, true));
    g.drawText ("Capture", titleArea.withTrimmedLeft (10), Justification::centredLeft);
    g.setFont (swellFont (9.5f, true));
    g.setColour (accent);
    g.drawText ("AI", titleArea.withTrimmedLeft (78).withWidth (24), Justification::centredLeft);

    // Status: what happens now, or the sample
    String status;
    Colour statusColour = dim;
    const auto rec = engine.getRecState();
    const auto state = engine.getStatus();
    if (rec == CaptureEngine::RecState::waiting)
    {
        status = swell::tr ("REC armed: starts on the next bar (DAW playing) or with the first sound",
                            "REC armé : démarre à la mesure suivante (DAW en lecture) ou au premier son",
                            "REC armado: empieza en el compás siguiente (DAW en reproducción) o con el primer sonido");
        statusColour = recRed;
    }
    else if (rec == CaptureEngine::RecState::recording)
    {
        status = swell::tr ("Recording ", "Enregistrement ", "Grabando ") + timeText (engine.getRecordedSeconds());
        statusColour = recRed;
    }
    else if (flashText.isNotEmpty())
    {
        status = flashText;
        statusColour = accent;
    }
    else if (state == CaptureEngine::Status::failed)
    {
        status = engine.getError();
        statusColour = recRed;
    }
    else if (shownSource != nullptr)
        status = shownSource->name + "   " + timeText (shownSource->seconds())
                 + (shownSource->truncated ? swell::tr ("  (first 3 minutes)", "  (3 premières minutes)", "  (primeros 3 minutos)") : String());
    else if (engine.getMissingFile().isNotEmpty())
        status = swell::tr ("Sample not found: ", "Sample introuvable : ", "Sample no encontrado: ") + engine.getMissingFile();
    g.setFont (swellFont (12.5f, true));
    g.setColour (statusColour);
    g.drawFittedText (status, statusArea, Justification::centredRight, 1);

    // Input level, next to REC
    g.setColour (track);
    g.fillRoundedRectangle (meterArea.toFloat(), 2.0f);
    const float level = jlimit (0.0f, 1.0f, std::sqrt (meter));
    g.setColour (level > 0.9f ? recRed : accent);
    g.fillRoundedRectangle (meterArea.toFloat().withTrimmedTop ((float) meterArea.getHeight() * (1.0f - level)), 2.0f);

    // Captions of the controls
    g.setFont (swellFont (11.5f, true));
    g.setColour (dim);
    g.drawText (swell::tr ("BARS", "MESURES", "COMPASES"), barsLabel.withTrimmedRight (8), Justification::centredRight);
    g.drawText ("TEMPO", tempoLabel.withTrimmedRight (8), Justification::centredRight);
    g.drawText (swell::tr ("GRID", "GRILLE", "REJILLA"), gridLabel.withTrimmedRight (8), Justification::centredRight);
    g.drawText ("NOTES", notesLabel.withTrimmedRight (8), Justification::centredRight);
    g.drawText (swell::tr ("TYPE", "TYPE", "TIPO"), kindLabel.withTrimmedRight (8), Justification::centredRight);

    //==========================================================================
    // Waveform with the selection
    const auto wave = waveArea.toFloat();
    drawSurface (g, wave, control, 7.0f, border);
    const bool busy = state == CaptureEngine::Status::decoding || state == CaptureEngine::Status::transcribing;
    if (shownSource == nullptr)
    {
        // Drop zone
        Path outline, dashed;
        outline.addRoundedRectangle (wave.reduced (4.0f), 6.0f);
        const float dashes[] { 5.0f, 4.0f };
        PathStrokeType (1.2f).createDashedStroke (dashed, outline, dashes, 2);
        g.setColour (dropHighlight ? accent : dim.withAlpha (0.5f));
        g.fillPath (dashed);
        // Two lines centred in the dashed frame, with a margin above and below
        const auto lines = waveArea.withSizeKeepingCentre (waveArea.getWidth() - 24, 28);
        g.setColour (dropHighlight ? accent : SwellColours::text);
        g.setFont (swellFont (13.0f, true));
        g.drawText (busy ? swell::tr ("Reading the audio...", "Lecture de l'audio...", "Leyendo el audio...")
                         : swell::tr ("Drop an audio file here (WAV, AIFF, MP3, FLAC)  -  or REC from the side-chain",
                                      "Dépose un fichier audio ici (WAV, AIFF, MP3, FLAC)  -  ou REC depuis le side-chain",
                                      "Suelta un archivo de audio aquí (WAV, AIFF, MP3, FLAC)  -  o REC desde el side-chain"),
                    lines.withHeight (15), Justification::centred);
        g.setFont (swellFont (11.0f));
        g.setColour (dim);
        g.drawText (honestHint(), lines.withTrimmedTop (16), Justification::centred);
    }
    else
    {
        renderWaveform();
        g.drawImageAt (waveImage, waveArea.getX(), waveArea.getY());

        const double start = engine.getStart(), seconds = engine.getRegionSeconds(), beat = 60.0 / engine.getTempo();
        const float x0 = jmax (wave.getX(), xForSeconds (start)), x1 = jmin (wave.getRight(), xForSeconds (start + seconds));
        // Darker outside the selection
        g.setColour (backgroundLow.withAlpha (0.55f));
        if (x0 > wave.getX()) g.fillRect (wave.withRight (x0));
        if (x1 < wave.getRight()) g.fillRect (wave.withLeft (x1));
        if (x1 > x0)
        {
            const auto sel = Rectangle<float> (x0, wave.getY(), x1 - x0, wave.getHeight());
            g.setColour (accent.withAlpha (0.13f));
            g.fillRect (sel);
            g.setColour (accent);
            g.fillRect (sel.withWidth (2.0f));
            g.fillRect (sel.withLeft (sel.getRight() - 2.0f));
        }
        // Beats and bars at the sample tempo, from the start of the selection
        const double firstBeat = std::ceil ((viewStart - start) / beat);
        for (double b = firstBeat; start + b * beat <= viewEnd; b += 1.0)
        {
            const float x = xForSeconds (start + b * beat);
            const bool bar = std::fmod (std::abs (b), (double) CaptureEngine::beatsPerBar) < 1.0e-6;
            g.setColour ((bar ? SwellColours::text : dim).withAlpha (bar ? 0.35f : 0.12f));
            g.drawVerticalLine (roundToInt (x), wave.getY() + (bar ? 1.0f : wave.getHeight() * 0.7f), wave.getBottom() - 1.0f);
            if (bar && b >= 0.0 && start + b * beat < start + seconds - 1.0e-6)
            {
                g.setFont (swellFont (10.0f, true));
                g.setColour (accent);
                g.drawText (String ((int) (b / CaptureEngine::beatsPerBar) + 1), roundToInt (x) + 3, (int) wave.getY() + 1, 24, 12, Justification::centredLeft);
            }
        }
        if (const double ph = engine.playhead.load(); ph >= 0.0)
        {
            g.setColour (SwellColours::text);
            g.fillRect (xForSeconds (start + ph * beat) - 0.75f, wave.getY(), 1.5f, wave.getHeight());
        }
    }

    //==========================================================================
    // Note roll of the selection
    const auto roll = rollArea.toFloat();
    g.setGradientFill (ColourGradient (backgroundLow, 0.0f, roll.getY(), control, 0.0f, roll.getBottom(), false));
    g.fillRoundedRectangle (roll, 7.0f);
    g.setColour (border);
    g.drawRoundedRectangle (roll.reduced (0.5f), 7.0f, 1.0f);

    const auto grid = gridArea();
    const float rowH = grid.getHeight() / (float) (high - low + 1);
    g.setFont (swellFont (9.5f));
    for (int p = low; p <= high; ++p)
    {
        const float y = grid.getBottom() - (float) (p - low + 1) * rowH;
        const bool black = MidiMessage::isMidiNoteBlack (p);
        if (black)
        {
            g.setColour (Colours::black.withAlpha (0.18f));
            g.fillRect (grid.getX(), y, grid.getWidth(), rowH);
        }
        if (p % 12 == 0)
        {
            g.setColour (border.withAlpha (0.6f));
            g.drawHorizontalLine (roundToInt (y + rowH), grid.getX(), grid.getRight());
            g.setColour (dim);
            g.drawText (pitchName (p), (int) roll.getX() + 3, (int) (y + rowH * 0.5f - 6.0f), rollGutter - 5, 12, Justification::centredLeft);
        }
    }
    if (length > 0.0)
    {
        const float perBeat = grid.getWidth() / (float) length;
        for (int b = 0; b <= (int) std::ceil (length); ++b)
        {
            const bool bar = b % CaptureEngine::beatsPerBar == 0;
            g.setColour (bar ? border.brighter (0.25f) : border.withAlpha (0.5f));
            g.drawVerticalLine (roundToInt (grid.getX() + (float) b * perBeat), grid.getY(), grid.getBottom());
        }
    }

    for (int i = 0; i < (int) notes.size(); ++i)
    {
        const auto& n = notes[(size_t) i];
        const auto r = noteBounds (n);
        const bool over = i == hovered;
        if (n.muted)
        {
            Path outline, dashed;
            outline.addRoundedRectangle (r.reduced (0.5f), 2.0f);
            const float dashes[] { 3.0f, 3.0f };
            PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
            g.setColour (chordKey.withAlpha (over ? 0.9f : 0.35f));
            g.fillPath (dashed);
            continue;
        }
        const float alpha = 0.45f + 0.55f * (float) n.velocity / 127.0f;
        g.setGradientFill (ColourGradient (chordKey.withAlpha (alpha), 0.0f, r.getY(), chordKey.darker (0.3f).withAlpha (alpha), 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 2.0f);
        if (over)
        {
            g.setColour (recRed);
            g.drawRoundedRectangle (r.expanded (1.0f), 2.5f, 2.0f);
        }
    }

    if (const double ph = engine.playhead.load(); ph >= 0.0 && length > 0.0)
    {
        g.setColour (SwellColours::text);
        g.fillRect (grid.getX() + (float) (ph / length) * grid.getWidth() - 0.75f, grid.getY(), 1.5f, grid.getHeight());
    }

    g.setFont (swellFont (11.5f, true));
    if (busy)
    {
        // Progress of the transcription, over the roll
        const auto box = rollArea.toFloat().withSizeKeepingCentre (jmin (420.0f, roll.getWidth() - 40.0f), 46.0f);
        g.setColour (panelLight.withAlpha (0.95f));
        g.fillRoundedRectangle (box, 8.0f);
        g.setColour (SwellColours::text);
        const float fraction = state == CaptureEngine::Status::transcribing ? engine.getProgress() : 0.0f;
        g.drawText (state == CaptureEngine::Status::decoding ? swell::tr ("Reading the audio...", "Lecture de l'audio...", "Leyendo el audio...")
                                                             : swell::tr ("Finding the notes...  ", "Recherche des notes...  ", "Buscando las notas...  ")
                                                                   + String (roundToInt (fraction * 100.0f)) + " %",
                    box.withHeight (26.0f).toNearestInt(), Justification::centred);
        const auto bar = box.reduced (16.0f, 0.0f).withTrimmedTop (30.0f).withHeight (5.0f);
        g.setColour (track);
        g.fillRoundedRectangle (bar, 2.5f);
        g.setGradientFill (themeGradient (bar));
        g.fillRoundedRectangle (bar.withWidth (jmax (5.0f, bar.getWidth() * fraction)), 2.5f);
    }
    else if (notes.empty())
    {
        g.setColour (dim);
        g.drawText (shownSource != nullptr && state == CaptureEngine::Status::ready
                        ? swell::tr ("No notes found in this selection: move it, or choose More notes.",
                                     "Aucune note trouvée dans cette sélection : déplace-la, ou choisis Plus de notes.",
                                     "No se encontraron notas en esta selección: muévela, o elige Más notas.")
                        : swell::tr ("The notes will show here, on the grid. Click a note to delete it.",
                                     "Les notes s'afficheront ici, sur la grille. Clique sur une note pour la supprimer.",
                                     "Las notas aparecerán aquí, en la rejilla. Haz clic en una nota para borrarla."),
                    rollArea, Justification::centred);
    }
    else
    {
        g.setColour (hovered >= 0 ? SwellColours::text : dim.withAlpha (0.8f));
        g.setFont (swellFont (hovered >= 0 ? 11.5f : 10.5f, hovered >= 0));
        g.drawText (hovered >= 0 ? hoverText : honestHint(), rollArea.reduced (8, 2).withTrimmedLeft (rollGutter).withTrimmedRight (restoreButton.isVisible() ? 120 : 0),
                    Justification::bottomRight);
    }
}

//==============================================================================
void CapturePanel::mouseMove (const MouseEvent& e)
{
    const int i = rollArea.contains (e.getPosition()) ? noteAt (e.position) : -1;
    if (i != hovered)
    {
        hovered = i;
        if (i >= 0)
        {
            const auto& n = notes[(size_t) i];
            hoverText = pitchName (n.pitch) + "   " + swell::tr ("beat ", "temps ", "tiempo ") + String (n.start + 1.0, 2) + "   "
                        + (n.muted ? swell::tr ("deleted, click to bring it back", "supprimée, clique pour la remettre", "borrada, haz clic para recuperarla")
                                   : swell::tr ("velocity ", "vélocité ", "velocidad ") + String (n.velocity)
                                         + swell::tr ("  -  click to delete", "  -  clic pour supprimer", "  -  clic para borrar"));
        }
        repaint();
    }
    setMouseCursor (i >= 0 ? MouseCursor::PointingHandCursor
                           : (waveArea.contains (e.getPosition()) && shownSource != nullptr ? MouseCursor::IBeamCursor : MouseCursor::NormalCursor));
}

void CapturePanel::mouseExit (const MouseEvent&)
{
    if (hovered >= 0) { hovered = -1; repaint(); }
}

void CapturePanel::mouseDown (const MouseEvent& e)
{
    if (rollArea.contains (e.getPosition()))
    {
        if (const int i = noteAt (e.position); i >= 0)
            engine.toggleNote (i);   // one undo step
        return;
    }
    if (waveArea.contains (e.getPosition()) && shownSource != nullptr)
    {
        draggingRegion = true;
        const double t = secondsForX (e.position.x);
        if (engine.getBars() == 0)
            dragAnchor = t;
        else
        {
            // Grab the selection where it was clicked, or move its start to the click
            const double start = engine.getStart();
            const bool inside = t >= start && t <= start + engine.getRegionSeconds();
            dragAnchor = inside ? t - start : 0.0;
            if (! inside) engine.setRegion (t, 0.0);
        }
    }
}

void CapturePanel::mouseDrag (const MouseEvent& e)
{
    if (! draggingRegion || e.getDistanceFromDragStart() < 3) return;
    const double t = jlimit (0.0, shownSource != nullptr ? shownSource->seconds() : 0.0, secondsForX (e.position.x));
    if (engine.getBars() == 0) engine.setRegion (jmin (dragAnchor, t), jmax (dragAnchor, t));
    else engine.setRegion (t - dragAnchor, 0.0);
}

void CapturePanel::mouseUp (const MouseEvent&)
{
    draggingRegion = false;
}

void CapturePanel::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    if (! waveArea.contains (e.getPosition()) || shownSource == nullptr) return;
    const double duration = shownSource->seconds(), span = viewEnd - viewStart;
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        // Zoom around the mouse
        const double at = secondsForX (e.position.x);
        const double next = jlimit (0.5, jmax (0.5, duration), span * (w.deltaY > 0 ? 0.8 : 1.25));
        viewStart = at - (at - viewStart) * next / span;
        viewEnd = viewStart + next;
    }
    else
    {
        const double shift = -(std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * span * 0.5;
        viewStart += shift;
        viewEnd += shift;
    }
    if (viewStart < 0.0) { viewEnd -= viewStart; viewStart = 0.0; }
    if (viewEnd > duration) { viewStart = jmax (0.0, viewStart - (viewEnd - duration)); viewEnd = duration; }
    repaint();
}

//==============================================================================
void CapturePanel::DragButton::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    Path shape;
    shape.addRoundedRectangle (r.reduced (1.0f), 7.0f);
    // Sober: graphite with a theme outline (the progression's DRAG MIDI below stays the filled one)
    const bool over = isMouseOverOrDragging() && isEnabled();
    const float alpha = isEnabled() ? 1.0f : 0.35f;
    g.setColour ((over ? triadPad.brighter (0.12f) : triadPad).withMultipliedAlpha (alpha));
    g.fillPath (shape);
    g.setColour (accent.withAlpha ((over ? 0.95f : 0.6f) * alpha));
    g.strokePath (shape, PathStrokeType (over ? 1.6f : 1.2f));
    g.setColour (accent.withAlpha (alpha));
    g.setFont (swellFont (13.0f, true));
    g.drawFittedText (swell::tr ("DRAG MIDI", "GLISSER MIDI", "ARRASTRAR MIDI") + String::fromUTF8 (" \xe2\x86\x93"),
                      r.toNearestInt().reduced (6, 0), Justification::centred, 1);
}

void CapturePanel::DragButton::mouseDrag (const MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 5 || ! isEnabled()) return;
    dragging = true;
    const auto file = panel.engine.exportMidi (SwellChordMotionProcessor::getExportFolder());
    if (file.existsAsFile())
        DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
    else
        panel.flash (swell::tr ("Could not write the MIDI file in Documents/Swell Chord Motion.",
                                "Impossible d'écrire le fichier MIDI dans Documents/Swell Chord Motion.",
                                "No se pudo escribir el archivo MIDI en Documentos/Swell Chord Motion."));
}

void CapturePanel::DragButton::mouseUp (const MouseEvent&)
{
    if (! dragging && isEnabled())
    {
        // A click shows the file
        const auto file = panel.engine.exportMidi (SwellChordMotionProcessor::getExportFolder());
        if (file.existsAsFile()) file.revealToUser();
    }
    dragging = false;
}
