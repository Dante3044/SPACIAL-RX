#include "PluginEditor.h"

namespace
{
struct KnobInfo
{
    const char* id;
    const char* title;
    const char* subtitle;
    int centreX;
};

constexpr std::array<KnobInfo, 6> knobInfo {{
    { ParamID::smear, "SMEAR", "Phase dispersion amount",      110 },
    { ParamID::grain, "GRAIN", "Grain size / density",         267 },
    { ParamID::spray, "SPRAY", "Temporal jitter",              425 },
    { ParamID::glass, "GLASS", "Resonant shimmer / harmonics", 582 },
    { ParamID::duck,  "DUCK",  "Envelope sidechain ducking",   740 },
    { ParamID::mix,   "MIX",   "Dry/Wet balance",              897 },
}};

constexpr int knobCentreY = 521;

// Posiciones de la pantalla (dentro del panel)
const juce::Rectangle<int> bezelArea { 32, 89, 944, 346 };
const juce::Rectangle<int> screenArea { 48, 103, 914, 320 };

constexpr float logoTop = 28.0f;
constexpr float logoHeight = 19.0f;

/** Añade una letra del logo al trazado y devuelve cuánto avanza el cursor. */
float addLogoLetter (juce::Path& path, char letter, float x)
{
    const float w = letter == 'I' ? 2.0f : 16.0f;

    const auto point = [&] (float px, float py)
    {
        return juce::Point<float> (x + px, logoTop + py * logoHeight);
    };
    const auto move = [&] (float px, float py) { path.startNewSubPath (point (px, py)); };
    const auto to = [&] (float px, float py) { path.lineTo (point (px, py)); };
    const auto curve = [&] (float cx, float cy, float px, float py)
    {
        path.quadraticTo (point (cx, cy), point (px, py));
    };

    switch (letter)
    {
        case 'S': move (w, 0); to (4, 0); curve (0, 0, 0, 0.25f); curve (0, 0.5f, 4, 0.5f);
                  to (w - 4, 0.5f); curve (w, 0.5f, w, 0.75f); curve (w, 1, w - 4, 1); to (0, 1); break;
        case 'P': move (0, 1); to (0, 0); to (w - 5, 0); curve (w, 0, w, 0.28f);
                  curve (w, 0.56f, w - 5, 0.56f); to (0, 0.56f); break;
        case 'A': move (0, 1); to (0, 0.4f); curve (0, 0, w * 0.5f, 0); curve (w, 0, w, 0.4f);
                  to (w, 1); move (0, 0.62f); to (w, 0.62f); break;
        case 'C': move (w, 0); to (6, 0); curve (0, 0, 0, 0.5f); curve (0, 1, 6, 1); to (w, 1); break;
        case 'I': move (1, 0); to (1, 1); break;
        case 'L': move (0, 0); to (0, 1); to (w - 2, 1); break;
        case 'R': move (0, 1); to (0, 0); to (w - 5, 0); curve (w, 0, w, 0.28f);
                  curve (w, 0.56f, w - 5, 0.56f); to (0, 0.56f); move (w - 7, 0.56f); to (w, 1); break;
        case 'X': move (0, 0); to (w, 1); move (w, 0); to (0, 1); break;
        default: break;
    }

    return w + 6.0f;
}
} // namespace

//==============================================================================
Visualizer::Visualizer (SpacialRXAudioProcessor& p) : processor (p)
{
    setOpaque (true);
    setInterceptsMouseClicks (false, false);

    std::array<float, 512> discard {};
    while (processor.scope.pop (discard.data(), static_cast<int> (discard.size())) > 0) {}
}

float Visualizer::param (const char* id) const
{
    if (auto* p = processor.apvts.getParameter (id))
        return p->getValue();

    return 0.0f;
}

