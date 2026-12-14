#include "PluginEditor.h"
#include "SwellLink.h"
#include "DisplayNames.h"
#include <map>

using namespace juce;
using namespace SwellColours;

namespace
{
String describe (const ChordEngine::ChordItem& c)
{
    StringArray iv;
    for (int i : c.intervals)
        iv.add (String (i));
    return "chord:" + String (c.root) + ":" + iv.joinIntoString (",") + ":" + String (c.beats) + ":" + c.symbol;
}

std::optional<ChordEngine::ChordItem> parseChord (const String& description)
{
    const auto parts = StringArray::fromTokens (description, ":", {});
    if ((parts.size() != 4 && parts.size() != 5) || parts[0] != "chord")
        return std::nullopt;

    ChordEngine::ChordItem c;
    c.root = parts[1].getIntValue();
    c.beats = parts[3].getIntValue();
    if (parts.size() == 5) c.symbol = parts[4];
    for (const auto& s : StringArray::fromTokens (parts[2], ",", {}))
        c.intervals.push_back (s.getIntValue());
    return c;
}
void showExportError()
{
    AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, swell::tr ("MIDI export", "Export MIDI", "Exportación MIDI"),
                                      swell::tr ("Could not write the MIDI file in Documents/Swell Chord Motion.",
                                                 "Impossible d'écrire le fichier MIDI dans Documents/Swell Chord Motion.",
                                                 "No se pudo escribir el archivo MIDI en Documentos/Swell Chord Motion."));
}

String idleHint()
{
    return swell::tr ("Scroll for later beats  -  Point to a note for velocity",
                      "Fais défiler pour les temps suivants  -  Survole une note pour sa vélocité",
                      "Desplázate para ver los tiempos siguientes  -  Pasa sobre una nota para ver su velocidad");
}
} // namespace

//==============================================================================
void ChordPreview::start (const ChordEngine::ChordItem& chord)
{
    proc.startPreview (chord);
    held = true;
}

void ChordPreview::stop()
{
    if (held)
        proc.stopPreview();
    held = false;
}

//==============================================================================
void PaletteCell::setChord (std::optional<ChordEngine::ChordItem> c, const String& chordName, const String& chordDegree)
{
    release();
    chord = std::move (c);
    name = chordName;
    degree = chordDegree;
    setTitle (name);
    setMouseCursor (chord ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
    repaint();
}

void PaletteCell::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    if (! chord)
    {
        // No chord of this kind in the scale: a quiet gap, not a button
        g.setColour (control.withAlpha (0.45f));
        g.fillRoundedRectangle (r, 5.0f);
        return;
    }
    const auto face = pressed ? activePad : (bold ? triadPad : pad);
    g.setColour (isMouseOver() ? face.brighter (0.09f) : face);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (pressed ? accent : (bold ? border.brighter (0.12f) : border.withAlpha (0.60f)));
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
    g.setColour (pressed ? background : (bold ? text : dim.brighter (0.16f)));
    g.setFont (swellFont (bold ? 19.0f : 16.0f, bold));
    g.drawFittedText (name, getLocalBounds().reduced (2, 0), Justification::centred, 1);
    if (degree.isNotEmpty())
    {
        g.setColour (pressed ? background.withAlpha (0.7f) : dim.withAlpha (0.75f));
        g.setFont (swellFont (10.5f, true));
        g.drawText (degree, getLocalBounds().reduced (7, 4), Justification::topLeft);
    }
}

void PaletteCell::mouseDown (const MouseEvent&)
{
    if (! chord)
        return;

    if (onPress) onPress (this);
    if (pressed && hold) { release(); return; }
    pressed = true;
    preview.start (*chord);
    repaint();
}

void PaletteCell::mouseUp (const MouseEvent&)
{
    if (! hold) release();
}

void PaletteCell::release()
{
    pressed = false;
    preview.stop();
    repaint();
}

void PaletteCell::mouseDrag (const MouseEvent& e)
{
    if (! chord || e.getDistanceFromDragStart() < 6)
        return;

    if (auto* container = DragAndDropContainer::findParentDragContainerFor (this))
    {
        if (! container->isDragAndDropActive())
        {
            preview.stop();
            pressed = false;
            repaint();
            container->startDragging (describe (*chord), this);
        }
    }
}

void PaletteCell::mouseDoubleClick (const MouseEvent&)
{
    if (chord && onAdd)
        onAdd (*chord);
}

//==============================================================================
ProgressionLane::ProgressionLane (SwellChordMotionProcessor& p) : proc (p), preview (p)
{
    setWantsKeyboardFocus (true);
    refresh();
    if (! items.empty()) selected = 0;
}

void ProgressionLane::refresh()
{
    items = proc.getProgression();
    if (selected >= (int) items.size())
        select (-1);
    repaint();
}

void ProgressionLane::setPlaying (int index)
{
    if (index != playing)
    {
        playing = index;
        repaint();
    }
}

float ProgressionLane::pixelsPerBeat() const
{
    const float total = (float) jmax (16.0, ChordEngine::totalBeats (items));
    return ((float) getWidth() - 8.0f) / (total + 4.0f);
}

Rectangle<float> ProgressionLane::blockBounds (int index) const
{
    const float ppb = pixelsPerBeat();
    float x = 4.0f;
    for (int i = 0; i < index; ++i)
        x += (float) items[(size_t) i].beats * ppb;
    return { x, 4.0f, jmax (0.5f, (float) items[(size_t) index].beats * ppb - 3.0f), (float) getHeight() - 8.0f };
}

int ProgressionLane::blockAt (Point<float> pos) const
{
    for (int i = 0; i < (int) items.size(); ++i)
        if (blockBounds (i).contains (pos))
            return i;
    return -1;
}

int ProgressionLane::insertIndexFor (float x) const
{
    for (int i = 0; i < (int) items.size(); ++i)
        if (x < blockBounds (i).getCentreX())
            return i;
    return (int) items.size();
}

void ProgressionLane::select (int index)
{
    if (index != selected)
    {
        selected = index;
        repaint();
        if (onSelectionChanged)
            onSelectionChanged();
    }
}

