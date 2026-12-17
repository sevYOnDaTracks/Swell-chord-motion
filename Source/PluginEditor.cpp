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
    c.beats = ChordEngine::snapBeats (parts[3].getDoubleValue());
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
    return swell::tr ("Scroll for later beats  -  Click a note to delete it",
                      "Fais défiler pour les temps suivants  -  Clique sur une note pour la supprimer",
                      "Desplázate para ver los tiempos siguientes  -  Haz clic en una nota para borrarla");
}

String beatsText (double beats)
{
    return std::abs (beats - std::round (beats)) < 1.0e-9 ? String ((int) std::round (beats)) : String (beats, 1);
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
void PaletteCell::setChord (std::optional<ChordEngine::ChordItem> c, const String& chordName, const String& chordDegree, Colour chordTint)
{
    release();
    chord = std::move (c);
    name = chordName;
    degree = chordDegree;
    tint = chordTint;
    setTitle (name);
    setMouseCursor (chord ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor);
    setTooltip (chord ? swell::tr ("Click to hear, drag into the progression to add",
                                   "Clique pour écouter, glisse dans la progression pour ajouter",
                                   "Haz clic para escuchar, arrástralo a la progresión para añadirlo") : String());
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
    const bool over = isMouseOver();
    if (pressed)
    {
        juce::Path shape;
        shape.addRoundedRectangle (r, 7.0f);
        DropShadow (tint.withAlpha (0.55f), 12, {}).drawForPath (g, shape);
        g.setGradientFill (ColourGradient (tint.brighter (0.15f), 0.0f, r.getY(), tint.darker (0.15f), 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 7.0f);
    }
    else
    {
        // Graphite, the theme colour only where it helps: hover, and a thin line under the triads
        const auto base = bold ? triadPad : pad;
        drawSurface (g, r, over ? base.brighter (0.12f) : base, 7.0f, over ? tint.withAlpha (0.7f) : border.withAlpha (bold ? 0.9f : 0.6f));
        if (bold)
        {
            g.setColour (tint.withAlpha (0.45f));
            g.fillRoundedRectangle (r.withTrimmedLeft (14.0f).withTrimmedRight (14.0f).removeFromBottom (2.0f).translated (0.0f, -3.0f), 1.0f);
        }
    }
    g.setColour (pressed ? backgroundLow : (bold ? text : text.withAlpha (0.82f)));
    g.setFont (swellFont (bold ? 19.0f : 16.0f, bold));
    g.drawFittedText (name, getLocalBounds().reduced (2, 0), Justification::centred, 1);
    if (degree.isNotEmpty())
    {
        g.setColour (pressed ? backgroundLow.withAlpha (0.75f) : tint.withAlpha (bold ? 0.85f : 0.6f));
        g.setFont (swellFont (10.5f, true));
        g.drawText (degree, getLocalBounds().reduced (8, 5), Justification::topLeft);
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
    if (frozenPixelsPerBeat > 0.0f)
        return frozenPixelsPerBeat;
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

int ProgressionLane::edgeAt (Point<float> pos) const
{
    for (int i = 0; i < (int) items.size(); ++i)
    {
        const auto r = blockBounds (i);
        if (pos.y >= r.getY() && pos.y <= r.getBottom() && std::abs (pos.x - (r.getRight() + 1.5f)) <= 6.0f)
            return i;
    }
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
    g.setGradientFill (ColourGradient (backgroundLow, 0.0f, 0.0f, control, 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 9.0f);
    g.setColour (border);
    g.drawRoundedRectangle (b.reduced (0.5f), 9.0f, 1.0f);

    // Beat grid behind the chords
    const float ppb = pixelsPerBeat();
    for (int beat = 0; 4.0f + (float) beat * ppb < b.getRight() - 4.0f; ++beat)
    {
        g.setColour (Colours::white.withAlpha (beat % 4 == 0 ? 0.07f : 0.03f));
        g.fillRect (4.0f + (float) beat * ppb - 1.0f, 6.0f, 1.0f, b.getHeight() - 12.0f);
    }

    if (items.empty())
    {
        g.setColour (dim);
        g.setFont (swellFont (13.0f));
        g.drawText (swell::tr ("Drag chords from the palette here",
                               "Glisse ici des accords de la palette",
                               "Arrastra aquí acordes de la paleta"), b, Justification::centred);
    }

    const auto v = proc.getVoicing();
    for (int i = 0; i < (int) items.size(); ++i)
    {
        const auto r = blockBounds (i);
        const auto& chord = items[(size_t) i];
        const auto colour = accent;
        const bool isPlaying = i == playing, isSelected = i == selected;

        juce::Path shape;
        shape.addRoundedRectangle (r, 7.0f);
        if (isPlaying)
        {
            DropShadow (colour.withAlpha (0.6f), 14, {}).drawForPath (g, shape);
            g.setGradientFill (ColourGradient (colour.brighter (0.12f), 0.0f, r.getY(), colour.darker (0.18f), 0.0f, r.getBottom(), false));
        }
        else
        {
            const auto base = triadPad.interpolatedWith (colour, 0.06f);
            g.setGradientFill (ColourGradient (base.brighter (0.1f), 0.0f, r.getY(), base.darker (0.15f), 0.0f, r.getBottom(), false));
        }
        g.fillPath (shape);
        // Colour strip on top, like a clip in a DAW
        if (! isPlaying)
        {
            g.saveState();
            g.reduceClipRegion (shape);
            g.setColour (colour);
            g.fillRect (r.withHeight (3.0f));
            g.restoreState();
        }
        g.setColour (isSelected ? text : border.withAlpha (isPlaying ? 0.0f : 0.9f));
        g.drawRoundedRectangle (r.reduced (isSelected ? 1.0f : 0.5f), 7.0f, isSelected ? 2.0f : 1.0f);

        // One tick per beat along the bottom edge
        g.setColour (isPlaying ? backgroundLow.withAlpha (0.4f) : colour.withAlpha (0.35f));
        for (int beat = 1; beat < chord.beats; ++beat)
            g.fillRect (r.getX() + (float) beat * ppb - 0.5f, r.getBottom() - 7.0f, 1.0f, 5.0f);

        const auto ink = isPlaying ? backgroundLow : text;
        g.setColour (ink);
        g.setFont (swellFont (r.getWidth() < 60.0f ? 14.0f : 17.0f, true));
        g.drawFittedText (proc.chordName (chord), r.toNearestInt().reduced (3, 0), Justification::centred, 1);

        // Degree in the key and the chord's own inversion / octave (top), length (bottom right)
        String tag = ChordEngine::romanNumeral (chord, v.key, v.scale);
        if (chord.inversion > 0) tag << "  " << swell::tr ("inv", "renv", "inv") << " " << String (chord.inversion);
        if (chord.octave != 0) tag << "  " << (chord.octave > 0 ? "+" : "") << String (chord.octave) << " oct";
        if (r.getWidth() > 34.0f)
        {
            g.setFont (swellFont (10.5f, true));
            g.setColour (isPlaying ? backgroundLow.withAlpha (0.75f) : colour.withAlpha (0.85f));
            g.drawText (tag, r.toNearestInt().reduced (7, 5), Justification::topLeft);
            g.setColour (isPlaying ? backgroundLow.withAlpha (0.6f) : dim.withAlpha (0.75f));
            g.drawText (beatsText (chord.beats), r.toNearestInt().reduced (7, 9), Justification::bottomRight);
        }

        // Grip on the right edge: drag it to change the length
        if (i == hoverEdge || i == resizing)
        {
            g.setColour (isPlaying ? backgroundLow : text);
            const float x = r.getRight() - 5.0f, y = r.getCentreY();
            g.fillRoundedRectangle (x - 2.0f, y - 9.0f, 1.5f, 18.0f, 0.75f);
            g.fillRoundedRectangle (x + 1.0f, y - 9.0f, 1.5f, 18.0f, 0.75f);
        }
    }

    if (insertMarker >= 0)
    {
        const float x = insertMarker < (int) items.size() ? blockBounds (insertMarker).getX() - 2.0f
                                                          : (items.empty() ? 8.0f : blockBounds ((int) items.size() - 1).getRight() + 1.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (x - 1.5f, 4.0f, 3.0f, b.getHeight() - 8.0f, 1.5f);
    }
}

void ProgressionLane::mouseMove (const MouseEvent& e)
{
    const int edge = edgeAt (e.position);
    if (edge != hoverEdge)
    {
        hoverEdge = edge;
        repaint();
    }
    setMouseCursor (edge >= 0 ? MouseCursor::LeftRightResizeCursor
                              : (blockAt (e.position) >= 0 ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor));
}

void ProgressionLane::mouseExit (const MouseEvent&)
{
    if (hoverEdge >= 0 && resizing < 0)
    {
        hoverEdge = -1;
        repaint();
    }
}

void ProgressionLane::mouseDown (const MouseEvent& e)
{
    grabKeyboardFocus();
    if (const int edge = edgeAt (e.position); edge >= 0 && ! e.mods.isPopupMenu())
    {
        // Resize by the right edge, by half beats
        resizing = edge;
        resizeStartBeats = items[(size_t) edge].beats;
        frozenPixelsPerBeat = pixelsPerBeat();
        select (edge);
        return;
    }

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
    if (resizing >= 0)
    {
        const int index = resizing;
        const double beats = items[(size_t) index].beats;
        resizing = -1;
        frozenPixelsPerBeat = 0.0f;
        if (std::abs (beats - resizeStartBeats) > 1.0e-9)
            proc.setChordBeats (index, beats);   // one undo step for the whole drag
        refresh();
    }
}

void ProgressionLane::mouseDrag (const MouseEvent& e)
{
    if (resizing >= 0)
    {
        const double beats = ChordEngine::snapBeats (resizeStartBeats + (double) e.getDistanceFromDragStartX() / (double) frozenPixelsPerBeat);
        if (std::abs (beats - items[(size_t) resizing].beats) > 1.0e-9)
        {
            items[(size_t) resizing].beats = beats;
            repaint();
        }
        return;
    }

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
    for (double beats : { 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 4.0, 6.0, 8.0, 12.0, 16.0 })
        durations.addItem (100 + (int) (beats * 2.0), beatsText (beats) + (beats <= 1.0 ? swell::tr (" beat", " temps", " tiempo") : swell::tr (" beats", " temps", " tiempos")),
                           true, std::abs (items[(size_t) index].beats - beats) < 1.0e-9);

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
    for (int oct = -2; oct <= 2; ++oct)
        octaves.addItem (502 + oct, oct == 0 ? swell::tr ("Normal", "Normale", "Normal") : (oct > 0 ? "+" : "") + String (oct) + " octave", true, chord.octave == oct);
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
            chordToEdit.muted.clear();   // other notes now: the deleted ones would not match
            proc.replaceChord (index, chordToEdit);
        }
        else if (result >= 500 && result <= 504)
        {
            auto chordToEdit = items[(size_t) index];
            chordToEdit.octave = result - 502;
            chordToEdit.muted.clear();
            proc.replaceChord (index, chordToEdit);
        }
        else if (isPositiveAndBelow (result - 300, (int) ChordEngine::qualities().size()))
        {
            auto chordToEdit = items[(size_t) index];
            const auto& quality = ChordEngine::qualities()[(size_t) result - 300];
            chordToEdit.intervals = quality.intervals;
            chordToEdit.symbol = quality.suffix;
            chordToEdit.muted.clear();
            proc.replaceChord (index, chordToEdit);
        }
        else if (isPositiveAndBelow (result - 200, 12))
        {
            auto chordToEdit = items[(size_t) index];
            chordToEdit.root = result - 200;
            chordToEdit.muted.clear();
            proc.replaceChord (index, chordToEdit);
        }
        else if (result > 100)
            proc.setChordBeats (index, (result - 100) / 2.0);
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
Rectangle<float> ValueStepper::minusArea() const
{
    const auto r = getLocalBounds().toFloat();
    return { r.getRight() - 78.0f, r.getY() + 3.0f, 22.0f, r.getHeight() - 6.0f };
}

Rectangle<float> ValueStepper::plusArea() const
{
    const auto r = getLocalBounds().toFloat();
    return { r.getRight() - 25.0f, r.getY() + 3.0f, 22.0f, r.getHeight() - 6.0f };
}

int ValueStepper::zoneAt (float x) const
{
    if (x >= minusArea().getX() - 2.0f && x <= minusArea().getRight() + 2.0f) return -1;
    if (x >= plusArea().getX() - 2.0f) return 1;
    return 0;
}

void ValueStepper::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool on = isEnabled();
    drawSurface (g, r, control, 7.0f, border);
    g.setFont (swellFont (10.5f, true));
    g.setColour (dim.withAlpha (on ? 1.0f : 0.4f));
    g.drawText (caption, r.withTrimmedLeft (9.0f).withRight (minusArea().getX() - 2.0f), Justification::centredLeft);

    for (int zone : { -1, 1 })
    {
        const auto area = zone < 0 ? minusArea() : plusArea();
        if (on && hover == zone)
        {
            g.setColour (accent.withAlpha (0.22f));
            g.fillRoundedRectangle (area, 5.0f);
        }
        g.setColour (on ? (hover == zone ? accent : text) : dim.withAlpha (0.3f));
        const auto c = area.getCentre();
        g.fillRoundedRectangle (c.x - 4.5f, c.y - 0.9f, 9.0f, 1.8f, 0.9f);
        if (zone > 0)
            g.fillRoundedRectangle (c.x - 0.9f, c.y - 4.5f, 1.8f, 9.0f, 0.9f);
    }
    g.setColour (on ? accent.brighter (0.2f) : dim.withAlpha (0.3f));
    g.setFont (swellFont (13.5f, true));
    g.drawText (on ? value : String ("-"), Rectangle<float> (minusArea().getRight(), r.getY(), plusArea().getX() - minusArea().getRight(), r.getHeight()),
                Justification::centred);
}

void ValueStepper::mouseDown (const MouseEvent& e)
{
    const int zone = zoneAt (e.position.x);
    if (zone != 0 && onStep && isEnabled())
        onStep (zone);
}

void ValueStepper::mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w)
{
    wheel += w.deltaY;
    if (std::abs (wheel) >= 0.12f && onStep && isEnabled())
    {
        onStep (wheel > 0.0f ? 1 : -1);
        wheel = 0.0f;
    }
}

//==============================================================================
void MidiDragButton::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    juce::Path shape;
    shape.addRoundedRectangle (r.reduced (1.0f), 7.0f);
    if (isEnabled())
        DropShadow (accent.withAlpha (isMouseOverOrDragging() ? 0.55f : 0.3f), 12, {}).drawForPath (g, shape);
    g.setGradientFill (themeGradient (r, isEnabled() ? 1.0f : 0.35f));
    g.fillRoundedRectangle (r, 7.0f);
    g.setGradientFill (ColourGradient (Colours::white.withAlpha (isMouseOverOrDragging() ? 0.3f : 0.2f), 0.0f, r.getY(),
                                       Colours::transparentWhite, 0.0f, r.getCentreY(), false));
    g.fillRoundedRectangle (r.reduced (1.0f), 6.0f);
    g.setColour (backgroundLow);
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
    hovered = -1;
    low = 127;
    high = 0;
    // The loop as dropped in the DAW, plus the deleted notes (drawn as ghosts, a click brings them back)
    const auto prog = proc.getProgression();
    length = prog.empty() ? 0.0 : ChordEngine::loopLength (prog, proc.getChoice ("style"));
    const auto events = proc.renderLoop (nullptr, true);
    std::map<std::pair<int, int>, std::vector<size_t>> open;   // (channel, pitch) -> notes waiting for their end
    for (const auto& e : events)
    {
        if (e.kind != ChordEngine::NoteEvent::noteEvent) continue;
        auto& waiting = open[{ e.channel, e.note }];
        if (e.on)
        {
            waiting.push_back (notes.size());
            notes.push_back ({ e.ppq, length, e.note, e.value, e.channel, e.chord, e.key, e.muted });
            low = jmin (low, e.note);
            high = jmax (high, e.note);
        }
        else if (! waiting.empty())
        {
            notes[waiting.front()].end = e.ppq;
            waiting.erase (waiting.begin());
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
    g.setGradientFill (ColourGradient (backgroundLow, 0.0f, 0.0f, control, 0.0f, (float) getHeight(), false));
    g.fillAll();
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
    for (int i = 0; i < (int) notes.size(); ++i)
    {
        const auto& note = notes[(size_t) i];
        auto r = boundsFor (note);
        if (r.getBottom() <= 0 || r.getY() >= (float) getHeight()) continue;
        const Colour ink = note.channel == 1 ? chordKey : bassKey;
        const bool over = i == hovered;
        if (note.muted)
        {
            // Deleted: a dashed ghost, click to bring it back
            const float dashes[] { 3.0f, 3.0f };
            Path outline;
            outline.addRoundedRectangle (r.reduced (0.5f), 2.0f);
            Path dashed;
            PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
            g.setColour (ink.withAlpha (over ? 0.9f : 0.35f));
            g.fillPath (dashed);
            continue;
        }
        g.setGradientFill (ColourGradient (ink.withAlpha (0.45f + 0.55f * (float) note.velocity / 127.0f), 0.0f, r.getY(),
                                           ink.darker (0.3f).withAlpha (0.45f + 0.55f * (float) note.velocity / 127.0f), 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 2.0f);
        if (over)
        {
            // About to be deleted
            g.setColour (Colour (0xffff5a5f));
            g.drawRoundedRectangle (r.expanded (1.0f), 2.5f, 2.0f);
        }
        g.setColour (backgroundLow);
        g.drawFittedText (ChordEngine::noteName (note.pitch, voicing.key, voicing.scale),
                          r.toNearestInt().withHeight (jmin (14, (int) r.getHeight())), Justification::centred, 1);
    }
}

int ResultRoll::noteAt (Point<float> pos) const
{
    for (int i = (int) notes.size(); --i >= 0;)
        if (boundsFor (notes[(size_t) i]).expanded (1.0f).contains (pos))
            return i;
    return -1;
}

void ResultRoll::mouseDown (const MouseEvent& e)
{
    const int i = noteAt (e.position);
    if (i < 0 || notes[(size_t) i].chord < 0)
        return;
    const auto& note = notes[(size_t) i];
    proc.toggleNote (note.chord, note.key);   // one undo step: Cmd+Z brings it back too
}

void ResultRoll::mouseMove (const MouseEvent& e)
{
    const int i = noteAt (e.position);
    if (i != hovered)
    {
        hovered = i;
        repaint();
    }
    if (i >= 0)
    {
        const auto& note = notes[(size_t) i];
        const auto v = proc.getVoicing();
        selection = (note.channel == 1 ? swell::tr ("Chord", "Accord", "Acorde") : swell::tr ("Bass", "Basse", "Bajo")) + "   "
                    + ChordEngine::noteName (note.pitch, v.key, v.scale) + String (note.pitch / 12 - 1) + "   -   "
                    + (note.muted ? swell::tr ("deleted, click to bring it back", "supprimée, clique pour la remettre", "borrada, haz clic para recuperarla")
                                  : swell::tr ("Velocity ", "Vélocité ", "Velocidad ") + String (note.velocity)
                                        + swell::tr ("  -  click to delete", "  -  clic pour supprimer", "  -  clic para borrar"));
        setMouseCursor (MouseCursor::PointingHandCursor);
        getParentComponent()->repaint();
        return;
    }
    setMouseCursor (MouseCursor::NormalCursor);
    mouseExit (e);
}

void ResultRoll::mouseExit (const MouseEvent&)
{
    if (hovered >= 0)
    {
        hovered = -1;
        repaint();
    }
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
      capturePanel (p), resultRoll (p), lane (p), midiButton (p)
{
    SwellSettings::loadTheme();
    lnf.refreshColours();
    setLookAndFeel (&lnf);

    playButton.setClickingTogglesState (true);
    addAndMakeVisible (playButton);
    playAttachment = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "play", playButton);

    undoButton.onClick = [this] { proc.undoManager.undo(); };
    redoButton.onClick = [this] { proc.undoManager.redo(); };
    settingsButton.onClick = [this] { showSettings(); };
    addAndMakeVisible (undoButton);
    addAndMakeVisible (redoButton);
    addAndMakeVisible (settingsButton);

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
    hostBpmDisplay.setColour (Label::textColourId, backgroundLow);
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

    followHostButton.setTooltip (swell::tr ("On (default): the progression starts and stops with the DAW, on its beat, all of it even when the DAW loops one bar. Off: it plays only with the play button, at the DAW tempo",
                                            "Allumé (par défaut) : la progression démarre et s'arrête avec le DAW, sur sa mesure, en entier même si le DAW boucle sur 1 mesure. Éteint : elle joue seulement avec le bouton lecture, au tempo du DAW",
                                            "Encendido (por defecto): la progresión arranca y se detiene con el DAW, a su compás, entera aunque el DAW repita un compás. Apagado: solo suena con el botón de reproducción, al tempo del DAW"));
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
    for (auto* button : { &chordsTab, &resultTab, &captureTab, &holdButton, &rangesButton })
        addAndMakeVisible (button);
    captureTab.setTooltip (swell::tr ("CAPTURE: turn a sample or a recorded track into MIDI notes (AI transcription)",
                                      "CAPTURE : transforme un sample ou une piste enregistrée en notes MIDI (transcription par IA)",
                                      "CAPTURE: convierte un sample o una pista grabada en notas MIDI (transcripción por IA)"));
    captureTab.onClick = [this] { showView (2); };
    addChildComponent (capturePanel);
    restoreButton.setTooltip (swell::tr ("Bring back every note deleted in the Result view", "Remet toutes les notes supprimées dans le Résultat",
                                         "Recupera todas las notas borradas en el Resultado"));
    restoreButton.onClick = [this] { proc.restoreNotes(); };
    addChildComponent (restoreButton);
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
    swellKeyButton.setTooltip (swell::tr ("Sets KEY and SCALE to the key found by the Swell Key plug-in",
                                          "Règle la tonalité et la gamme sur celles trouvées par le plugin Swell Key",
                                          "Ajusta la tonalidad y la escala a las encontradas por el plugin Swell Key"));
    addAndMakeVisible (swellKeyButton);

    keyboard.setAvailableRange (24, 96);
    keyboard.setScrollButtonsVisible (false);
    keyboard.setOctaveForMiddleC (4);
    keyboard.setColour (MidiKeyboardComponent::whiteNoteColourId, Colour (0xffeeedef));
    keyboard.setColour (MidiKeyboardComponent::blackNoteColourId, background);
    keyboard.setColour (MidiKeyboardComponent::keySeparatorLineColourId, Colour (0xff8c8d94));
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
            addAndMakeVisible (*cell);
            cells.push_back (std::move (cell));
        }
    }

    durationStepper.onStep = [this] (int d) { stepSelected (0, d); };
    octaveStepper.onStep = [this] (int d) { stepSelected (1, d); };
    inversionStepper.onStep = [this] (int d) { stepSelected (2, d); };
    durationStepper.setTooltip (swell::tr ("Length of the selected chord, by half beats (or drag its right edge)",
                                           "Durée de l'accord choisi, par demi-temps (ou tire son bord droit)",
                                           "Duración del acorde elegido, por medios tiempos (o arrastra su borde derecho)"));
    octaveStepper.setTooltip (swell::tr ("Plays the selected chord higher or lower", "Joue l'accord choisi plus haut ou plus bas",
                                         "Toca el acorde elegido más agudo o más grave"));
    inversionStepper.setTooltip (swell::tr ("Inversion of the selected chord: 0 = as voiced, 1 to 3 = the lowest notes go up an octave",
                                            "Renversement de l'accord choisi : 0 = comme le voicing, 1 à 3 = les notes graves montent d'une octave",
                                            "Inversión del acorde elegido: 0 = como el voicing, 1 a 3 = las notas graves suben una octava"));
    editButton.setTooltip (swell::tr ("Root, chord type, length, inversion, octave", "Fondamentale, type d'accord, durée, renversement, octave",
                                      "Fundamental, tipo de acorde, duración, inversión, octava"));
    editButton.onClick = [this] { lane.editSelected(); };
    deleteButton.onClick = [this] { if (lane.getSelected() >= 0) proc.removeChord (lane.getSelected()); };
    clearButton.onClick = [this] { proc.clearProgression(); };

    for (auto* c : std::initializer_list<Component*> { &durationStepper, &octaveStepper, &inversionStepper, &editButton, &deleteButton, &clearButton })
        addAndMakeVisible (c);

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

    applyThemeColours();
    refreshPalette();
    updateEditButtons();
    startTimerHz (30);
    shownLanguage = swell::language();

    // First opening of the plug-in: a short guided tour (Settings > Show tutorial again)
    if (! SwellSettings::tutorialSeen())
        startTutorial();
}

void SwellChordMotionEditor::applyThemeColours()
{
    lastThemeVersion = SwellColours::themeVersion.load();
    lnf.refreshColours();
    hostBpmDisplay.setColour (Label::backgroundColourId, accent);
    keyboard.setColour (MidiKeyboardComponent::mouseOverKeyOverlayColourId, accent.withAlpha (0.3f));
    for (auto* s : { &volSlider, &bpmSlider, &velocitySlider, &humanizeSlider, &strumSlider })
        s->setColour (Slider::trackColourId, accent);
    sendLookAndFeelChange();
    refreshPalette();
    content.repaint();
}

void SwellChordMotionEditor::stepSelected (int what, int direction)
{
    const auto prog = proc.getProgression();
    const int index = lane.getSelected();
    if (! isPositiveAndBelow (index, (int) prog.size()))
        return;
    auto chord = prog[(size_t) index];
    if (what == 0)
    {
        proc.setChordBeats (index, chord.beats + 0.5 * direction);
        return;
    }
    if (what == 1) chord.octave = jlimit (-2, 2, chord.octave + direction);
    else           chord.inversion = jlimit (0, 3, chord.inversion + direction);
    if (chord == prog[(size_t) index])
        return;
    chord.muted.clear();   // the notes change: deleted ones would no longer match
    proc.replaceChord (index, chord);
}

PopupMenu SwellChordMotionEditor::createSettingsMenu()
{
    PopupMenu menu;
    menu.addSectionHeader (swell::tr ("THEME COLOUR", "COULEUR DU THÈME", "COLOR DEL TEMA"));
    const auto& list = SwellColours::themes();
    for (int i = 0; i < (int) list.size(); ++i)
        menu.addColouredItem (1 + i, String::fromUTF8 ("\xe2\x97\x8f  ") + swell::tr (list[(size_t) i].en, list[(size_t) i].fr, list[(size_t) i].es),
                              Colour (list[(size_t) i].main), true, i == SwellColours::themeIndex.load());
    menu.addSectionHeader (swell::tr ("WINDOW SIZE", "TAILLE DE LA FENÊTRE", "TAMAÑO DE LA VENTANA"));
    for (int percent : { 80, 100, 125, 150 })
        menu.addItem (100 + percent, String (percent) + " %", true, std::abs (getWidth() - baseWidth * percent / 100) <= 2);
    menu.addSeparator();

    // Language: the plug-in's own choice wins over the Swell Audio app's
    PopupMenu languages;
    const int chosen = swell::languageOverride().load();
    const auto app = swell::appLanguage();
    const char* appName[] { "English", "Français", "Español" };
    languages.addItem (600, swell::tr ("Same as the Swell Audio app", "Comme l'app Swell Audio", "Igual que la app Swell Audio")
                                + " (" + String::fromUTF8 (appName[(int) app]) + ")", true, chosen < 0);
    languages.addSeparator();
    for (int i = 0; i < 3; ++i)
        languages.addItem (601 + i, String::fromUTF8 (appName[i]), true, chosen == i);
    menu.addSubMenu (swell::tr ("Language", "Langue", "Idioma") + " : " + String::fromUTF8 (appName[(int) swell::language()]), languages);
    menu.addItem (510, swell::tr ("Show tutorial again", "Revoir le tutoriel", "Ver el tutorial de nuevo"));
    menu.addSeparator();
    menu.addItem (500, swell::tr ("Third-party licences (Basic Pitch)...", "Licences tierces (Basic Pitch)...", "Licencias de terceros (Basic Pitch)..."));
    return menu;
}

void SwellChordMotionEditor::showSettings()
{
    createSettingsMenu().showMenuAsync (PopupMenu::Options().withTargetComponent (&settingsButton),
                                        [safe = Component::SafePointer<SwellChordMotionEditor> (this)] (int result)
    {
        if (safe == nullptr || result == 0) return;
        if (result == 500)
            safe->showLicences();
        else if (result == 510)
            safe->startTutorial();
        else if (result >= 600 && result <= 603)
        {
            SwellSettings::saveLanguage (result - 601);   // 600 -> -1: the app's language again
            safe->applyLanguage();                        // the other open windows follow (timerCallback)
        }
        else if (result > 100)
        {
            const int width = baseWidth * (result - 100) / 100;
            safe->setSize (width, roundToInt ((double) width * baseHeight / baseWidth));
        }
        else
        {
            SwellSettings::saveTheme (result - 1);   // every open window follows (see timerCallback)
            safe->applyThemeColours();
        }
    });
}

//==============================================================================
// Every text of the window was set from swell::tr() in the language of that time: each one is looked up
// and set again in the new language. Texts drawn in paint() follow by themselves.
void SwellChordMotionEditor::applyLanguage()
{
    const auto from = shownLanguage;
    shownLanguage = swell::language();
    if (from == shownLanguage) return;
    const swell::Retranslator translate (from);
    std::function<void (Component&)> walk = [&] (Component& c)
    {
        if (auto* tip = dynamic_cast<SettableTooltipClient*> (&c))
            tip->setTooltip (translate (tip->getTooltip()));
        if (auto* label = dynamic_cast<Label*> (&c))
            label->setText (translate (label->getText()), dontSendNotification);
        else if (auto* button = dynamic_cast<Button*> (&c))
            button->setButtonText (translate (button->getButtonText()));
        if (auto* box = dynamic_cast<ComboBox*> (&c))
            for (int i = 0; i < box->getNumItems(); ++i)
                box->changeItemText (box->getItemId (i), translate (box->getItemText (i)));
        if (auto* stepper = dynamic_cast<ValueStepper*> (&c))
            stepper->setCaption (translate (stepper->getCaption()));
        for (auto* child : c.getChildren())
            walk (*child);
    };
    walk (*this);
    refreshPalette();
    updateEditButtons();
    lane.refresh();
    if (resultVisible) resultRoll.refresh();
    layoutContent();
    capturePanel.resized();   // its captions take the width of the new words
    content.repaint();
}

//==============================================================================
void SwellChordMotionEditor::startTutorial (int step)
{
    using Step = TutorialOverlay::Step;
    auto around = [] (std::initializer_list<Component*> parts)
    {
        Rectangle<int> r;
        for (auto* p : parts) r = r.isEmpty() ? p->getBounds() : r.getUnion (p->getBounds());
        return r;
    };
    auto paletteBounds = [this]
    {
        Rectangle<int> r;
        for (auto& cell : cells) r = r.isEmpty() ? cell->getBounds() : r.getUnion (cell->getBounds());
        return r;
    };
    std::vector<Step> steps {
        { swell::tr ("The chord palette", "La palette d'accords", "La paleta de acordes"),
          swell::tr ("Click a chord to hear it. Drag it into the progression below, or double-click it to add it at the end.",
                     "Clique sur un accord pour l'écouter. Glisse-le dans la progression en bas, ou double-clique pour l'ajouter à la fin.",
                     "Haz clic en un acorde para escucharlo. Arrástralo a la progresión de abajo, o haz doble clic para añadirlo al final."),
          paletteBounds, [this] { showView (0); } },
        { swell::tr ("Your progression", "Ta progression", "Tu progresión"),
          swell::tr ("Click a chord to select it: LENGTH, OCTAVE and INV. change its length, its height and its inversion, EDIT its type. "
                     "Drag a block to move it, drag its right edge to make it longer.",
                     "Clique sur un accord pour le choisir : DURÉE, OCTAVE et RENV. changent sa durée, sa hauteur et son renversement, MODIFIER son type. "
                     "Glisse un bloc pour le déplacer, tire son bord droit pour l'allonger.",
                     "Haz clic en un acorde para elegirlo: DURACIÓN, OCTAVE e INV. cambian su duración, su altura y su inversión, EDITAR su tipo. "
                     "Arrastra un bloque para moverlo, tira de su borde derecho para alargarlo."),
          [this, around] { return around ({ &lane, &durationStepper, &clearButton }); }, [this] { showView (0); } },
        { swell::tr ("Result", "Résultat", "Resultado"),
          swell::tr ("Every note played by the progression. Click a note to delete it: it stays dotted, click it again to bring it back.",
                     "Toutes les notes jouées par la progression. Clique sur une note pour la supprimer : elle reste en pointillés, un autre clic la remet.",
                     "Todas las notas que toca la progresión. Haz clic en una nota para borrarla: queda punteada, otro clic la recupera."),
          [this] { return resultRoll.getBounds(); }, [this] { showView (1); } },
        { "Capture",
          swell::tr ("Turns a sample or a recorded track into MIDI notes (AI). Drop an audio file here, choose the bars, listen, then drag the MIDI.",
                     "Transforme un sample ou une piste enregistrée en notes MIDI (IA). Dépose un fichier audio ici, choisis les mesures, écoute, puis glisse le MIDI.",
                     "Convierte un sample o una pista grabada en notas MIDI (IA). Suelta aquí un archivo de audio, elige los compases, escucha y arrastra el MIDI."),
          // The tab, the buttons and the waveform: the bubble goes under them
          [this] { return captureTab.getBounds().getUnion (capturePanel.getBounds().withHeight (capturePanel.getWaveBottom() - 2)); }, [this] { showView (2); } },
        { swell::tr ("DRAG MIDI", "GLISSER MIDI", "ARRASTRAR MIDI"),
          swell::tr ("Drag this button into your DAW to drop the progression as a MIDI file. The arrow on its left chooses what goes in: chords and bass, two tracks, chords or bass only.",
                     "Glisse ce bouton dans ton DAW pour y déposer la progression en MIDI. La flèche à sa gauche choisit le contenu : accords et basse, deux pistes, accords ou basse seuls.",
                     "Arrastra este botón a tu DAW para soltar la progresión en MIDI. La flecha a su izquierda elige el contenido: acordes y bajo, dos pistas, solo acordes o solo bajo."),
          [this, around] { return around ({ &dragContentButton, &midiButton }); }, [this] { showView (0); } },
        { swell::tr ("Settings", "Paramètres", "Ajustes"),
          swell::tr ("Theme colour, window size, language... and this tutorial, if you want to see it again.",
                     "Couleur du thème, taille de la fenêtre, langue... et ce tutoriel, si tu veux le revoir.",
                     "Color del tema, tamaño de la ventana, idioma... y este tutorial, si quieres volver a verlo."),
          [this] { return settingsButton.getBounds(); }, [this] { showView (0); } },
    };
    if (tutorial == nullptr) viewBeforeTutorial = view;
    tutorial = std::make_unique<TutorialOverlay> (std::move (steps));
    // SafePointer made out here: MSVC reads 'this' inside a nested lambda's init-capture as the outer lambda.
    tutorial->onClose = [safe = Component::SafePointer<SwellChordMotionEditor> (this)] (bool)
    {
        MessageManager::callAsync ([safe] { if (safe != nullptr) safe->closeTutorial (true); });
    };
    content.addAndMakeVisible (*tutorial);
    tutorial->setBounds (0, 0, baseWidth, baseHeight);
    tutorial->show (step);
    tutorial->grabKeyboardFocus();
}

void SwellChordMotionEditor::closeTutorial (bool remember)
{
    if (tutorial == nullptr) return;
    tutorial.reset();
    showView (viewBeforeTutorial);
    if (remember) SwellSettings::setTutorialSeen();
}

SwellChordMotionEditor::~SwellChordMotionEditor()
{
    stopTimer();
    tutorial.reset();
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
                                                          c ? ChordEngine::romanNumeral (*c, key, scale) : String(),
                                                          accent);
        }

    paletteTitle = swell::tr ("Chords in ", "Accords en ", "Acordes en ") + ChordEngine::keyNames[key] + " " + DisplayNames::scaleName (ChordEngine::scaleNames[scale]);
    content.repaint (paletteTitleArea);
    lane.refresh();
}

void SwellChordMotionEditor::showView (int newView)
{
    view = newView;
    const bool show = view == 1;
    resultVisible = show;
    chordsTab.setToggleState (view == 0, dontSendNotification);
    resultTab.setToggleState (view == 1, dontSendNotification);
    captureTab.setToggleState (view == 2, dontSendNotification);
    for (auto& cell : cells) { cell->release(); cell->setVisible (view == 0); }
    holdButton.setVisible (view == 0);
    restoreButton.setVisible (show && proc.countDeletedNotes() > 0);
    resultRoll.setVisible (show);
    if (show) resultRoll.refresh();
    // CAPTURE takes the place of the keyboard and the palette; its playback stops when leaving it
    keyboard.setVisible (view != 2);
    capturePanel.setVisible (view == 2);
    if (view != 2) proc.capture.listen = false;
    content.repaint();
}

bool SwellChordMotionEditor::isInterestedInFileDrag (const StringArray& files)
{
    for (const auto& f : files)
        if (swell::capture::CaptureEngine::canLoad (f)) return true;
    return false;
}

void SwellChordMotionEditor::fileDragEnter (const StringArray&, int, int)
{
    showView (2);
    capturePanel.setDropHighlight (true);
}

void SwellChordMotionEditor::fileDragExit (const StringArray&)
{
    capturePanel.setDropHighlight (false);
}

void SwellChordMotionEditor::filesDropped (const StringArray& files, int, int)
{
    capturePanel.setDropHighlight (false);
    for (const auto& f : files)
        if (swell::capture::CaptureEngine::canLoad (f))
        {
            showView (2);
            capturePanel.openFile (File (f));
            return;
        }
}

void SwellChordMotionEditor::showLicences()
{
    const String licence (BinaryData::LICENSE, (size_t) BinaryData::LICENSESize);
    auto* editor = new TextEditor();
    editor->setMultiLine (true);
    editor->setReadOnly (true);
    editor->setScrollbarsShown (true);
    editor->setFont (swellFont (12.0f));
    editor->setText (swell::tr ("CAPTURE uses the Basic Pitch transcription model, Copyright 2022 Spotify AB, under the Apache License 2.0 "
                                "(https://github.com/spotify/basic-pitch). The model runs inside the plug-in: your audio never leaves your computer.",
                                "CAPTURE utilise le modèle de transcription Basic Pitch, Copyright 2022 Spotify AB, sous licence Apache 2.0 "
                                "(https://github.com/spotify/basic-pitch). Le modèle tourne dans le plugin : ton audio ne quitte jamais ton ordinateur.",
                                "CAPTURE usa el modelo de transcripción Basic Pitch, Copyright 2022 Spotify AB, bajo la licencia Apache 2.0 "
                                "(https://github.com/spotify/basic-pitch). El modelo se ejecuta dentro del plugin: tu audio nunca sale de tu ordenador.")
                     + "\n\n" + licence);
    editor->setSize (560, 420);
    DialogWindow::LaunchOptions options;
    options.content.setOwned (editor);
    options.dialogTitle = swell::tr ("Third-party licences", "Licences tierces", "Licencias de terceros");
    options.dialogBackgroundColour = panel;
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.launchAsync();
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
    const auto prog = proc.getProgression();
    midiButton.setEnabled (! prog.empty());
    const int index = lane.getSelected();
    const bool hasSelection = isPositiveAndBelow (index, (int) prog.size());
    for (auto* c : std::initializer_list<Component*> { &editButton, &deleteButton, &durationStepper, &octaveStepper, &inversionStepper })
        c->setEnabled (hasSelection);
    if (hasSelection)
    {
        const auto& chord = prog[(size_t) index];
        durationStepper.setValueText (beatsText (chord.beats));
        octaveStepper.setValueText ((chord.octave > 0 ? "+" : "") + String (chord.octave));
        inversionStepper.setValueText (String (chord.inversion));
    }

    const int deleted = proc.countDeletedNotes();
    restoreButton.setButtonText (swell::tr ("RESTORE", "REMETTRE", "RECUPERAR") + " (" + String (deleted) + ")");
    restoreButton.setVisible (resultVisible && deleted > 0);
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
    if (SwellColours::themeVersion.load() != lastThemeVersion)
        applyThemeColours();   // the theme was changed in another window
    if (swell::language() != shownLanguage)
        applyLanguage();       // the language was changed in another window
    lane.setPlaying (proc.currentChord.load());
    const bool dawPlays = proc.hostPlayingNow.load();
    followHostButton.setLive (dawPlays);
    playButton.setLit (dawPlays);
    undoButton.setEnabled (proc.undoManager.canUndo());
    redoButton.setEnabled (proc.undoManager.canRedo());
    const bool synced = proc.hostSynced.load();
    bpmSlider.setVisible (! synced);
    hostBpmDisplay.setVisible (synced);
    bpmLabel.setText (synced ? swell::tr ("SYNC", "SYNC", "SINC") : juce::String ("TEMPO"), dontSendNotification);
    bpmLabel.setColour (Label::textColourId, synced ? accent : dim);
    if (synced)
    {
        const double bpm = proc.currentBpm.load();
        const bool whole = std::abs (bpm - std::round (bpm)) < 0.005;
        hostBpmDisplay.setText (String (bpm, whole ? 0 : 2) + " BPM", dontSendNotification);
    }

    if (swellKeyFlashUntil != 0 && Time::getMillisecondCounter() > swellKeyFlashUntil)
    {
        swellKeyFlashUntil = 0;
        swellKeyButton.setButtonText (swell::tr ("LINK TO SWELL KEY", "LIER À SWELL KEY", "VINCULAR A SWELL KEY"));
    }
}

void SwellChordMotionEditor::paint (Graphics& g)
{
    g.fillAll (background);
}

void SwellChordMotionEditor::paintContent (Graphics& g)
{
    const auto all = Rectangle<float> ((float) baseWidth, (float) baseHeight);
    g.setGradientFill (ColourGradient (background, 0.0f, 0.0f, backgroundLow, 0.0f, all.getBottom(), false));
    g.fillAll();
    // Soft glows of the theme: behind the logo, and lower right
    g.setGradientFill (ColourGradient (accent.withAlpha (0.13f), 90.0f, 20.0f, accent.withAlpha (0.0f), 90.0f + 420.0f, 20.0f, true));
    g.fillRect (all);
    g.setGradientFill (ColourGradient (accent2.withAlpha (0.06f), all.getRight() - 60.0f, all.getBottom() - 40.0f,
                                       accent2.withAlpha (0.0f), all.getRight() - 60.0f - 460.0f, all.getBottom() - 40.0f, true));
    g.fillRect (all);

    // Header, with a line of the theme gradient under it
    auto head = headerArea.toFloat().expanded (22.0f, 13.0f);
    g.setColour (panel.withAlpha (0.55f));
    g.fillRect (head);
    const float lineY = (float) headerArea.getBottom() + 6.0f;
    g.setGradientFill (ColourGradient (accent.withAlpha (0.9f), 0.0f, lineY, accent2.withAlpha (0.0f), all.getRight() * 0.85f, lineY, false));
    g.fillRect (0.0f, lineY - 0.5f, all.getRight(), 1.5f);

    drawSwellLogo (g, headerArea.toFloat().withWidth (40.0f).withSizeKeepingCentre (40.0f, 40.0f));

    g.setColour (text);
    g.setFont (swellFont (26.0f, true));
    g.drawText ("SWELL", headerArea.getX() + 50, headerArea.getY() + 2, 170, 26, Justification::centredLeft);

    auto subtitle = swellFont (11.0f, true);
    subtitle.setExtraKerningFactor (0.22f);
    g.setFont (subtitle);
    // Solid colour: text drawn with a gradient fill spills over the whole window in the software renderer
    g.setColour (accent);
    g.drawText ("CHORD MOTION", headerArea.getX() + 51, headerArea.getY() + 28, 170, 14, Justification::centredLeft);

    // Palette / Result panel (CAPTURE draws its own)
    const auto panelArea = paletteArea.expanded (6).toFloat();
    if (view != 2)
    {
        g.setGradientFill (ColourGradient (panel.withAlpha (0.9f), 0.0f, panelArea.getY(), backgroundLow.withAlpha (0.9f), 0.0f, panelArea.getBottom(), false));
        g.fillRoundedRectangle (panelArea, 10.0f);
        g.setColour (border.withAlpha (0.7f));
        g.drawRoundedRectangle (panelArea.reduced (0.5f), 10.0f, 1.0f);
    }

    // Section titles, each with a small bar of the theme
    auto title = [&g] (const String& t, Rectangle<int> area)
    {
        g.setGradientFill (ColourGradient (accent, 0.0f, (float) area.getY(), accent2, 0.0f, (float) area.getBottom(), false));
        g.fillRoundedRectangle ((float) area.getX(), (float) area.getCentreY() - 7.0f, 3.0f, 14.0f, 1.5f);
        g.setColour (text);
        g.setFont (swellFont (15.0f, true));
        g.drawText (t, area.withTrimmedLeft (10), Justification::centredLeft);
    };
    if (view != 2)
    {
        title (resultVisible ? swell::tr ("Result", "Résultat", "Resultado") : swell::tr ("Chord palette", "Palette d'accords", "Paleta de acordes"), paletteTitleArea);
        g.setFont (swellFont (14.0f, true));
        g.setColour (dim);
        const int rightButtons = resultVisible ? (restoreButton.isVisible() ? restoreButton.getWidth() + 10 : 0) : 88;
        g.drawText (resultVisible ? resultRoll.selection : paletteTitle,
                    paletteTitleArea.withTrimmedLeft (180).withTrimmedRight (rightButtons), Justification::centredRight);
    }
    title (swell::tr ("Progression", "Progression", "Progresión"), progressionTitleArea);

    auto footer = Rectangle<int> (baseWidth, baseHeight).removeFromBottom (24).reduced (22, 0);
    g.setFont (swellFont (11.5f));
    g.setColour (dim.withAlpha (0.7f));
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
        auto row = headerArea.withTrimmedLeft (230).reduced (0, 5);
        settingsButton.setBounds (row.removeFromRight (36));
        row.removeFromRight (8);
        playButton.setBounds (row.removeFromRight (60));
        row.removeFromRight (8);
        // Transport: the DAW sync switch sits next to the play button (hidden in the Standalone)
        if (proc.wrapperType != AudioProcessor::wrapperType_Standalone)
        {
            followHostButton.setBounds (row.removeFromRight (134));
            row.removeFromRight (12);
        }
        redoButton.setBounds (row.removeFromRight (40));
        row.removeFromRight (4);
        undoButton.setBounds (row.removeFromRight (40));
        row.removeFromRight (20);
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
        velocitySlider.setBounds (row.removeFromRight (96));
        velocityLabel.setBounds (row.removeFromRight (44).withTrimmedRight (8));
    }

    area.removeFromTop (10);
    auto tabs = area.removeFromTop (28);
    chordsTab.setBounds (tabs.removeFromLeft (88));
    tabs.removeFromLeft (4);
    resultTab.setBounds (tabs.removeFromLeft (88));
    tabs.removeFromLeft (4);
    captureTab.setBounds (tabs.removeFromLeft (92));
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
    restoreButton.setBounds (paletteTitleArea.withWidth (130).withX (paletteTitleArea.getRight() - 130));
    area.removeFromTop (8);
    constexpr int rowHeight = 44, gap = 4;
    paletteArea = area.removeFromTop (4 * rowHeight + 3 * gap);
    resultRoll.setBounds (paletteArea);
    // CAPTURE covers the keyboard, the palette title and the palette
    capturePanel.setBounds (paletteArea.getX() - 6, keyboard.getY(), paletteArea.getWidth() + 12, paletteArea.getBottom() + 6 - keyboard.getY());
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
        progressionTitleArea = row.removeFromLeft (130);
        midiButton.setBounds (row.removeFromRight (150));
        row.removeFromRight (4);
        dragContentButton.setBounds (row.removeFromRight (26));
        row.removeFromRight (12);
        clearButton.setBounds (row.removeFromRight (80));
        row.removeFromRight (6);
        deleteButton.setBounds (row.removeFromRight (34));
        row.removeFromRight (6);
        editButton.setBounds (row.removeFromRight (82));
        row.removeFromRight (12);
        inversionStepper.setBounds (row.removeFromRight (118));
        row.removeFromRight (6);
        octaveStepper.setBounds (row.removeFromRight (130));
        row.removeFromRight (6);
        durationStepper.setBounds (row.removeFromRight (140));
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