void Visualizer::advance()
{
    std::array<float, 512> incoming {};

    for (int n = processor.scope.pop (incoming.data(), 512); n > 0;
         n = processor.scope.pop (incoming.data(), 512))
    {
        std::copy (history.begin() + n, history.end(), history.begin());
        std::copy (incoming.begin(), incoming.begin() + n, history.end() - n);
    }

    const float current = processor.outputLevel.exchange (0.0f);
    level = juce::jmax (current, level * 0.90f);

    // Si el host detiene el audio, el rastro se apaga poco a poco.
    if (level < 0.0005f)
        for (auto& s : history)
            s *= 0.85f;

    float peak = 0.0f;
    for (float s : history)
        peak = juce::jmax (peak, std::abs (s));

    displayPeak = juce::jmax (0.12f, peak, displayPeak * 0.96f);

    // Disparo en un cruce ascendente para estabilizar el dibujo
    int start = historySize - numPoints;

    for (int i = start; i > start - 400 && i > 0; --i)
    {
        if (history[static_cast<size_t> (i - 1)] <= 0.0f && history[static_cast<size_t> (i)] > 0.0f)
        {
            start = i;
            break;
        }
    }

    for (int i = 0; i < numPoints; ++i)
    {
        float sum = 0.0f;
        int count = 0;

        for (int k = -4; k <= 4; ++k)
        {
            const int j = start + i + k;

            if (j >= 0 && j < historySize)
            {
                sum += history[static_cast<size_t> (j)];
                ++count;
            }
        }

        const float t = static_cast<float> (i) / static_cast<float> (numPoints - 1);
        const float taper = std::pow (std::sin (juce::MathConstants<float>::pi * t), 0.8f);
        const float target = sum / static_cast<float> (juce::jmax (1, count)) / displayPeak * taper;

        auto& w = wave[static_cast<size_t> (i)];
        w += 0.55f * (target - w);
    }

    time += 0.045f;

    // Partículas: más cuantas más GRAIN, SPRAY o GLASS
    const float density = 0.20f + 0.20f * param (ParamID::grain)
                                + 0.35f * param (ParamID::spray)
                                + 0.30f * param (ParamID::glass);
    const float activity = juce::jlimit (0.12f, 1.0f, level * 3.0f);
    const int wanted = juce::jlimit (0, static_cast<int> (particles.size()),
                                     static_cast<int> (static_cast<float> (particles.size()) * density * activity));
    int alive = 0;

    for (auto& p : particles)
    {
        if (p.life > 0.0f)
        {
            p.x += p.vx;
            p.dy += p.vy;
            p.life -= 0.022f;
            ++alive;
        }
    }

    const float spread = 25.0f + 70.0f * param (ParamID::spray);

    for (auto& p : particles)
    {
        if (alive >= wanted)
            break;

        if (p.life <= 0.0f)
        {
            p.x = 0.05f + 0.9f * random.nextFloat();
            p.dy = (random.nextFloat() - 0.5f) * (random.nextFloat() * 2.0f) * spread;
            p.vx = (random.nextFloat() - 0.5f) * 0.002f;
            p.vy = (random.nextFloat() - 0.5f) * 1.2f;
            p.life = 0.4f + 0.8f * random.nextFloat();
            p.size = random.nextFloat() < 0.12f ? 3.5f + 2.5f * random.nextFloat()
                                               : 1.0f + 1.6f * random.nextFloat();
            ++alive;
        }
    }

    repaint();
}