void ProgressionLane::paint (Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (control);
    g.fillRoundedRectangle (b, 8.0f);
    g.setColour (border);
    g.drawRoundedRectangle (b.reduced (0.5f), 8.0f, 1.0f);

    if (items.empty())
    {
        g.setColour (dim);
        g.setFont (swellFont (13.0f));
        g.drawText (swell::tr ("Drag chords here (or double-click a chord)",
                               "Glisse des accords ici (ou double-clique sur un accord)",
                               "Arrastra acordes aquí (o haz doble clic en un acorde)"), b, Justification::centred);
    }

    for (int i = 0; i < (int) items.size(); ++i)
    {
        const auto r = blockBounds (i);
        const bool atCursor = i == (playing >= 0 ? playing : selected);

        g.setColour (atCursor ? SwellColours::cursor : triadPad);
        g.fillRoundedRectangle (r, 5.0f);

        // One tick per beat along the bottom edge
        g.setColour (atCursor ? background.withAlpha (0.42f) : accent.withAlpha (0.5f));
        const float ppb = pixelsPerBeat();
        for (int beat = 1; beat < items[(size_t) i].beats; ++beat)
            g.fillRect (r.getX() + (float) beat * ppb - 0.5f, r.getBottom() - 7.0f, 1.0f, 5.0f);

        const auto& chord = items[(size_t) i];
        g.setColour (atCursor ? background : text);
        g.setFont (swellFont (17.0f, atCursor));
        g.drawFittedText (proc.chordName (chord), r.toNearestInt().reduced (2, 0), Justification::centred, 1);

        // Degree in the key, and the chord's own inversion / octave
        const auto v = proc.getVoicing();
        String tag = ChordEngine::romanNumeral (chord, v.key, v.scale);
        if (chord.inversion > 0) tag << "  " << String (chord.inversion) << swell::tr ("inv", "renv", "inv");
        if (chord.octave != 0) tag << "  " << (chord.octave > 0 ? "+8va" : "-8va");
        if (tag.isNotEmpty() && r.getWidth() > 34.0f)
        {
            g.setColour (atCursor ? background.withAlpha (0.7f) : dim.withAlpha (0.8f));
            g.setFont (swellFont (10.5f, true));
            g.drawText (tag, r.toNearestInt().reduced (7, 4), Justification::topLeft);
        }
    }

    if (insertMarker >= 0)
    {
        const float x = insertMarker < (int) items.size() ? blockBounds (insertMarker).getX() - 2.0f
                                                          : (items.empty() ? 8.0f : blockBounds ((int) items.size() - 1).getRight() + 1.0f);
        g.setColour (text);
        g.fillRoundedRectangle (x - 1.5f, 4.0f, 3.0f, b.getHeight() - 8.0f, 1.5f);
    }
}

void ProgressionLane::mouseDown (const MouseEvent& e)
{
    grabKeyboardFocus();
    const int index = blockAt (e.position);
    select (index);

    if (index < 0)
        return;

    if (e.mods.isPopupMenu())
        showMenu (index);
    else
        preview.start (items[(size_t) index]);
}

void ProgressionLane::mouseUp (const MouseEvent&)
{
    preview.stop();
}

void ProgressionLane::mouseDrag (const MouseEvent& e)
{
    if (selected < 0 || e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 6)
        return;

    if (auto* container = DragAndDropContainer::findParentDragContainerFor (this))
    {
        if (! container->isDragAndDropActive())
        {
            preview.stop();
            container->startDragging ("move:" + String (selected), this);
        }
    }
}

bool ProgressionLane::keyPressed (const KeyPress& key)
{
    const auto mods = key.getModifiers();
    const int code = key.getKeyCode();
    if (mods.isCommandDown() && (code == 'Z' || code == 'z'))
    {
        if (mods.isShiftDown()) proc.undoManager.redo(); else proc.undoManager.undo();
        return true;
    }
    if (mods.isCommandDown() && (code == 'Y' || code == 'y')) { proc.undoManager.redo(); return true; }
    if (selected < 0 || selected >= (int) items.size())
        return false;   // anything else goes to the DAW (space bar, transport keys...)
    if (code == KeyPress::deleteKey || code == KeyPress::backspaceKey) { proc.removeChord (selected); return true; }
    if (mods.isCommandDown() && (code == 'D' || code == 'd')) { proc.insertChord (items[(size_t) selected], selected + 1); return true; }
    if (code == KeyPress::leftKey && selected > 0) { select (selected - 1); return true; }
    if (code == KeyPress::rightKey && selected + 1 < (int) items.size()) { select (selected + 1); return true; }
    return false;
}

void ProgressionLane::showMenu (int index)
{
    PopupMenu durations;
    for (int beats : { 1, 2, 3, 4, 6, 8, 12, 16 })
        durations.addItem (100 + beats, String (beats) + (beats == 1 ? swell::tr (" beat", " temps", " tiempo") : swell::tr (" beats", " temps", " tiempos")), true, items[(size_t) index].beats == beats);

    const auto v = proc.getVoicing();
    const auto& chord = items[(size_t) index];
    PopupMenu roots;
    for (int pitch = 0; pitch < 12; ++pitch)
        roots.addItem (200 + pitch, ChordEngine::noteName (pitch, v.key, v.scale), true, chord.root == pitch);

    PopupMenu menu;
    menu.addSubMenu (swell::tr ("Root", "Fondamentale", "Fundamental"), roots);
    PopupMenu types;
    for (const String family : { "Major", "Minor", "Diminished", "Suspended", "Power" })
    {
        PopupMenu group;
        int id = 300;
        for (const auto& q : ChordEngine::qualities())
        {
            if (q.group != nullptr && family == q.group)
                group.addItem (id, DisplayNames::chordFamily (q.menuLabel), true, chord.intervals == q.intervals
                               && (chord.symbol.isEmpty() || chord.symbol == q.suffix));
            ++id;
        }
        types.addSubMenu (DisplayNames::chordFamily (family), group);
    }
    menu.addSubMenu (swell::tr ("Chord type", "Type d'accord", "Tipo de acorde"), types);
    menu.addSubMenu (swell::tr ("Duration", "Durée", "Duración"), durations);
    PopupMenu inversions;
    inversions.addItem (400, swell::tr ("As voiced", "Comme le voicing", "Como el voicing"), true, chord.inversion == 0);
    for (int inv = 1; inv <= 3; ++inv)
        inversions.addItem (400 + inv, String (inv) + swell::tr (inv == 1 ? "st inversion" : inv == 2 ? "nd inversion" : "rd inversion",
                                                                inv == 1 ? "er renversement" : "e renversement",
                                                                ".\xc2\xaa inversi\xc3\xb3n"), true, chord.inversion == inv);
    menu.addSubMenu (swell::tr ("Inversion", "Renversement", "Inversi\xc3\xb3n"), inversions);
    PopupMenu octaves;
    octaves.addItem (500, swell::tr ("Octave down", "Octave en dessous", "Octava abajo"), true, chord.octave == -1);
    octaves.addItem (501, swell::tr ("Normal", "Normale", "Normal"), true, chord.octave == 0);
    octaves.addItem (502, swell::tr ("Octave up", "Octave au-dessus", "Octava arriba"), true, chord.octave == 1);
    menu.addSubMenu (swell::tr ("Octave", "Octave", "Octava"), octaves);
    menu.addItem (1, swell::tr ("Duplicate", "Dupliquer", "Duplicar"));
    menu.addItem (2, swell::tr ("Delete", "Supprimer", "Eliminar"));

    menu.showMenuAsync (PopupMenu::Options(), [this, index, safe = Component::SafePointer<ProgressionLane> (this)] (int result)
    {
        if (safe == nullptr || index >= (int) items.size())
            return;

        if (result == 1)
            proc.insertChord (items[(size_t) index], index + 1);
        else if (result == 2)
            proc.removeChord (index);
        else if (result >= 400 && result <= 403)
        {
            auto chordToEdit = items[(size_t) index];
            chordToEdit.inversion = result - 400;
            proc.replaceChord (index, chordToEdit);
        }
        else if (result >= 500 && result <= 502)
        {
            auto chordToEdit = items[(size_t) index];
            chordToEdit.octave = result - 501;
            proc.replaceChord (index, chordToEdit);
        }
        else if (isPositiveAndBelow (result - 300, (int) ChordEngine::qualities().size()))
        {
            auto chordToEdit = items[(size_t) index];
            const auto& quality = ChordEngine::qualities()[(size_t) result - 300];
            chordToEdit.intervals = quality.intervals;
            chordToEdit.symbol = quality.suffix;
            proc.replaceChord (index, chordToEdit);
        }
        else if (isPositiveAndBelow (result - 200, 12))
        {
            auto chordToEdit = items[(size_t) index];
            chordToEdit.root = result - 200;
            proc.replaceChord (index, chordToEdit);
        }
        else if (result > 100)
            proc.setChordBeats (index, result - 100);
    });
}

