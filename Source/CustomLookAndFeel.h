#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace Theme
{
    const juce::Colour outside   { 0xff17151e };
    const juce::Colour panelTop  { 0xff37313f };
    const juce::Colour panelBase { 0xff2a2533 };
    const juce::Colour line      { 0xff17141d };
    const juce::Colour violet    { 0xffa978ff };
    const juce::Colour lavender  { 0xffd3b8ff };
    const juce::Colour cyan      { 0xff6fe3ff };
    const juce::Colour magenta   { 0xffd565f0 };
    const juce::Colour text      { 0xffe8e4f0 };
    const juce::Colour textDim   { 0xffa59eb3 };

    inline juce::Font font (float height, bool bold = false)
    {
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
    }

    /** Trazo con halo de neón. */
    inline void glowStroke (juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width)
    {
        const auto stroke = [&] (float w, float alpha)
        {
            g.setColour (colour.withAlpha (alpha));
            g.strokePath (path, juce::PathStrokeType (w, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
        };

        stroke (width * 3.4f, 0.07f);
        stroke (width * 2.2f, 0.14f);
        stroke (width * 1.5f, 0.24f);
        stroke (width, 1.0f);
    }
}

//==============================================================================
class CustomLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    CustomLookAndFeel()
    {
        setDefaultSansSerifTypefaceName (
           #if JUCE_WINDOWS
            "Segoe UI"
           #else
            juce::Font::getDefaultSansSerifFontName()
           #endif
        );

        setColour (juce::PopupMenu::backgroundColourId, Theme::panelBase);
        setColour (juce::PopupMenu::textColourId, Theme::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Theme::violet.withAlpha (0.45f));
    }

    //==========================================================================
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
        const auto c = bounds.getCentre();
        const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
        const float arcRadius = size * 0.5f - 8.0f;
        const float bodyRadius = arcRadius - 11.0f;
        const float angle = startAngle + pos * (endAngle - startAngle);

        // Pista y anillo luminoso
        juce::Path track;
        track.addCentredArc (c.x, c.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
        g.setColour (juce::Colour (0xff4a4357));
        g.strokePath (track, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));

        if (pos > 0.001f)
        {
            juce::Path value;
            value.addCentredArc (c.x, c.y, arcRadius, arcRadius, 0.0f, startAngle, angle, true);
            Theme::glowStroke (g, value, slider.isMouseOverOrDragging() ? Theme::lavender : Theme::violet, 4.5f);
        }

        juce::Path tick;
        tick.startNewSubPath (c.getPointOnCircumference (arcRadius - 5.0f, angle));
        tick.lineTo (c.getPointOnCircumference (arcRadius + 6.0f, angle));
        Theme::glowStroke (g, tick, Theme::lavender, 3.0f);

        // Sombra
        const auto body = juce::Rectangle<float> (bodyRadius * 2.0f, bodyRadius * 2.0f).withCentre (c);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillEllipse (body.expanded (3.0f).translated (0.0f, 5.0f));

        // Borde estriado
        g.setGradientFill ({ juce::Colour (0xff57505f), c.x, body.getY(),
                             juce::Colour (0xff141118), c.x, body.getBottom(), false });
        g.fillEllipse (body);

        for (int i = 0; i < 64; ++i)
        {
            const float a = juce::MathConstants<float>::twoPi * static_cast<float> (i) / 64.0f;
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.drawLine ({ c.getPointOnCircumference (bodyRadius - 5.0f, a),
                          c.getPointOnCircumference (bodyRadius - 0.5f, a) }, 1.2f);
        }

        // Cara metálica cepillada
        const auto face = body.reduced (6.0f);
        const float faceRadius = face.getWidth() * 0.5f;
        g.setGradientFill ({ juce::Colour (0xff77707e), face.getX(), face.getY(),
                             juce::Colour (0xff2a262f), face.getRight(), face.getBottom(), false });
        g.fillEllipse (face);

        for (int i = 0; i < 180; ++i)
        {
            const float a = juce::MathConstants<float>::twoPi * static_cast<float> (i) / 180.0f;
            const float shine = std::cos (2.0f * (a - 0.75f));
            const float grainAlpha = (i % 3 == 0) ? 0.07f : 0.03f;
            g.setColour ((shine > 0.0f ? juce::Colours::white : juce::Colours::black)
                             .withAlpha (std::abs (shine) * 0.10f + grainAlpha));
            g.drawLine ({ c, c.getPointOnCircumference (faceRadius - 1.0f, a) }, 0.9f);
        }

        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.drawEllipse (face, 1.0f);

        // Indicador
        juce::Path pointer;
        pointer.startNewSubPath (c.getPointOnCircumference (faceRadius * 0.35f, angle));
        pointer.lineTo (c.getPointOnCircumference (faceRadius * 0.82f, angle));
        Theme::glowStroke (g, pointer, Theme::lavender, 3.0f);
    }

    //==========================================================================
    int getSliderThumbRadius (juce::Slider&) override { return 11; }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                           float, float, juce::Slider::SliderStyle, juce::Slider&) override
    {
        const float cy = static_cast<float> (y) + static_cast<float> (height) * 0.5f;
        const float x0 = static_cast<float> (x);
        const float x1 = static_cast<float> (x + width);

        g.setColour (Theme::textDim.withAlpha (0.55f));

        for (int i = 0; i <= 4; ++i)
        {
            const float tx = x0 + static_cast<float> (width) * static_cast<float> (i) / 4.0f;
            g.fillRect (tx - 0.5f, cy - 12.0f, 1.0f, 5.0f);
        }

        g.setColour (juce::Colour (0xff121017));
        g.fillRoundedRectangle (x0 - 5.0f, cy - 2.0f, x1 - x0 + 10.0f, 4.0f, 2.0f);
        g.setColour (Theme::violet.withAlpha (0.85f));
        g.fillRoundedRectangle (x0 - 5.0f, cy - 1.0f, sliderPos - x0 + 5.0f, 2.0f, 1.0f);

        const juce::Rectangle<float> thumb (sliderPos - 11.0f, cy - 7.0f, 22.0f, 14.0f);
        g.setGradientFill ({ juce::Colour (0xff8a8392), thumb.getX(), thumb.getY(),
                             juce::Colour (0xff45404d), thumb.getX(), thumb.getBottom(), false });
        g.fillRoundedRectangle (thumb, 2.0f);
        g.setColour (Theme::line);
        g.drawRoundedRectangle (thumb, 2.0f, 1.0f);
        g.setColour (Theme::text);
        g.fillRect (sliderPos - 1.0f, cy - 5.0f, 2.0f, 10.0f);
    }

    //==========================================================================
    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                               bool highlighted, bool down) override
    {
        const auto r = button.getLocalBounds().toFloat().reduced (3.0f);
        const bool on = button.getToggleState();

        if (on)
        {
            for (int i = 3; i > 0; --i)
            {
                g.setColour (Theme::violet.withAlpha (0.12f));
                g.fillRoundedRectangle (r.expanded (static_cast<float> (i)), 4.0f + static_cast<float> (i));
            }
        }

        g.setColour (on ? juce::Colour (0xff6c46ad)
                        : juce::Colour (down ? 0xff1a1721 : highlighted ? 0xff332d3e : 0xff241f2d));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (on ? Theme::lavender : juce::Colour (0xff6a6276));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);

        g.setColour (Theme::violet.withAlpha (on ? 1.0f : 0.35f));
        g.fillRoundedRectangle (r.getCentreX() - r.getWidth() * 0.3f, r.getBottom() - 1.0f,
                                r.getWidth() * 0.6f, 2.0f, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool) override
    {
        g.setColour (Theme::text);
        g.setFont (Theme::font (13.0f, true));
        g.drawText (button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, false);
    }
};
