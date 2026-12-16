#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include "BinaryData.h"
#include "SwellLang.h"

// Swell's graphite surfaces with a colour theme chosen in the settings (orange by default).
// The theme colours change at run time: every open window repaints with the new ones.
namespace SwellColours
{
inline const juce::Colour background   { 0xff111114 };
inline const juce::Colour backgroundLow{ 0xff0b0b0e };
inline const juce::Colour panel        { 0xff19191e };
inline const juce::Colour panelLight   { 0xff232329 };
inline const juce::Colour control      { 0xff141418 };
inline const juce::Colour border       { 0xff34343c };
inline const juce::Colour track        { 0xff2c2c33 };
inline const juce::Colour text         { 0xfff3f2f6 };
inline const juce::Colour dim          { 0xffaeadb6 };
inline const juce::Colour pad          { 0xff1f1f25 };
inline const juce::Colour triadPad     { 0xff2a2a31 };
inline const juce::Colour buttonFace   { 0xff24242a };

// Theme colours
inline juce::Colour accent   { 0xffff8c39 };   // main colour: playhead, active buttons, chord notes
inline juce::Colour accent2  { 0xffffc14d };   // second colour of the gradients, bass notes
inline juce::Colour orange   { 0xffff8c39 };   // same as accent (older name)
inline juce::Colour activePad{ 0xffff8c39 };
inline juce::Colour chordKey { 0xffff8c39 };
inline juce::Colour bassKey  { 0xffffc14d };
inline juce::Colour cursor   { 0xffff8c39 };

struct Theme { const char* en; const char* fr; const char* es; juce::uint32 main, second; };
inline const std::vector<Theme>& themes()
{
    static const std::vector<Theme> list {
        { "Swell Orange", "Orange Swell", "Naranja Swell", 0xffff8c39, 0xffffc14d },
        { "Ocean Cyan",   "Cyan océan",   "Cian océano",   0xff22d3ee, 0xff6d8bff },
        { "Ultra Violet", "Ultra violet", "Ultravioleta",  0xffa78bfa, 0xfff472b6 },
        { "Neon Pink",    "Rose néon",    "Rosa neón",     0xfff472b6, 0xffff8f6b },
        { "Emerald",      "Émeraude",     "Esmeralda",     0xff34d399, 0xff7dd3fc },
        { "Gold",         "Or",           "Oro",           0xfff5c542, 0xffff9d3d },
    };
    return list;
}

inline std::atomic<int> themeIndex { 0 }, themeVersion { 0 };

inline void applyTheme (int index)
{
    const auto& t = themes()[(size_t) juce::jlimit (0, (int) themes().size() - 1, index)];
    accent = orange = activePad = chordKey = cursor = juce::Colour (t.main);
    accent2 = bassKey = juce::Colour (t.second);
    themeIndex = juce::jlimit (0, (int) themes().size() - 1, index);
    ++themeVersion;
}

} // namespace SwellColours

// The settings shared by every Swell Chord Motion window, whatever the project:
// ~/Library/Application Support/Swell Audio/Swell Chord Motion.settings (AppData on Windows)
namespace SwellSettings
{
// Opened only to read or write, then closed: no object or timer outlives the plug-in in the DAW
inline juce::PropertiesFile::Options options()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "Swell Chord Motion";
    o.folderName = "Swell Audio";
    o.filenameSuffix = ".settings";
    o.osxLibrarySubFolder = "Application Support";
    o.millisecondsBeforeSaving = -1;   // saved right away by saveTheme()
    return o;
}

// Theme colour and language of the plug-in, read once per process (the editor and the parameters need them)
inline void loadTheme()
{
    static bool loaded = false;
    if (! loaded)
    {
        loaded = true;
        juce::PropertiesFile settings (options());
        SwellColours::applyTheme (settings.getIntValue ("theme", 0));
        // "" = follow the Swell Audio app; "en", "fr" or "es" = chosen in the plug-in, which wins
        const auto code = settings.getValue ("language");
        if (code.isNotEmpty()) swell::setLanguageOverride (swell::languageFromCode (code));
    }
}

inline void saveTheme (int index)
{
    SwellColours::applyTheme (index);
    juce::PropertiesFile settings (options());
    settings.setValue ("theme", index);
    settings.saveIfNeeded();
}

// -1 = follow the app again
inline void saveLanguage (int lang)
{
    swell::setLanguageOverride (lang);
    juce::PropertiesFile settings (options());
    if (lang < 0) settings.removeValue ("language");
    else          settings.setValue ("language", swell::languageCode (lang));
    settings.saveIfNeeded();
}