bool ProgressionLane::isInterestedInDragSource (const SourceDetails& details)
{
    const auto desc = details.description.toString();
    return desc.startsWith ("chord:") || desc.startsWith ("move:");
}

void ProgressionLane::itemDragMove (const SourceDetails& details)
{
    const int marker = insertIndexFor ((float) details.localPosition.x);
    if (marker != insertMarker)
    {
        insertMarker = marker;
        repaint();
    }
}

void ProgressionLane::itemDragExit (const SourceDetails&)
{
    insertMarker = -1;
    repaint();
}

void ProgressionLane::itemDropped (const SourceDetails& details)
{
    const int index = insertIndexFor ((float) details.localPosition.x);
    const auto desc = details.description.toString();
    insertMarker = -1;

    if (auto chord = parseChord (desc))
    {
        proc.insertChord (*chord, index);
        refresh();
        select (index);
    }
    else if (desc.startsWith ("move:"))
    {
        const int from = desc.fromFirstOccurrenceOf (":", false, false).getIntValue();
        proc.moveChord (from, index);
        refresh();
        select (index > from ? index - 1 : index);
    }
    repaint();
}

//==============================================================================
void MidiDragButton::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (isMouseOverOrDragging() ? orange.brighter (0.12f) : orange);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (accent.withAlpha (0.82f));
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
    g.setColour (background);
    g.setFont (swellFont (13.0f, true));
    using Content = SwellChordMotionProcessor::MidiContent;
    const auto content = proc.getDragContent();
    const auto label = content == Content::chordsOnly ? swell::tr ("DRAG CHORDS", "GLISSER ACCORDS", "ARRASTRAR ACORDES")
                     : content == Content::bassOnly   ? swell::tr ("DRAG BASS", "GLISSER BASSE", "ARRASTRAR BAJO")
                     : content == Content::twoTracks  ? swell::tr ("DRAG 2 TRACKS", "GLISSER 2 PISTES", "ARRASTRAR 2 PISTAS")
                                                      : swell::tr ("DRAG MIDI", "GLISSER MIDI", "ARRASTRAR MIDI");
    g.drawFittedText (label + String::fromUTF8 (" \xe2\x86\x93"), r.toNearestInt().reduced (6, 0), Justification::centred, 1);
}

void MidiDragButton::mouseDrag (const MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 5)
        return;

    dragging = true;
    const auto file = proc.exportMidiFile();
    if (file.existsAsFile())
        DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
    else
        showExportError();
}

void MidiDragButton::mouseUp (const MouseEvent&)
{
    if (! dragging)
    {
        auto file = proc.exportMidiFile();
        if (file.existsAsFile()) file.revealToUser();
        else showExportError();
    }
    dragging = false;
}

//==============================================================================
void ChordKeyboard::drawWhiteNote (int pitch, Graphics& g, Rectangle<float> area, bool down, bool over,
                                   Colour lineColour, Colour textColour)
{
    if (down)
    {
        g.setColour (notes.isNoteOn (2, pitch) ? bassKey : chordKey);
        g.fillRect (area);
    }
    MidiKeyboardComponent::drawWhiteNote (pitch, g, area, false, over && ! down, lineColour, textColour);
}

void ChordKeyboard::drawBlackNote (int pitch, Graphics& g, Rectangle<float> area, bool down, bool over, Colour)
{
    g.setColour (down ? (notes.isNoteOn (2, pitch) ? bassKey.darker (0.2f) : chordKey.darker (0.2f))
                      : (over ? Colour (0xff222222) : Colours::black));
    g.fillRect (area);
}

void ResultRoll::refresh()
{
    String stamp = String (proc.progressionVersion.load());
    for (const auto* id : { "key", "scale", "style", "arp", "arpStep", "arpMirror", "velocity", "chordRange", "bassRange", "voicing", "humanize", "strum" })
        stamp += "/" + String (proc.getChoice (id));
    if (stamp == signature) return;
    signature = stamp;
    notes.clear();
    low = 127;
    high = 0;
    length = 0;
    MemoryOutputStream bytes;
    if (proc.writeMidiTo (bytes))
    {
        MemoryInputStream stream (bytes.getData(), bytes.getDataSize(), false);
        MidiFile midi;
        if (midi.readFrom (stream) && midi.getNumTracks() > 0)
        {
            auto* track = midi.getTrack (0);
            const double ppq = midi.getTimeFormat();
            length = track->getEndTime() / ppq;
            for (auto* evt : *track)
            {
                const auto& msg = evt->message;
                if (! msg.isNoteOn() || evt->noteOffObject == nullptr) continue;
                const int pitch = msg.getNoteNumber();
                notes.push_back ({ msg.getTimeStamp() / ppq, evt->noteOffObject->message.getTimeStamp() / ppq,
                                   pitch, msg.getVelocity(), msg.getChannel() });
                low = jmin (low, pitch);
                high = jmax (high, pitch);
            }
        }
    }
    low = jlimit (0, 125, low - 1);
    high = jlimit (low + 1, 127, high + 1);
    offset = jlimit (0.0, jmax (0.0, length - 4.0), offset);
    selection = idleHint();
    if (getParentComponent()) getParentComponent()->repaint();
    repaint();
}

Rectangle<float> ResultRoll::boundsFor (const Note& note) const
{
    const float w = (float) (getWidth() - 38) / (float) (high - low + 1);
    const float h = (float) getHeight() / 4.0f;
    return { 38.0f + (float) (note.pitch - low) * w, (float) (note.start - offset) * h,
             jmax (1.0f, w - 1.0f), jmax (2.0f, (float) (note.end - note.start) * h - 1.0f) };
}

void ResultRoll::paint (Graphics& g)
{
    g.fillAll (control);
    g.setColour (border);
    const float w = (float) (getWidth() - 38) / (float) (high - low + 1);
    for (int p = low; p <= high; ++p)
        g.drawVerticalLine (roundToInt (38.0f + (float) (p - low) * w), 0, (float) getHeight());
    g.setFont (swellFont (12.0f));
    for (int beat = (int) std::ceil (offset); beat < offset + 4; ++beat)
    {
        const int y = roundToInt ((beat - offset) * getHeight() / 4.0);
        g.setColour (border);
        g.drawHorizontalLine (y, 0, (float) getWidth());
        g.setColour (dim);
        g.drawText (String (beat + 1), 4, y + 2, 28, 16, Justification::centredLeft);
    }
    g.setFont (swellFont (11.0f, true));
    const auto voicing = proc.getVoicing();
    for (const auto& note : notes)
    {
        auto r = boundsFor (note);
        if (r.getBottom() <= 0 || r.getY() >= (float) getHeight()) continue;
        const Colour ink = note.channel == 1 ? chordKey : bassKey;
        g.setColour (ink.withAlpha (0.35f + 0.6f * (float) note.velocity / 127.0f));
        g.fillRect (r);
        g.setColour (Colours::black);
        g.drawFittedText (ChordEngine::noteName (note.pitch, voicing.key, voicing.scale),
                          r.toNearestInt().withHeight (jmin (14, (int) r.getHeight())), Justification::centred, 1);
    }
}