void Visualizer::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const float w = area.getWidth();
    const float mid = 158.0f;

    g.fillAll (juce::Colour (0xff15121d)); // esquinas, igual que el interior del marco

    juce::Graphics::ScopedSaveState state (g);
    juce::Path clip;
    clip.addRoundedRectangle (area, 14.0f);
    g.reduceClipRegion (clip);

    g.setGradientFill ({ juce::Colour (0xff141a2e), 0.0f, 0.0f,
                         juce::Colour (0xff1d1130), w, area.getBottom(), false });
    g.fillRect (area);

    juce::ColourGradient halo (juce::Colour (0x2a7a48d8), w * 0.65f, mid,
                               juce::Colours::transparentBlack, w * 0.65f, mid + 230.0f, true);
    g.setGradientFill (halo);
    g.fillRect (area);

    // Cuadrícula
    const juce::Rectangle<float> grid (12.0f, 12.0f, w - 24.0f, area.getHeight() - 25.0f);
    g.setColour (juce::Colours::white.withAlpha (0.08f));

    for (float x = grid.getX() + 52.0f; x < grid.getRight() - 10.0f; x += 49.0f)
        g.fillRect (x, grid.getY(), 1.0f, grid.getHeight());

    for (float y = mid - 98.0f; y < grid.getBottom(); y += 49.0f)
        g.fillRect (grid.getX(), y, grid.getWidth(), 1.0f);

    g.drawRect (grid, 1.0f);

    // Rastro cian -> púrpura -> magenta
    juce::ColourGradient trail (Theme::cyan, 0.0f, mid, Theme::magenta, w, mid, false);
    trail.addColour (0.5, Theme::violet);

    constexpr float amplitude = 100.0f;
    constexpr int strands = 11;

    for (int s = 0; s < strands; ++s)
    {
        const float k = static_cast<float> (s) - static_cast<float> (strands / 2);
        juce::Path path;

        for (int i = 0; i < numPoints; ++i)
        {
            const float t = static_cast<float> (i) / static_cast<float> (numPoints - 1);
            const float v = wave[static_cast<size_t> (i)];
            const float taper = std::sin (juce::MathConstants<float>::pi * t);
            const float ripple = std::sin (t * (11.0f + static_cast<float> (s) * 1.7f) + time + k)
                                 * taper * (2.0f + std::abs (k) * (1.4f + 8.0f * std::abs (v)));
            const juce::Point<float> point (grid.getX() - 12.0f + t * w,
                                            mid - v * amplitude * (1.0f - std::abs (k) * 0.085f) + ripple);

            if (i == 0)
                path.startNewSubPath (point);
            else
                path.lineTo (point);
        }

        const bool main = (s == strands / 2);

        if (main)
        {
            trail.multiplyOpacity (0.13f);
            g.setGradientFill (trail);
            g.strokePath (path, juce::PathStrokeType (11.0f));
            g.strokePath (path, juce::PathStrokeType (5.0f));
            trail.multiplyOpacity (1.0f / 0.13f);
        }

        // Los multiplicadores de opacidad se aplican sobre una copia
        auto copy = trail;
        copy.multiplyOpacity (main ? 1.0f : 0.38f);
        g.setGradientFill (copy);
        g.strokePath (path, juce::PathStrokeType (main ? 1.8f : 1.0f));
    }

    // Partículas
    for (const auto& p : particles)
    {
        if (p.life <= 0.0f || p.x < 0.0f || p.x > 1.0f)
            continue;

        const auto index = static_cast<size_t> (p.x * static_cast<float> (numPoints - 1));
        const float x = p.x * w;
        const float y = mid - wave[index] * amplitude + p.dy;
        const auto colour = (p.x < 0.5f ? Theme::cyan.interpolatedWith (Theme::violet, p.x * 2.0f)
                                        : Theme::violet.interpolatedWith (Theme::magenta, p.x * 2.0f - 1.0f))
                                .brighter (0.4f)
                                .withAlpha (juce::jlimit (0.0f, 0.9f, p.life));
        g.setColour (colour);

        if (p.size > 3.0f)
        {
            juce::Path shard;
            shard.addQuadrilateral (x, y - p.size, x + p.size * 0.6f, y, x, y + p.size * 0.8f, x - p.size * 0.7f, y);
            g.fillPath (shard);
        }
        else
        {
            g.fillRect (x, y, p.size, p.size);
        }
    }

    // Reflejo del cristal
    juce::Path glare;
    glare.addQuadrilateral (0.0f, 0.0f, w * 0.62f, 0.0f, w * 0.38f, 105.0f, 0.0f, 150.0f);
    g.setColour (juce::Colours::white.withAlpha (0.022f));
    g.fillPath (glare);

    // Borde redondeado
    g.setColour (Theme::violet.withMultipliedBrightness (0.85f));
    g.drawRoundedRectangle (area.reduced (0.8f), 14.0f, 1.6f);

    // Etiquetas
    g.setFont (Theme::font (12.5f));
    g.setColour (Theme::textDim);

    const int smearPercent = juce::roundToInt (param (ParamID::smear) * 100.0f);
    const float db = juce::Decibels::gainToDecibels (level, -60.0f);
    const auto outText = db <= -60.0f ? juce::String ("-inf") : juce::String (db, 1);

    g.drawText ("DISPERSION SPECTRA", 20, 16, 200, 18, juce::Justification::centredLeft, false);
    g.drawText ("GRAIN CLOUD", getWidth() - 222, 16, 200, 18, juce::Justification::centredRight, false);
    g.drawText ("PHASE SMEAR: " + juce::String (smearPercent) + "%", 20, getHeight() - 38, 200, 18,
                juce::Justification::centredLeft, false);
    g.drawText ("OUTPUT: " + outText + " dB", getWidth() - 222, getHeight() - 38, 200, 18,
                juce::Justification::centredRight, false);
}

