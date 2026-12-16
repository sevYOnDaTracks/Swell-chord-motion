#pragma once
// Guided tour shown at the first opening of the plug-in (and again from Settings): the window is dimmed,
// one area at a time is framed, and a bubble next to it says what it does. Next / Skip, Return / Escape.
// Sober: graphite bubble, the theme colour only on the frame and the step number.

#include "SwellLookAndFeel.h"

class TutorialOverlay : public juce::Component
{
public:
    struct Step
    {
        juce::String title, body;
        std::function<juce::Rectangle<int>()> target;   // in the overlay's coordinates
        std::function<void()> enter;                   // shows the right view before the step
    };

    std::function<void (bool finished)> onClose;

    explicit TutorialOverlay (std::vector<Step> tourSteps) : steps (std::move (tourSteps))
    {
        setWantsKeyboardFocus (true);
        nextButton.onClick = [this] { next(); };
        skipButton.onClick = [this] { close (false); };
        addAndMakeVisible (nextButton);
        addAndMakeVisible (skipButton);
    }

    void show (int step)
    {
        index = juce::jlimit (0, juce::jmax (0, (int) steps.size() - 1), step);
        if (steps.empty()) return;
        if (steps[(size_t) index].enter) steps[(size_t) index].enter();
        nextButton.setButtonText (index == (int) steps.size() - 1 ? swell::tr ("Done", "Terminer", "Terminar")
                                                                  : swell::tr ("Next", "Suivant", "Siguiente"));
        skipButton.setButtonText (swell::tr ("Skip", "Passer", "Saltar"));
        skipButton.setVisible (index < (int) steps.size() - 1);
        layout();
        repaint();
    }

    int getStep() const { return index; }

    void resized() override { layout(); }

    void paint (juce::Graphics& g) override
    {
        using namespace SwellColours;
        if (steps.empty()) return;

        // Dimmed window with a hole around the area of the step
        juce::Path shade;
        shade.addRectangle (getLocalBounds().toFloat());
        shade.addRoundedRectangle (hole, 9.0f);
        shade.setUsingNonZeroWinding (false);
        g.setColour (backgroundLow.withAlpha (0.72f));
        g.fillPath (shade);
        g.setColour (accent.withAlpha (0.9f));
        g.drawRoundedRectangle (hole, 9.0f, 1.6f);

        // Bubble, with a small tip towards the area
        juce::Path shape;
        shape.addRoundedRectangle (bubble, 10.0f);
        if (hasTip)
        {
            juce::Path t;
            t.addTriangle (tip.getStartX(), tip.getStartY(), tip.getEndX(), tip.getEndY(), tipPoint.x, tipPoint.y);
            shape.addPath (t);
        }
        juce::DropShadow (juce::Colours::black.withAlpha (0.5f), 18, { 0, 4 }).drawForPath (g, shape);
        g.setColour (panelLight);
        g.fillPath (shape);
        g.setColour (border.brighter (0.15f));
        g.strokePath (shape, juce::PathStrokeType (1.0f));

        const auto& s = steps[(size_t) index];
        auto inside = bubble.reduced (16.0f, 12.0f);
        auto top = inside.removeFromTop (20.0f);
        g.setFont (swellFont (11.0f, true));
        g.setColour (accent);
        const auto counter = juce::String (index + 1) + " / " + juce::String ((int) steps.size());
        g.drawText (counter, top.removeFromRight (44.0f), juce::Justification::centredRight);
        g.setColour (SwellColours::text);
        g.setFont (swellFont (15.0f, true));
        g.drawText (s.title, top, juce::Justification::centredLeft);
        inside.removeFromTop (6.0f);
        bodyLayout.draw (g, inside.withHeight (bodyLayout.getHeight()));
    }

    void mouseDown (const juce::MouseEvent&) override {}   // the window stays still during the tour

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey) { close (false); return true; }
        if (key == juce::KeyPress::returnKey || key == juce::KeyPress::rightKey || key == juce::KeyPress::spaceKey) { next(); return true; }
        if (key == juce::KeyPress::leftKey && index > 0) { show (index - 1); return true; }
        return false;
    }

private:
    static constexpr float bubbleWidth = 330.0f, gapToArea = 14.0f;

    void next()
    {
        if (index + 1 < (int) steps.size()) show (index + 1);
        else close (true);
    }

    void close (bool finished)
    {
        if (onClose) onClose (finished);   // the editor deletes this overlay
    }

    void layout()
    {
        if (steps.empty() || getWidth() <= 0) return;
        const auto bounds = getLocalBounds().toFloat().reduced (10.0f);
        const auto& s = steps[(size_t) index];
        hole = (s.target ? s.target() : juce::Rectangle<int>()).toFloat().expanded (6.0f).getIntersection (getLocalBounds().toFloat().reduced (2.0f));

        juce::AttributedString text;
        text.append (s.body, swellFont (12.5f), SwellColours::dim.brighter (0.25f));
        text.setLineSpacing (3.0f);
        bodyLayout.createLayout (text, bubbleWidth - 32.0f);
        const float height = 12.0f + 20.0f + 6.0f + bodyLayout.getHeight() + 14.0f + 28.0f + 14.0f;

        // Below the area, else above, else beside it (left or right), always inside the window
        juce::Rectangle<float> b (bubbleWidth, height);
        const float roomBelow = bounds.getBottom() - hole.getBottom(), roomAbove = hole.getY() - bounds.getY();
        hasTip = false;
        if (roomBelow >= height + gapToArea || roomAbove >= height + gapToArea)
        {
            const bool below = roomBelow >= height + gapToArea;
            b.setCentre (hole.getCentreX(), 0.0f);
            b.setY (below ? hole.getBottom() + gapToArea : hole.getY() - gapToArea - height);
            b = b.constrainedWithin (bounds);
            const float x = juce::jlimit (b.getX() + 20.0f, b.getRight() - 20.0f, hole.getCentreX());
            const float edge = below ? b.getY() : b.getBottom();
            tip = { x - 8.0f, edge, x + 8.0f, edge };
            hasTip = true;
            tipPoint = { x, below ? edge - 9.0f : edge + 9.0f };
        }
        else
        {
            const bool right = bounds.getRight() - hole.getRight() >= bubbleWidth + gapToArea;
            b.setX (right ? hole.getRight() + gapToArea : hole.getX() - gapToArea - bubbleWidth);
            b.setCentre (b.getCentreX(), hole.getCentreY());
            b = b.constrainedWithin (bounds);
            if (! b.intersects (hole))
            {
                const float y = juce::jlimit (b.getY() + 20.0f, b.getBottom() - 20.0f, hole.getCentreY());
                const float edge = right ? b.getX() : b.getRight();
                tip = { edge, y - 8.0f, edge, y + 8.0f };
                hasTip = true;
                tipPoint = { right ? edge - 9.0f : edge + 9.0f, y };
            }
        }
        bubble = b;

        auto row = bubble.reduced (16.0f, 14.0f).removeFromBottom (28.0f).toNearestInt();
        nextButton.setBounds (row.removeFromRight (110));
        row.removeFromRight (8);
        skipButton.setBounds (row.removeFromRight (90));
    }

    std::vector<Step> steps;
    int index = 0;
    juce::Rectangle<float> hole, bubble;
    juce::Line<float> tip;
    bool hasTip = false;
    juce::Point<float> tipPoint;
    juce::TextLayout bodyLayout;
    juce::TextButton nextButton, skipButton;
};