void ResultRoll::mouseMove (const MouseEvent& e)
{
    for (const auto& note : notes)
        if (boundsFor (note).contains (e.position))
        {
            const auto v = proc.getVoicing();
            selection = (note.channel == 1 ? swell::tr ("Chord", "Accord", "Acorde") : swell::tr ("Bass", "Basse", "Bajo")) + "   "
                        + ChordEngine::noteName (note.pitch, v.key, v.scale) + String (note.pitch / 12 - 1)
                        + "   -   " + swell::tr ("Velocity ", "Vélocité ", "Velocidad ") + String (note.velocity);
            getParentComponent()->repaint();
            return;
        }
    mouseExit (e);
}

void ResultRoll::mouseExit (const MouseEvent&)
{
    selection = idleHint();
    if (getParentComponent()) getParentComponent()->repaint();
}

void ResultRoll::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& wheel)
{
    offset = jlimit (0.0, jmax (0.0, length - 4.0), offset - 3.0 * wheel.deltaY);
    mouseMove (e);
    repaint();
}

//==============================================================================
SwellChordMotionEditor::SwellChordMotionEditor (SwellChordMotionProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      keyboard (p.keyboardState),
      resultRoll (p), lane (p), midiButton (p)
{
    setLookAndFeel (&lnf);

    playButton.setColour (TextButton::buttonColourId, triadPad);
    playButton.setColour (TextButton::buttonOnColourId, orange);
    playButton.setColour (TextButton::textColourOnId, background);
    playButton.setClickingTogglesState (true);
    addAndMakeVisible (playButton);
    playAttachment = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "play", playButton);

    undoButton.onClick = [this] { proc.undoManager.undo(); };
    redoButton.onClick = [this] { proc.undoManager.redo(); };
    addAndMakeVisible (undoButton);
    addAndMakeVisible (redoButton);

    setupCaption (volLabel, "VOL");
    setupCaption (instrLabel, "INSTR");
    setupCaption (styleLabel, swell::tr ("STYLE", "STYLE", "ESTILO"));
    setupCaption (scaleLabel, swell::tr ("SCALE", "GAMME", "ESCALA"));
    setupCaption (effectLabel, "FX");
    setupCaption (bpmLabel, "TEMPO");
    setupCaption (arpLabel, "ARP");
    setupCaption (arpStepLabel, swell::tr ("STEP", "PAS", "PASO"));

    setupCaption (velocityLabel, swell::tr ("VEL", "VÉL", "VEL"));
    setupBar (velocitySlider, "velocity");
    velocitySlider.setTooltip (swell::tr ("MIDI note velocity (1-127), used for playback and drag-and-drop",
                                          "Vélocité des notes MIDI (1-127), pour la lecture et le glisser-déposer",
                                          "Velocidad de las notas MIDI (1-127), para la reproducción y el arrastrar y soltar"));
    setupBar (volSlider, "vol");
    setupBar (bpmSlider, "bpm");
    hostBpmDisplay.setFont (swellFont (15.0f, true));
    hostBpmDisplay.setColour (Label::textColourId, background);
    hostBpmDisplay.setColour (Label::backgroundColourId, orange);
    hostBpmDisplay.setJustificationType (Justification::centred);
    hostBpmDisplay.setTooltip (swell::tr ("Tempo synced to the DAW", "Tempo synchronisé sur le DAW", "Tempo sincronizado con el DAW"));
    addChildComponent (hostBpmDisplay);
    setupCombo (instrBox, DisplayNames::instrumentNames(), "instr");
    setupCombo (styleBox, DisplayNames::styleNames(), "style");
    styleBox.onChange = [this]
    {
        // Like OneMotion, a style can come with its own tempo (when the DAW does not drive it)
        const int tempo = ChordEngine::styleDef (styleBox.getSelectedItemIndex()).tempo;
        if (tempo > 0 && ! proc.hostSynced.load())
            if (auto* p = proc.apvts.getParameter ("bpm"))
                p->setValueNotifyingHost (p->convertTo0to1 ((float) tempo));
    };
    setupCombo (keyBox, ChordEngine::keyNames, "key");
    setupCombo (scaleBox, DisplayNames::scaleNames(), "scale");
    setupCombo (effectBox, DisplayNames::effectNames(), "effect");
    setupCombo (arpBox, DisplayNames::arpNames(), "arp");
    setupCombo (arpStepBox, ChordEngine::arpStepNames, "arpStep");
    arpBox.setTooltip (swell::tr ("Arpeggio pattern: 1 = lowest chord note, x = rest. Replaces the chord part of the style, keeps its bass",
                                  "Motif d'arpège : 1 = note la plus grave de l'accord, x = silence. Remplace la partie accords du style, garde sa basse",
                                  "Patrón de arpegio: 1 = nota más grave del acorde, x = silencio. Sustituye la parte de acordes del estilo y mantiene su bajo"));
    arpStepBox.setTooltip (swell::tr ("Length of each arpeggio step", "Durée de chaque pas d'arpège", "Duración de cada paso del arpegio"));

    arpMirrorButton.setClickingTogglesState (true);
    arpMirrorButton.setTooltip (swell::tr ("Count the notes from the top of the chord down", "Compte les notes du haut de l'accord vers le bas", "Cuenta las notas desde la parte alta del acorde hacia abajo"));
    addAndMakeVisible (arpMirrorButton);
    arpMirrorAttachment = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "arpMirror", arpMirrorButton);

    followHostButton.setClickingTogglesState (true);
    followHostButton.setTooltip (swell::tr ("On: the progression plays when the DAW plays. Off: it plays only with PLAY, at the DAW tempo",
                                            "Allumé : la progression joue quand le DAW joue. Éteint : elle joue seulement avec PLAY, au tempo du DAW",
                                            "Encendido: la progresión suena cuando el DAW reproduce. Apagado: solo suena con PLAY, al tempo del DAW"));
    if (proc.wrapperType == AudioProcessor::wrapperType_Standalone)
        addChildComponent (followHostButton);
    else
        addAndMakeVisible (followHostButton);
    followHostAttachment = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "followHost", followHostButton);

    presetsButton.onClick = [this] { showPresets(); };
    presetsButton.setTooltip (swell::tr ("Ready-made progressions in your key, and your own presets",
                                         "Des progressions toutes prêtes dans ta tonalité, et tes propres presets",
                                         "Progresiones listas en tu tonalidad, y tus propios presets"));
    addAndMakeVisible (presetsButton);

    setupCaption (voicingLabel, "VOICING");
    setupCombo (voicingBox, DisplayNames::voiceModeNames(), "voicing");
    voicingBox.setTooltip (swell::tr ("Close: the reference voicing. Smooth: each chord takes the inversion closest to the previous one. "
                                      "Open: spread voicing. Guitar: chord shapes of a guitar in standard tuning (try the Guitar arpeggios)",
                                      "Serré : le voicing de référence. Enchaîné : chaque accord prend le renversement le plus proche du précédent. "
                                      "Ouvert : voicing écarté. Guitare : formes d'accords d'une guitare accordée normalement (essaie les arpèges Guitare)",
                                      "Cerrado: el voicing de referencia. Enlazado: cada acorde toma la inversión más cercana a la anterior. "
                                      "Abierto: voicing separado. Guitarra: formas de acordes de una guitarra con afinación estándar (prueba los arpegios Guitarra)"));
    setupCaption (humanizeLabel, swell::tr ("HUMAN", "HUMAIN", "HUMANO"));
    setupBar (humanizeSlider, "humanize");
    humanizeSlider.setTooltip (swell::tr ("Small timing and velocity variations, like a real player",
                                          "Petites variations de placement et de vélocité, comme un vrai musicien",
                                          "Pequeñas variaciones de tiempo y velocidad, como un músico real"));
    setupCaption (strumLabel, "STRUM");
    setupBar (strumSlider, "strum");
    strumSlider.setTooltip (swell::tr ("Plays the chord notes one after the other, low to high, like a strummed guitar",
                                       "Joue les notes de l'accord l'une après l'autre, du grave à l'aigu, comme une guitare grattée",
                                       "Toca las notas del acorde una tras otra, de grave a agudo, como una guitarra rasgueada"));

    dragContentButton.onClick = [this] { showDragContent(); };
    dragContentButton.setTooltip (swell::tr ("What DRAG MIDI drops: chords and bass, two tracks, chords only or bass only",
                                             "Ce que GLISSER MIDI dépose : accords et basse, deux pistes, accords seuls ou basse seule",
                                             "Lo que suelta ARRASTRAR MIDI: acordes y bajo, dos pistas, solo acordes o solo bajo"));
    addAndMakeVisible (dragContentButton);

    rangesButton.onClick = [this] { showRanges(); };
    rangesButton.setTooltip (swell::tr ("Set the starting notes of the bass and chord ranges", "Règle les notes de départ des registres de basse et d'accords", "Ajusta las notas iniciales de los registros de bajo y de acordes"));
    for (auto* button : { &chordsTab, &resultTab, &holdButton, &rangesButton })
        addAndMakeVisible (button);
    chordsTab.onClick = [this] { showResult (false); };
    resultTab.onClick = [this] { showResult (true); };
    chordsTab.setToggleState (true, dontSendNotification);
    holdButton.setClickingTogglesState (true);
    holdButton.setTooltip (swell::tr ("Keep the palette chord sounding after releasing the mouse", "Laisse sonner l'accord de la palette après avoir relâché la souris", "Mantiene sonando el acorde de la paleta al soltar el ratón"));
    holdButton.onClick = [this]
    {
        for (auto& cell : cells)
        {
            cell->release();
            cell->hold = holdButton.getToggleState();
        }
    };
    addChildComponent (resultRoll);

    swellKeyButton.onClick = [this] { useSwellKey(); };
    addAndMakeVisible (swellKeyButton);

    keyboard.setAvailableRange (24, 96);
    keyboard.setScrollButtonsVisible (false);
    keyboard.setOctaveForMiddleC (4);
    keyboard.setColour (MidiKeyboardComponent::whiteNoteColourId, Colour (0xffeeedef));
    keyboard.setColour (MidiKeyboardComponent::blackNoteColourId, background);
    keyboard.setColour (MidiKeyboardComponent::keySeparatorLineColourId, Colour (0xff8c8d94));
    keyboard.setColour (MidiKeyboardComponent::mouseOverKeyOverlayColourId, accent.withAlpha (0.3f));
    keyboard.setColour (MidiKeyboardComponent::shadowColourId, Colours::transparentBlack);
    keyboard.setColour (MidiKeyboardComponent::textLabelColourId, Colour (0xff6b6c72));
    addAndMakeVisible (keyboard);

    for (int row = 0; row < 4; ++row)
    {
        for (int degree = 0; degree < 7; ++degree)
        {
            auto cell = std::make_unique<PaletteCell> (proc, row == 1);
            cell->onPress = [this] (PaletteCell* pressedCell)
            {
                for (auto& other : cells) if (other.get() != pressedCell) other->release();
            };
            cell->onAdd = [this] (const ChordEngine::ChordItem& c) { proc.insertChord (c, -1); };
            addAndMakeVisible (*cell);
            cells.push_back (std::move (cell));
        }
    }

    shorterButton.onClick = [this]
    {
        const auto prog = proc.getProgression();
        if (isPositiveAndBelow (lane.getSelected(), (int) prog.size()))
            proc.setChordBeats (lane.getSelected(), prog[(size_t) lane.getSelected()].beats - 1);
    };
    longerButton.onClick = [this]
    {
        const auto prog = proc.getProgression();
        if (isPositiveAndBelow (lane.getSelected(), (int) prog.size()))
            proc.setChordBeats (lane.getSelected(), prog[(size_t) lane.getSelected()].beats + 1);
    };
    editButton.onClick = [this] { lane.editSelected(); };
    deleteButton.onClick = [this] { if (lane.getSelected() >= 0) proc.removeChord (lane.getSelected()); };
    clearButton.onClick = [this] { proc.clearProgression(); };

    for (auto* b : { &editButton, &shorterButton, &longerButton, &deleteButton, &clearButton })
        addAndMakeVisible (b);

    lane.onSelectionChanged = [this] { updateEditButtons(); };
    addAndMakeVisible (lane);
    addAndMakeVisible (midiButton);

    // Everything goes in a content component laid out at 1000 x 610 and scaled to the window.
    // The tooltip window stays outside (it places itself on screen).
    for (auto* child : Array<Component*> (getChildren()))
        if (child != &tooltipWindow)
        {
            removeChildComponent (child);
            content.addChildComponent (child);
        }
    content.painter = [this] (Graphics& g) { paintContent (g); };
    addAndMakeVisible (content);
    layoutContent();

    // Read the saved size first: setting the limits already resizes the (still empty) window
    const int width = jlimit (700, 1600, (int) proc.apvts.state.getProperty ("uiWidth", baseWidth));
    setResizable (true, true);
    setResizeLimits (700, roundToInt (700.0 * baseHeight / baseWidth), 1600, roundToInt (1600.0 * baseHeight / baseWidth));
    getConstrainer()->setFixedAspectRatio ((double) baseWidth / (double) baseHeight);
    setSize (width, roundToInt ((double) width * baseHeight / baseWidth));
    sizeRestored = true;

    refreshPalette();
    updateEditButtons();
    startTimerHz (30);
}