//==============================================================================
PresetBar::PresetBar (SpacialRXAudioProcessor& p) : processor (p)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void PresetBar::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (juce::Colour (0xff1b1723));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (juce::Colour (0xff5a5266));
    g.drawRoundedRectangle (r, 4.0f, 1.0f);

    g.setFont (Theme::font (12.0f));
    g.setColour (Theme::textDim);
    g.drawText ("PRESET:", 8, 0, 48, getHeight(), juce::Justification::centredLeft, false);
    g.setColour (Theme::text);
    g.drawFittedText (SpacialRXAudioProcessor::getPresetNames()[processor.getPresetIndex()],
                      55, 0, getWidth() - 97, getHeight(), juce::Justification::centredLeft, 1, 0.8f);

    const float cy = r.getCentreY();
    const float right = r.getRight();
    juce::Path arrows;
    arrows.addTriangle (right - 34.0f, cy, right - 26.0f, cy - 5.0f, right - 26.0f, cy + 5.0f);
    arrows.addTriangle (right - 8.0f, cy, right - 16.0f, cy - 5.0f, right - 16.0f, cy + 5.0f);
    g.fillPath (arrows);
}

void PresetBar::mouseUp (const juce::MouseEvent& e)
{
    if (! contains (e.getPosition()))
        return;

    const int index = processor.getPresetIndex();

    if (e.x > getWidth() - 21)
    {
        processor.applyPreset (index + 1);
        repaint();
    }
    else if (e.x > getWidth() - 40)
    {
        processor.applyPreset (index - 1);
        repaint();
    }
    else
    {
        juce::PopupMenu menu;
        const auto names = SpacialRXAudioProcessor::getPresetNames();

        for (int i = 0; i < names.size(); ++i)
            menu.addItem (i + 1, names[i], true, i == index);

        juce::WeakReference<PresetBar> safeThis (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                                .withParentComponent (getTopLevelComponent()),
                            [safeThis] (int result)
                            {
                                if (safeThis != nullptr && result > 0)
                                {
                                    safeThis->processor.applyPreset (result - 1);
                                    safeThis->repaint();
                                }
                            });
    }
}

//==============================================================================
MainPanel::MainPanel (SpacialRXAudioProcessor& p)
    : processor (p), visualizer (p), presetBar (p)
{
    setOpaque (true);
    addAndMakeVisible (visualizer);
    addAndMakeVisible (presetBar);

    for (size_t i = 0; i < numKnobs; ++i)
    {
        auto& k = knobs[i];
        k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        k.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                               juce::MathConstants<float>::pi * 2.75f, true);
        k.setTitle (knobInfo[i].title);
        addAndMakeVisible (k);
        knobAttachments[i] = std::make_unique<SliderAttachment> (processor.apvts, knobInfo[i].id, k);
    }

    for (auto* s : { &inputSlider, &outputSlider })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        s->setPopupDisplayEnabled (true, false, this);
        addAndMakeVisible (*s);
    }

    inputAttachment = std::make_unique<SliderAttachment> (processor.apvts, ParamID::inputGain, inputSlider);
    outputAttachment = std::make_unique<SliderAttachment> (processor.apvts, ParamID::outputGain, outputSlider);
    inputSlider.setTextValueSuffix (" dB");
    outputSlider.setTextValueSuffix (" dB");

    bypassButton.setClickingTogglesState (true);
    freezeButton.setClickingTogglesState (true);
    addAndMakeVisible (bypassButton);
    addAndMakeVisible (freezeButton);
    addAndMakeVisible (abButton);
    bypassAttachment = std::make_unique<ButtonAttachment> (processor.apvts, ParamID::bypass, bypassButton);
    freezeAttachment = std::make_unique<ButtonAttachment> (processor.apvts, ParamID::freeze, freezeButton);

    abButton.setToggleState (processor.isShowingB(), juce::dontSendNotification);
    abButton.setButtonText (processor.isShowingB() ? "B" : "A/B");
    abButton.onClick = [this]
    {
        processor.toggleAB();
        abButton.setToggleState (processor.isShowingB(), juce::dontSendNotification);
        abButton.setButtonText (processor.isShowingB() ? "B" : "A/B");
        presetBar.repaint();
    };

    setSize (designWidth, designHeight);
}

