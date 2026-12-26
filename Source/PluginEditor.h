#pragma once

#include "CustomLookAndFeel.h"
#include "PluginProcessor.h"

//==============================================================================
/** Pantalla central: rastro luminoso de la salida y partículas. */
class Visualizer final : public juce::Component
{
public:
    explicit Visualizer (SpacialRXAudioProcessor&);

    void advance();
    void paint (juce::Graphics&) override;

private:
    struct Particle
    {
        float x = 0.0f, dy = 0.0f, vx = 0.0f, vy = 0.0f, life = 0.0f, size = 1.0f;
    };

    static constexpr int historySize = 1024;
    static constexpr int numPoints = 420;

    float param (const char* id) const;

    SpacialRXAudioProcessor& processor;
    std::array<float, historySize> history {};
    std::array<float, numPoints> wave {};
    std::array<Particle, 800> particles {};
    juce::Random random;
    float displayPeak = 0.1f, level = 0.0f, time = 0.0f;
};

//==============================================================================
/** Selector de presets: flechas y menú desplegable. */
class PresetBar final : public juce::Component
{
public:
    explicit PresetBar (SpacialRXAudioProcessor&);

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    SpacialRXAudioProcessor& processor;

    JUCE_DECLARE_WEAK_REFERENCEABLE (PresetBar)
};

//==============================================================================
/** Todo el diseño, en coordenadas fijas de 1008 x 688; el editor lo escala. */
class MainPanel final : public juce::Component
{
public:
    static constexpr int designWidth = 1008;
    static constexpr int designHeight = 688;

    explicit MainPanel (SpacialRXAudioProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();

private:
    static constexpr size_t numKnobs = 6;

    juce::String valueText (size_t knob) const;
    void drawLogo (juce::Graphics&) const;
    void drawMeter (juce::Graphics&, juce::Rectangle<float>, const std::array<float, 2>&) const;

    SpacialRXAudioProcessor& processor;
    Visualizer visualizer;
    PresetBar presetBar;

    std::array<juce::Slider, numKnobs> knobs;
    juce::Slider inputSlider, outputSlider;
    juce::TextButton bypassButton { "BYPASS" }, abButton { "A/B" }, freezeButton { "FREEZE" };

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::array<std::unique_ptr<SliderAttachment>, numKnobs> knobAttachments;
    std::unique_ptr<SliderAttachment> inputAttachment, outputAttachment;
    std::unique_ptr<ButtonAttachment> bypassAttachment, freezeAttachment;

    std::array<juce::String, numKnobs> valueCache;
    std::array<float, 2> inputMeter {}, outputMeter {};
};

//==============================================================================
class SpacialRXAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                            private juce::Timer
{
public:
    explicit SpacialRXAudioProcessorEditor (SpacialRXAudioProcessor&);
    ~SpacialRXAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override { panel.refresh(); }

    CustomLookAndFeel lookAndFeel;
    MainPanel panel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpacialRXAudioProcessorEditor)
};