SwellChordMotionEditor::~SwellChordMotionEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void SwellChordMotionEditor::setupCombo (ComboBox& box, const StringArray& items, const String& paramId)
{
    box.addItemList (items, 1);
    addAndMakeVisible (box);
    comboAttachments.push_back (std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, paramId, box));
}

// Sets KEY and SCALE to the last key found by Swell Key
void SwellChordMotionEditor::useSwellKey()
{
    const auto k = SwellLink::read();
    if (! k.isValid())
    {
        swellKeyButton.setButtonText (swell::tr ("NO KEY YET", "AUCUNE TONALITÉ", "SIN TONALIDAD"));
        swellKeyFlashUntil = Time::getMillisecondCounter() + 2500;
        return;
    }

    auto set = [this] (const String& id, int index)
    {
        if (auto* p = proc.apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 ((float) index));
            p->endChangeGesture();
        }
    };
    set ("key", k.tonic);
    set ("scale", k.minor ? 1 : 0);   // scaleNames: 0 = Major, 1 = Minor

    swellKeyButton.setButtonText (ChordEngine::keyNames[k.tonic] + (k.minor ? swell::tr (" MIN", " MIN", " MENOR") : swell::tr (" MAJ", " MAJ", " MAYOR")));
    swellKeyFlashUntil = Time::getMillisecondCounter() + 2500;
}