void MainPanel::resized()
{
    visualizer.setBounds (screenArea);
    presetBar.setBounds (671, 26, 199, 24);
    bypassButton.setBounds (877, 23, 63, 30);
    abButton.setBounds (943, 23, 39, 30);
    freezeButton.setBounds (471, 636, 65, 29);

    for (size_t i = 0; i < numKnobs; ++i)
        knobs[i].setBounds (juce::Rectangle<int> (126, 126).withCentre ({ knobInfo[i].centreX, knobCentreY }));

    inputSlider.setBounds (67, 637, 126, 26);
    outputSlider.setBounds (801, 637, 126, 26);
}

juce::String MainPanel::valueText (size_t knob) const
{
    const auto* id = knobInfo[knob].id;
    const float v = processor.apvts.getRawParameterValue (id)->load();

    if (knob == 0) return juce::String (juce::roundToInt (spx::Smear::approximateDelayMs (v * 0.01f))) + " ms";
    if (knob == 1) return juce::String (juce::roundToInt (v)) + " ms";
    if (knob == 3) return "+12st / " + juce::String (juce::roundToInt (v)) + "%";

    return juce::String (juce::roundToInt (v)) + "%";
}

void MainPanel::refresh()
{
    visualizer.advance();
    presetBar.repaint();

    for (size_t i = 0; i < numKnobs; ++i)
    {
        const auto text = valueText (i);

        if (text != valueCache[i])
        {
            valueCache[i] = text;
            repaint (knobInfo[i].centreX + 26, knobCentreY + 34, 100, 20);
        }
    }

    for (size_t ch = 0; ch < 2; ++ch)
    {
        inputMeter[ch] = juce::jmax (processor.inputPeak[ch].exchange (0.0f), inputMeter[ch] * 0.85f);
        outputMeter[ch] = juce::jmax (processor.outputPeak[ch].exchange (0.0f), outputMeter[ch] * 0.85f);
    }

    repaint (196, 640, 48, 22);
    repaint (929, 640, 48, 22);
}

void MainPanel::drawMeter (juce::Graphics& g, juce::Rectangle<float> area,
                           const std::array<float, 2>& values) const
{
    for (size_t ch = 0; ch < 2; ++ch)
    {
        const auto bar = area.withHeight (6.0f).translated (0.0f, static_cast<float> (ch) * 10.0f);
        g.setColour (juce::Colour (0xff15121c));
        g.fillRect (bar);

        const float db = juce::Decibels::gainToDecibels (values[ch], -48.0f);
        const float amount = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f);

        g.setGradientFill ({ juce::Colour (0xff7d7cff), bar.getX(), 0.0f,
                             juce::Colour (0xffe0a0ff), bar.getRight(), 0.0f, false });
        g.fillRect (bar.withWidth (bar.getWidth() * amount));
    }
}

void MainPanel::drawLogo (juce::Graphics& g) const
{
    // Emblema: anillos concéntricos abiertos
    const juce::Point<float> c (408.0f, 38.0f);

    for (int i = 0; i < 3; ++i)
    {
        juce::Path ring;
        const float r = 15.0f - static_cast<float> (i) * 5.0f;
        const float start = static_cast<float> (i) * 2.1f;
        ring.addCentredArc (c.x, c.y, r, r, 0.0f, start, start + 5.3f, true);
        Theme::glowStroke (g, ring, Theme::violet, 2.6f);
    }

    // "SPACIAL RX" dibujado con trazos (igual en cualquier sistema)
    juce::Path title;
    float x = 436.0f;

    for (const char* ch = "SPACIAL RX"; *ch != 0; ++ch)
    {
        if (*ch == ' ')
            x += 8.0f;
        else
            x += addLogoLetter (title, *ch, x);
    }

    Theme::glowStroke (g, title, Theme::violet.brighter (0.25f), 3.6f);
}