// The guided tour is shown once, at the first opening of the plug-in
inline bool tutorialSeen()
{
    juce::PropertiesFile settings (options());
    return settings.getBoolValue ("tutorialSeen", false);
}

inline void setTutorialSeen()
{
    juce::PropertiesFile settings (options());
    settings.setValue ("tutorialSeen", true);
    settings.saveIfNeeded();
}
} // namespace SwellSettings

inline juce::Font swellFont (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
}

// Product icon with the original Swell mark above a piano keyboard.
inline void drawSwellLogo (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto logo = juce::ImageCache::getFromMemory (BinaryData::chord_motion_icon_png, BinaryData::chord_motion_icon_pngSize);
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (logo, r, juce::RectanglePlacement::centred);
}

// Gradient of the theme, left to right
inline juce::ColourGradient themeGradient (juce::Rectangle<float> r, float alpha = 1.0f)
{
    return juce::ColourGradient (SwellColours::accent.withMultipliedAlpha (alpha), r.getX(), r.getCentreY(),
                                 SwellColours::accent2.withMultipliedAlpha (alpha), r.getRight(), r.getCentreY(), false);
}

// A raised surface: lighter at the top, with a hairline border
inline void drawSurface (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour base, float radius, juce::Colour outline)
{
    g.setGradientFill (juce::ColourGradient (base.brighter (0.07f), 0.0f, r.getY(), base.darker (0.12f), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, radius);
    g.setColour (outline);
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

// Icons drawn as paths, in a unit square
namespace SwellIcons
{
enum Kind { undo, redo, play, stop, gear, trash, link };

inline void draw (juce::Graphics& g, Kind kind, juce::Rectangle<float> box, juce::Colour colour)
{
    const auto s = juce::jmin (box.getWidth(), box.getHeight());
    const auto area = box.withSizeKeepingCentre (s, s);
    auto P = [&area, s] (float x, float y) { return juce::Point<float> (area.getX() + x * s, area.getY() + y * s); };
    const juce::PathStrokeType stroke (s * 0.11f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (colour);
    juce::Path p;

    if (kind == undo || kind == redo)
    {
        const bool flip = kind == redo;
        auto X = [flip] (float x) { return flip ? 1.0f - x : x; };
        p.startNewSubPath (P (X (0.80f), 0.80f));
        p.lineTo (P (X (0.80f), 0.60f));
        p.cubicTo (P (X (0.80f), 0.40f), P (X (0.66f), 0.33f), P (X (0.48f), 0.33f));
        p.lineTo (P (X (0.22f), 0.33f));
        p.startNewSubPath (P (X (0.37f), 0.17f));
        p.lineTo (P (X (0.21f), 0.33f));
        p.lineTo (P (X (0.37f), 0.49f));
        g.strokePath (p, stroke);
    }
    else if (kind == play)
    {
        p.addTriangle (P (0.30f, 0.18f), P (0.30f, 0.82f), P (0.84f, 0.50f));
        g.fillPath (p, juce::AffineTransform());
        g.strokePath (p, juce::PathStrokeType (s * 0.06f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else if (kind == stop)
    {
        g.fillRoundedRectangle (juce::Rectangle<float> (P (0.24f, 0.24f), P (0.76f, 0.76f)), s * 0.08f);
    }
    else if (kind == gear)
    {
        // Eight teeth, and a ring around an open centre
        const auto c = P (0.5f, 0.5f);
        for (int k = 0; k < 8; ++k)
        {
            juce::Path tooth;
            tooth.addRoundedRectangle (-s * 0.085f, -s * 0.47f, s * 0.17f, s * 0.2f, s * 0.04f);
            p.addPath (tooth, juce::AffineTransform::rotation ((float) k * juce::MathConstants<float>::pi / 4.0f).translated (c));
        }
        g.fillPath (p);
        juce::Path ring;
        ring.addEllipse (c.x - s * 0.235f, c.y - s * 0.235f, s * 0.47f, s * 0.47f);
        g.strokePath (ring, juce::PathStrokeType (s * 0.2f));
    }
    else if (kind == trash)
    {
        p.startNewSubPath (P (0.20f, 0.28f));
        p.lineTo (P (0.80f, 0.28f));
        p.startNewSubPath (P (0.40f, 0.28f));
        p.lineTo (P (0.42f, 0.17f));
        p.lineTo (P (0.58f, 0.17f));
        p.lineTo (P (0.60f, 0.28f));
        p.startNewSubPath (P (0.28f, 0.36f));
        p.lineTo (P (0.32f, 0.84f));
        p.lineTo (P (0.68f, 0.84f));
        p.lineTo (P (0.72f, 0.36f));
        g.strokePath (p, juce::PathStrokeType (s * 0.09f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else if (kind == link)
    {
        for (int k = 0; k < 2; ++k)
        {
            juce::Path ring;
            ring.addRoundedRectangle (-s * 0.27f, -s * 0.13f, s * 0.54f, s * 0.26f, s * 0.13f);
            const auto at = k == 0 ? P (0.36f, 0.58f) : P (0.64f, 0.42f);
            p.addPath (ring, juce::AffineTransform::rotation (-0.6f).translated (at));
        }
        g.strokePath (p, juce::PathStrokeType (s * 0.09f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}
} // namespace SwellIcons

class SwellLookAndFeel : public juce::LookAndFeel_V4
{
public:
    SwellLookAndFeel() { refreshColours(); }

    // After a theme change
    void refreshColours()
    {
        using namespace SwellColours;
        setColour (juce::ResizableWindow::backgroundColourId, background);
        setColour (juce::ComboBox::backgroundColourId, control);
        setColour (juce::ComboBox::outlineColourId, border);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, dim);
        setColour (juce::PopupMenu::backgroundColourId, panelLight);
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::headerTextColourId, accent);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
        setColour (juce::PopupMenu::highlightedTextColourId, backgroundLow);
        setColour (juce::TextButton::buttonColourId, buttonFace);
        setColour (juce::TextButton::buttonOnColourId, accent);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, backgroundLow);
        setColour (juce::Slider::textBoxTextColourId, text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::backgroundColourId, control);
        setColour (juce::Slider::trackColourId, accent);
        setColour (juce::Slider::thumbColourId, accent);
        setColour (juce::Label::textColourId, dim);
        setColour (juce::TooltipWindow::backgroundColourId, panelLight);
        setColour (juce::TooltipWindow::textColourId, text);
        setColour (juce::TooltipWindow::outlineColourId, border);
        setColour (juce::AlertWindow::backgroundColourId, panel);
        setColour (juce::AlertWindow::textColourId, text);
        setColour (juce::AlertWindow::outlineColourId, border);
        setColour (juce::TextEditor::backgroundColourId, control);
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::TextEditor::outlineColourId, border);
        setColour (juce::TextEditor::focusedOutlineColourId, accent);
        setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.35f));
        setColour (juce::CaretComponent::caretColourId, accent);
    }

    void drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) override
    {
        using namespace SwellColours;
        const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
        drawSurface (g, r, box.isMouseOver (true) ? control.brighter (0.08f) : control, 7.0f,
                     box.hasKeyboardFocus (true) ? accent.withAlpha (0.7f) : border);

        const float ax = (float) width - 14.0f, ay = (float) height * 0.5f;
        juce::Path arrow;
        arrow.startNewSubPath (ax - 3.5f, ay - 1.5f);
        arrow.lineTo (ax, ay + 2.0f);
        arrow.lineTo (ax + 3.5f, ay - 1.5f);
        g.setColour (accent.withAlpha (box.isEnabled() ? 0.9f : 0.3f));
        g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return swellFont (14.0f); }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (6, 1, box.getWidth() - 24, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }

    juce::Font getPopupMenuFont() override { return swellFont (14.0f); }

    void drawPopupMenuBackground (juce::Graphics& g, int width, int height) override
    {
        using namespace SwellColours;
        g.fillAll (panelLight);
        g.setColour (border);
        g.drawRect (0, 0, width, height);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& base, bool over, bool down) override
    {
        using namespace SwellColours;
        const auto r = button.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = button.getToggleState();

        if (on)
        {
            // Lit: the theme gradient with a soft glow
            juce::Path shape;
            shape.addRoundedRectangle (r.reduced (1.0f), 7.0f);
            juce::DropShadow (accent.withAlpha (0.35f), 10, {}).drawForPath (g, shape);
            g.setGradientFill (themeGradient (r));
            g.fillRoundedRectangle (r, 7.0f);
            if (over || down)
            {
                g.setColour (juce::Colours::white.withAlpha (down ? 0.0f : 0.12f));
                g.fillRoundedRectangle (r, 7.0f);
            }
            g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.22f), 0.0f, r.getY(),
                                                    juce::Colours::transparentWhite, 0.0f, r.getCentreY(), false));
            g.fillRoundedRectangle (r.reduced (1.0f), 6.0f);
            return;
        }

        auto colour = base;
        if (over) colour = colour.brighter (0.1f);
        if (down) colour = colour.darker (0.1f);
        drawSurface (g, r, colour, 7.0f, over ? accent.withAlpha (0.45f) : border);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float minPos,
                           float maxPos, juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearBar)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, minPos, maxPos, style, slider);
            return;
        }
        using namespace SwellColours;
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (0.5f);
        drawSurface (g, r, slider.isMouseOverOrDragging() ? control.brighter (0.08f) : control, 7.0f, border);
        auto strip = r.reduced (9.0f, 4.5f).removeFromBottom (2.5f);
        const float fraction = (float) slider.valueToProportionOfLength (slider.getValue());
        g.setColour (track);
        g.fillRoundedRectangle (strip, 1.5f);
        if (fraction > 0.0f)
        {
            g.setGradientFill (themeGradient (strip));
            g.fillRoundedRectangle (strip.withWidth (juce::jmax (3.0f, strip.getWidth() * fraction)), 1.5f);
        }
    }

    // The value of a bar slider (VOL 80, VEL 89, TEMPO...) sits above its strip, with a clear gap
    juce::Slider::SliderLayout getSliderLayout (juce::Slider& slider) override
    {
        auto layout = LookAndFeel_V4::getSliderLayout (slider);
        if (slider.getSliderStyle() == juce::Slider::LinearBar)
            layout.textBoxBounds = slider.getLocalBounds().withTrimmedBottom (8);
        return layout;
    }

    juce::Font getTextButtonFont (juce::TextButton&, int) override { return swellFont (13.0f, true); }
};