void SwellChordMotionEditor::setupBar (Slider& slider, const String& paramId)
{
    slider.setSliderStyle (Slider::LinearBar);
    slider.setColour (Slider::textBoxTextColourId, text);
    slider.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    slider.setColour (Slider::trackColourId, accent);
    addAndMakeVisible (slider);
    sliderAttachments.push_back (std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, paramId, slider));
}

void SwellChordMotionEditor::setupCaption (Label& label, const String& textToShow)
{
    label.setText (textToShow, dontSendNotification);
    label.setFont (swellFont (11.5f, true));
    label.setColour (Label::textColourId, dim);
    label.setJustificationType (Justification::centredRight);
    addAndMakeVisible (label);
}

void SwellChordMotionEditor::refreshPalette()
{
    const int key = proc.getChoice ("key");
    const int scale = proc.getChoice ("scale");

    for (int row = 0; row < 4; ++row)
        for (int degree = 0; degree < 7; ++degree)
        {
            const auto c = ChordEngine::paletteChord (key, scale, degree, row);
            cells[(size_t) (row * 7 + degree)]->setChord (c, c ? ChordEngine::chordName (*c, key, scale) : String(),
                                                          c ? ChordEngine::romanNumeral (*c, key, scale) : String());
        }

    paletteTitle = swell::tr ("Chords in ", "Accords en ", "Acordes en ") + ChordEngine::keyNames[key] + " " + DisplayNames::scaleName (ChordEngine::scaleNames[scale]);
    content.repaint (paletteTitleArea);
    lane.refresh();
}

void SwellChordMotionEditor::showResult (bool show)
{
    resultVisible = show;
    chordsTab.setToggleState (! show, dontSendNotification);
    resultTab.setToggleState (show, dontSendNotification);
    for (auto& cell : cells) { cell->release(); cell->setVisible (! show); }
    holdButton.setVisible (! show);
    resultRoll.setVisible (show);
    if (show) resultRoll.refresh();
    content.repaint();
}

void SwellChordMotionEditor::showRanges()
{
    const auto v = proc.getVoicing();
    const auto& style = ChordEngine::styleDef (proc.getChoice ("style"));
    const auto arp = proc.getArpSettings();
    const auto chordPart = arp.pattern > 0 ? ChordEngine::arpPart (arp) : style.chord;

    auto choices = [&v] (const ChordEngine::Part& part, int selected, int firstId)
    {
        PopupMenu menu;
        const int base = part.octave * 12 + part.octaveOffset;
        for (int shift = -12; shift <= 12; ++shift)
        {
            const int pitch = ChordEngine::rangeStart (base, v.key, shift);
            // Several lower settings may resolve to the keyboard's bottom C.
            if (pitch == 24)
            {
                const int boundary = 24 - base - ChordEngine::keyPitch (v.key);
                const int representative = selected <= boundary ? selected : boundary;
                if (shift != representative) continue;
            }
            const auto label = MidiMessage::getMidiNoteName (pitch, true, true, 4);
            menu.addItem (firstId + shift + 12, label, true, shift == selected);
        }
        return menu;
    };
    PopupMenu ranges;
    ranges.addSubMenu (swell::tr ("Chord range starts at", "Registre des accords à partir de", "Registro de acordes desde"), choices (chordPart, v.chordShift, 100));
    ranges.addSubMenu (swell::tr ("Bass range starts at", "Registre de basse à partir de", "Registro de bajo desde"), choices (style.bass, v.bassShift, 200));
    ranges.addSeparator();
    ranges.addItem (1, swell::tr ("Reset to reference", "Revenir à la référence", "Volver a la referencia"));
    ranges.showMenuAsync (PopupMenu::Options().withTargetComponent (&rangesButton),
                          [safe = Component::SafePointer<SwellChordMotionEditor> (this)] (int choice)
    {
        if (safe == nullptr || choice == 0) return;
        auto set = [&safe] (const char* id, int shift)
        {
            auto* param = safe->proc.apvts.getParameter (id);
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 ((float) shift));
            param->endChangeGesture();
        };
        if (choice == 1)
        {
            set ("chordRange", ChordEngine::referenceRangeShift);
            set ("bassRange", ChordEngine::referenceRangeShift);
        }
        else if (choice >= 200) set ("bassRange", choice - 212);
        else set ("chordRange", choice - 112);
    });
}

void SwellChordMotionEditor::updateEditButtons()
{
    midiButton.setEnabled (! proc.getProgression().empty());
    const bool hasSelection = lane.getSelected() >= 0;
    editButton.setEnabled (hasSelection);
    shorterButton.setEnabled (hasSelection);
    longerButton.setEnabled (hasSelection);
    deleteButton.setEnabled (hasSelection);
}

void SwellChordMotionEditor::timerCallback()
{
    const auto sig = String (proc.getChoice ("key")) + "/" + String (proc.getChoice ("scale"));
    if (sig != paletteSignature)
    {
        paletteSignature = sig;
        refreshPalette();
    }

    if (proc.progressionVersion != lastProgressionVersion)
    {
        lastProgressionVersion = proc.progressionVersion;
        lane.refresh();
        updateEditButtons();
    }

    if (resultVisible) resultRoll.refresh();
    lane.setPlaying (proc.currentChord.load());
    undoButton.setEnabled (proc.undoManager.canUndo());
    redoButton.setEnabled (proc.undoManager.canRedo());
    const bool synced = proc.hostSynced.load();
    bpmSlider.setVisible (! synced);
    hostBpmDisplay.setVisible (synced);
    bpmLabel.setText (synced ? swell::tr ("SYNC", "SYNC", "SINC") : juce::String ("TEMPO"), dontSendNotification);
    bpmLabel.setColour (Label::textColourId, synced ? orange : dim);
    if (synced)
    {
        const double bpm = proc.currentBpm.load();
        const bool whole = std::abs (bpm - std::round (bpm)) < 0.005;
        hostBpmDisplay.setText (String (bpm, whole ? 0 : 2) + " BPM", dontSendNotification);
    }

    const auto playText = playButton.getToggleState() ? swell::tr ("STOP", "STOP", "PARAR") : swell::tr ("PLAY", "LECTURE", "TOCAR");
    if (playButton.getButtonText() != playText)
        playButton.setButtonText (playText);

    if (swellKeyFlashUntil != 0 && Time::getMillisecondCounter() > swellKeyFlashUntil)
    {
        swellKeyFlashUntil = 0;
        swellKeyButton.setButtonText ("SWELL KEY");
    }
}