void MainPanel::paint (juce::Graphics& g)
{
    g.fillAll (Theme::outside);

    // Chasis
    const juce::Rectangle<float> chassis (1.0f, 5.0f, 1006.0f, 678.0f);
    g.setGradientFill ({ Theme::panelTop, 0.0f, chassis.getY(), Theme::panelBase, 0.0f, chassis.getBottom(), false });
    g.fillRoundedRectangle (chassis, 5.0f);
    g.setColour (juce::Colour (0xff5b5368));
    g.drawRoundedRectangle (chassis, 5.0f, 1.5f);
    g.setColour (Theme::line);
    g.fillRect (9.0f, 6.0f, 2.0f, 676.0f);
    g.fillRect (997.0f, 6.0f, 2.0f, 676.0f);

    // Separadores
    for (float y : { 70.0f, 627.0f })
    {
        g.setColour (Theme::line);
        g.fillRect (10.0f, y, 988.0f, 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.fillRect (10.0f, y + 2.0f, 988.0f, 1.0f);
    }

    g.setColour (Theme::textDim);
    g.setFont (Theme::font (15.0f, true).withExtraKerningFactor (0.08f));
    g.drawText ("AUDIO RX LABS", 31, 27, 220, 22, juce::Justification::centredLeft, false);

    drawLogo (g);

    // Marco de la pantalla
    const auto bezel = bezelArea.toFloat();
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (bezel.translated (0.0f, 4.0f), 28.0f);
    g.setGradientFill ({ juce::Colour (0xff5a5168), 0.0f, bezel.getY(),
                         juce::Colour (0xff332d3f), 0.0f, bezel.getBottom(), false });
    g.fillRoundedRectangle (bezel, 28.0f);
    g.setColour (juce::Colour (0xff15121d));
    g.fillRoundedRectangle (bezel.reduced (10.0f), 20.0f);

    juce::Path rim;
    rim.addRoundedRectangle (screenArea.toFloat(), 14.0f);
    Theme::glowStroke (g, rim, Theme::violet.withMultipliedBrightness (0.85f), 1.5f);

    // Textos de las perillas
    for (size_t i = 0; i < numKnobs; ++i)
    {
        const int cx = knobInfo[i].centreX;

        g.setColour (Theme::textDim);
        g.setFont (Theme::font (12.0f));
        g.drawText (valueText (i), cx + 28, knobCentreY + 34, 96, 18, juce::Justification::centredLeft, false);

        g.setColour (Theme::text);
        g.setFont (Theme::font (16.0f, true));
        g.drawText (knobInfo[i].title, cx - 75, 574, 150, 20, juce::Justification::centred, false);

        g.setColour (Theme::textDim);
        g.setFont (Theme::font (11.5f));
        g.drawFittedText (knobInfo[i].subtitle, cx - 77, 594, 154, 16, juce::Justification::centred, 1, 0.85f);
    }

    // Barra inferior
    g.setColour (Theme::text);
    g.setFont (Theme::font (13.0f));
    g.drawText ("INPUT", 31, 641, 50, 18, juce::Justification::centredLeft, false);
    g.drawText ("OUTPUT", 746, 641, 56, 18, juce::Justification::centredLeft, false);

    g.setColour (Theme::textDim);
    g.setFont (Theme::font (10.5f));

    for (int left : { 67, 801 })
    {
        g.drawText ("-12", left, 661, 34, 13, juce::Justification::centredLeft, false);
        g.drawText ("+12dB", left + 84, 661, 44, 13, juce::Justification::centredRight, false);
    }

    drawMeter (g, { 197.0f, 642.0f, 46.0f, 16.0f }, inputMeter);
    drawMeter (g, { 930.0f, 642.0f, 46.0f, 16.0f }, outputMeter);
}

//==============================================================================
SpacialRXAudioProcessorEditor::SpacialRXAudioProcessorEditor (SpacialRXAudioProcessor& p)
    : juce::AudioProcessorEditor (&p), panel (p)
{
    setLookAndFeel (&lookAndFeel);
    addAndMakeVisible (panel);

    setResizable (true, true);
    setResizeLimits (656, 448, 1640, 1120);
    getConstrainer()->setFixedAspectRatio (820.0 / 560.0);
    setSize (820, 560);

    startTimerHz (30);
}

SpacialRXAudioProcessorEditor::~SpacialRXAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void SpacialRXAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::outside);
}

void SpacialRXAudioProcessorEditor::resized()
{
    const float scale = juce::jmin (static_cast<float> (getWidth()) / MainPanel::designWidth,
                                    static_cast<float> (getHeight()) / MainPanel::designHeight);
    panel.setTransform (juce::AffineTransform::scale (scale)
                            .translated ((static_cast<float> (getWidth()) - scale * MainPanel::designWidth) * 0.5f,
                                         (static_cast<float> (getHeight()) - scale * MainPanel::designHeight) * 0.5f));
}