// A button that shows an icon (UNDO, REDO, PLAY / STOP, settings, delete)
class IconButton : public juce::Button
{
public:
    IconButton (const juce::String& name, SwellIcons::Kind icon, SwellIcons::Kind iconWhenOn = SwellIcons::undo)
        : juce::Button (name), kind (icon), kindOn (iconWhenOn == SwellIcons::undo ? icon : iconWhenOn)
    {
        setTooltip (name);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        using namespace SwellColours;
        getLookAndFeel().drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), over && isEnabled(), down);
        const bool on = getToggleState();
        auto colour = on ? backgroundLow : (isEnabled() ? SwellColours::text : dim.withAlpha (0.35f));
        const float size = (float) juce::jmin (getWidth(), getHeight()) * 0.52f;
        if (lit && ! on)
        {
            // Playing because the DAW plays: theme outline and icon, without the button being pressed
            g.setColour (accent.withAlpha (0.85f));
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 7.0f, 1.5f);
            colour = accent;
        }
        SwellIcons::draw (g, on ? kindOn : kind, getLocalBounds().toFloat().withSizeKeepingCentre (size, size), colour);
    }

    void setLit (bool shouldLight)
    {
        if (shouldLight != lit) { lit = shouldLight; repaint(); }
    }

private:
    SwellIcons::Kind kind, kindOn;
    bool lit = false;
};