void SwellChordMotionEditor::paint (Graphics& g)
{
    g.fillAll (background);
}

void SwellChordMotionEditor::paintContent (Graphics& g)
{
    g.fillAll (background);
    auto head = headerArea.toFloat().expanded (22.0f, 13.0f);
    g.setColour (panel);
    g.fillRect (head);
    g.setColour (border.withAlpha (0.8f));
    g.drawHorizontalLine (headerArea.getBottom() + 6, 0, (float) baseWidth);

    drawSwellLogo (g, headerArea.toFloat().withWidth (40.0f).withSizeKeepingCentre (40.0f, 40.0f));

    g.setColour (text);
    g.setFont (swellFont (26.0f, true));
    g.drawText ("SWELL", headerArea.getX() + 50, headerArea.getY() + 2, 170, 26, Justification::centredLeft);

    auto subtitle = swellFont (11.0f, true);
    subtitle.setExtraKerningFactor (0.22f);
    g.setFont (subtitle);
    g.setColour (orange);
    g.drawText ("CHORD MOTION", headerArea.getX() + 51, headerArea.getY() + 28, 170, 14, Justification::centredLeft);

    g.setColour (panel);
    g.fillRoundedRectangle (paletteArea.expanded (5).toFloat(), 8.0f);

    g.setFont (swellFont (15.0f, true));
    g.setColour (dim);
    g.drawText (resultVisible ? swell::tr ("Result", "Résultat", "Resultado") : swell::tr ("Chord palette", "Palette d'accords", "Paleta de acordes"),
                paletteTitleArea, Justification::centredLeft);
    g.drawText (resultVisible ? resultRoll.selection : paletteTitle,
                paletteTitleArea.withTrimmedRight (resultVisible ? 0 : 88), Justification::centredRight);
    g.drawText (swell::tr ("Chord progression", "Progression d'accords", "Progresión de acordes"), progressionTitleArea, Justification::centredLeft);

    auto footer = Rectangle<int> (baseWidth, baseHeight).removeFromBottom (24).reduced (22, 0);
    g.setFont (swellFont (11.5f));
    g.drawText ("v" + String (JucePlugin_VersionString) + "   |   " + swell::tr ("by", "par", "por") + " @sevyondatracks", footer, Justification::centredRight);
}

void SwellChordMotionEditor::resized()
{
    if (getWidth() <= 0)
        return;
    content.setTransform (AffineTransform::scale ((float) getWidth() / (float) baseWidth));
    content.setBounds (0, 0, baseWidth, baseHeight);
    if (sizeRestored)
        proc.apvts.state.setProperty ("uiWidth", getWidth(), nullptr);   // the next window opens at this size
}

void SwellChordMotionEditor::layoutContent()
{
    auto area = Rectangle<int> (baseWidth, baseHeight).reduced (20, 14);

    headerArea = area.removeFromTop (44);
    {
        auto row = headerArea.withTrimmedLeft (230).reduced (0, 6);
        playButton.setBounds (row.removeFromRight (90));
        row.removeFromRight (8);
        redoButton.setBounds (row.removeFromRight (82));
        row.removeFromRight (6);
        undoButton.setBounds (row.removeFromRight (82));
        row.removeFromRight (18);
        bpmSlider.setBounds (row.removeFromRight (100));
        hostBpmDisplay.setBounds (bpmSlider.getBounds());
        bpmLabel.setBounds (row.removeFromRight (52));
        row.removeFromRight (12);
        effectBox.setBounds (row.removeFromRight (100));
        effectLabel.setBounds (row.removeFromRight (28));
    }

    area.removeFromTop (10);
    {
        auto row = area.removeFromTop (30);
        auto place = [&row] (Label& label, int labelW, Component& comp, int compW)
        {
            label.setBounds (row.removeFromLeft (labelW).withTrimmedRight (8));
            comp.setBounds (row.removeFromLeft (compW));
            row.removeFromLeft (14);
        };
        place (volLabel, 36, volSlider, 70);
        place (instrLabel, 52, instrBox, 120);
        place (styleLabel, 52, styleBox, 120);
        scaleLabel.setBounds (row.removeFromLeft (54).withTrimmedRight (8));
        keyBox.setBounds (row.removeFromLeft (64));
        row.removeFromLeft (6);
        scaleBox.setBounds (row.removeFromLeft (170));
        row.removeFromLeft (8);
        swellKeyButton.setBounds (row);
    }

    area.removeFromTop (10);
    {
        auto row = area.removeFromTop (30);
        arpLabel.setBounds (row.removeFromLeft (36).withTrimmedRight (8));
        arpBox.setBounds (row.removeFromLeft (220));
        row.removeFromLeft (14);
        arpStepLabel.setBounds (row.removeFromLeft (52).withTrimmedRight (8));
        arpStepBox.setBounds (row.removeFromLeft (80));
        row.removeFromLeft (14);
        arpMirrorButton.setBounds (row.removeFromLeft (90));
        row.removeFromLeft (8);
        followHostButton.setBounds (row.removeFromLeft (110));
        velocitySlider.setBounds (row.removeFromRight (96));
        velocityLabel.setBounds (row.removeFromRight (44).withTrimmedRight (8));
    }

    area.removeFromTop (10);
    auto tabs = area.removeFromTop (28);
    chordsTab.setBounds (tabs.removeFromLeft (94));
    tabs.removeFromLeft (4);
    resultTab.setBounds (tabs.removeFromLeft (94));
    tabs.removeFromLeft (12);
    presetsButton.setBounds (tabs.removeFromLeft (110));
    rangesButton.setBounds (tabs.removeFromRight (92));
    tabs.removeFromRight (12);
    strumSlider.setBounds (tabs.removeFromRight (64));
    strumLabel.setBounds (tabs.removeFromRight (56).withTrimmedRight (8));
    tabs.removeFromRight (6);
    humanizeSlider.setBounds (tabs.removeFromRight (64));
    humanizeLabel.setBounds (tabs.removeFromRight (62).withTrimmedRight (8));
    tabs.removeFromRight (6);
    voicingBox.setBounds (tabs.removeFromRight (112));
    voicingLabel.setBounds (tabs.removeFromRight (70).withTrimmedRight (8));
    area.removeFromTop (8);
    {
        auto keys = area.removeFromTop (40);
        keyboard.setBounds (keys);
        keyboard.setKeyWidth ((float) keys.getWidth() / 43.0f);   // C1..C7 = 43 white keys
    }

    area.removeFromTop (12);
    paletteTitleArea = area.removeFromTop (24);
    holdButton.setBounds (paletteTitleArea.withWidth (80).withX (paletteTitleArea.getRight() - 80));
    area.removeFromTop (8);
    constexpr int rowHeight = 44, gap = 4;
    paletteArea = area.removeFromTop (4 * rowHeight + 3 * gap);
    resultRoll.setBounds (paletteArea);
    const int width = paletteArea.getWidth() - 6 * gap;
    for (int row = 0; row < 4; ++row)
        for (int degree = 0; degree < 7; ++degree)
        {
            int x = degree * width / 7;
            int next = (degree + 1) * width / 7;
            cells[(size_t) (row * 7 + degree)]->setBounds (paletteArea.getX() + x + degree * gap,
                              paletteArea.getY() + row * (rowHeight + gap), next - x, rowHeight);
        }

    area.removeFromTop (16);
    {
        auto row = area.removeFromTop (28);
        progressionTitleArea = row.removeFromLeft (220);
        midiButton.setBounds (row.removeFromRight (150));
        row.removeFromRight (4);
        dragContentButton.setBounds (row.removeFromRight (26));
        row.removeFromRight (10);
        clearButton.setBounds (row.removeFromRight (84));
        row.removeFromRight (6);
        deleteButton.setBounds (row.removeFromRight (96));
        row.removeFromRight (6);
        longerButton.setBounds (row.removeFromRight (30));
        row.removeFromRight (4);
        shorterButton.setBounds (row.removeFromRight (30));
        row.removeFromRight (6);
        editButton.setBounds (row.removeFromRight (80));
    }

    area.removeFromTop (6);
    lane.setBounds (area.removeFromTop (64));
}

//==============================================================================
void SwellChordMotionEditor::showPresets()
{
    PopupMenu menu;
    std::map<String, PopupMenu> categories;
    StringArray order;
    const auto& factory = Progressions::factory();
    for (int i = 0; i < (int) factory.size(); ++i)
    {
        const auto& f = factory[(size_t) i];
        if (! order.contains (f.category)) order.add (f.category);
        categories[f.category].addItem (1000 + i, String (f.name) + "      " + Progressions::degrees (f));
    }
    for (const auto& category : order)
        menu.addSubMenu (Progressions::categoryName (category), categories[category]);

    menu.addSeparator();
    const auto userFiles = SwellChordMotionProcessor::getPresetFolder()
                               .findChildFiles (File::findFiles, false, String ("*") + SwellChordMotionProcessor::presetExtension);
    auto sorted = userFiles;
    std::sort (sorted.begin(), sorted.end(), [] (const File& a, const File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    PopupMenu mine;
    for (int i = 0; i < sorted.size(); ++i)
        mine.addItem (2000 + i, sorted[i].getFileNameWithoutExtension());
    if (sorted.isEmpty())
        mine.addItem (-1, swell::tr ("No preset yet", "Pas encore de preset", "Aún no hay presets"), false);
    menu.addSubMenu (swell::tr ("My presets", "Mes presets", "Mis presets"), mine);
    menu.addItem (1, swell::tr ("Save as preset...", "Enregistrer comme preset...", "Guardar como preset..."), ! proc.getProgression().empty());
    menu.addItem (2, swell::tr ("Show the presets folder", "Ouvrir le dossier des presets", "Abrir la carpeta de presets"));

    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&presetsButton),
                        [safe = Component::SafePointer<SwellChordMotionEditor> (this), sorted] (int result)
    {
        if (safe == nullptr || result == 0) return;
        auto& p = safe->proc;
        if (result == 1)
            safe->askPresetName();
        else if (result == 2)
            SwellChordMotionProcessor::getPresetFolder().revealToUser();
        else if (isPositiveAndBelow (result - 1000, (int) Progressions::factory().size()))
            p.loadFactory (Progressions::factory()[(size_t) result - 1000]);
        else if (isPositiveAndBelow (result - 2000, sorted.size()) && ! p.loadUserPreset (sorted[result - 2000]))
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Presets",
                                              swell::tr ("This preset could not be read.", "Impossible de lire ce preset.", "No se pudo leer este preset."));
    });
}

void SwellChordMotionEditor::askPresetName()
{
    auto* window = new AlertWindow (swell::tr ("Save as preset", "Enregistrer comme preset", "Guardar como preset"),
                                    swell::tr ("Name of the preset (progression and sound settings):",
                                               "Nom du preset (progression et réglages du son) :",
                                               "Nombre del preset (progresión y ajustes del sonido):"),
                                    MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", proc.getExportFileName().fromFirstOccurrenceOf ("_", false, false).upToLastOccurrenceOf ("_", false, false));
    window->addButton (swell::tr ("Save", "Enregistrer", "Guardar"), 1, KeyPress (KeyPress::returnKey));
    window->addButton (swell::tr ("Cancel", "Annuler", "Cancelar"), 0, KeyPress (KeyPress::escapeKey));
    window->enterModalState (true, ModalCallbackFunction::create ([safe = Component::SafePointer<SwellChordMotionEditor> (this), window] (int result)
    {
        const auto name = window->getTextEditorContents ("name").trim();
        if (safe == nullptr || result != 1 || name.isEmpty())
            return;
        if (! safe->proc.saveUserPreset (name).existsAsFile())
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Presets",
                                              swell::tr ("Could not save the preset in Documents/Swell Chord Motion/Presets.",
                                                         "Impossible d'enregistrer le preset dans Documents/Swell Chord Motion/Presets.",
                                                         "No se pudo guardar el preset en Documentos/Swell Chord Motion/Presets."));
    }), true);
}

void SwellChordMotionEditor::showDragContent()
{
    using Content = SwellChordMotionProcessor::MidiContent;
    const auto current = proc.getDragContent();
    PopupMenu menu;
    menu.addSectionHeader (swell::tr ("DRAG MIDI drops", "GLISSER MIDI dépose", "ARRASTRAR MIDI suelta"));
    menu.addItem (1, swell::tr ("Chords and bass, one track", "Accords et basse, une piste", "Acordes y bajo, una pista"), true, current == Content::chordsAndBass);
    menu.addItem (2, swell::tr ("Chords and bass, two tracks", "Accords et basse, deux pistes", "Acordes y bajo, dos pistas"), true, current == Content::twoTracks);
    menu.addItem (3, swell::tr ("Chords only", "Accords seuls", "Solo acordes"), true, current == Content::chordsOnly);
    menu.addItem (4, swell::tr ("Bass only", "Basse seule", "Solo bajo"), true, current == Content::bassOnly);
    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&dragContentButton),
                        [safe = Component::SafePointer<SwellChordMotionEditor> (this)] (int result)
    {
        if (safe == nullptr || result == 0) return;
        safe->proc.setDragContent ((SwellChordMotionProcessor::MidiContent) (result - 1));
        safe->midiButton.repaint();
    });
}

bool SwellChordMotionEditor::shouldDropFilesWhenDraggedExternally (const DragAndDropTarget::SourceDetails& details,
                                                                   StringArray& files, bool& canMoveFiles)
{
    const auto desc = details.description.toString();
    std::optional<ChordEngine::ChordItem> chord = parseChord (desc);
    if (! chord && desc.startsWith ("move:"))
    {
        const auto prog = proc.getProgression();
        const int index = desc.fromFirstOccurrenceOf (":", false, false).getIntValue();
        if (isPositiveAndBelow (index, (int) prog.size()))
            chord = prog[(size_t) index];
    }
    if (! chord)
        return false;

    const ChordEngine::Progression single { *chord };
    const auto file = proc.exportMidi (proc.getDragContent(), &single);
    if (! file.existsAsFile())
        return false;
    files.add (file.getFullPathName());
    canMoveFiles = false;
    return true;
}