// An on / off switch with its label: [ (o-) DAW SYNC ]. Clearer than a lit button for a mode that stays on.
// "live" lights the switch's dot while the DAW plays.
class SwitchButton : public juce::Button
{
public:
    explicit SwitchButton (const juce::String& name) : juce::Button (name) { setClickingTogglesState (true); }

    void setLive (bool isLive)
    {
        if (isLive != live) { live = isLive; repaint(); }
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        using namespace SwellColours;
        const bool on = getToggleState();
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        drawSurface (g, r, down ? control.darker (0.1f) : (over ? control.brighter (0.1f) : control), 7.0f,
                     on ? accent.withAlpha (over ? 0.8f : 0.55f) : (over ? accent.withAlpha (0.45f) : border));

        auto inner = r.reduced (10.0f, 0.0f);
        auto rail = inner.removeFromLeft (30.0f).withSizeKeepingCentre (30.0f, 16.0f);
        g.setColour (on ? accent.withAlpha (0.9f) : dim.withAlpha (0.35f));
        g.fillRoundedRectangle (rail, 8.0f);
        const auto knob = (on ? rail.removeFromRight (16.0f) : rail.removeFromLeft (16.0f)).reduced (2.5f);
        g.setColour (on ? backgroundLow : SwellColours::text.withAlpha (0.85f));
        g.fillEllipse (knob);
        if (on && live)
        {
            g.setColour (accent);
            g.fillEllipse (knob.withSizeKeepingCentre (4.0f, 4.0f));
        }

        inner.removeFromLeft (8.0f);
        g.setColour (on ? SwellColours::text : SwellColours::text.withAlpha (0.6f));
        g.setFont (swellFont (12.5f, true));
        g.drawFittedText (getButtonText(), inner.toNearestInt(), juce::Justification::centredLeft, 1);
    }

private:
    bool live = false;
};
