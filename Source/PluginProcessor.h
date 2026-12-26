#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SpacialDSP.h"

namespace ParamID
{
    inline constexpr const char* inputGain  = "inputGain";
    inline constexpr const char* outputGain = "outputGain";
    inline constexpr const char* smear      = "smear";
    inline constexpr const char* grain      = "grain";
    inline constexpr const char* spray      = "spray";
    inline constexpr const char* glass      = "glass";
    inline constexpr const char* duck       = "duck";
    inline constexpr const char* mix        = "mix";
    inline constexpr const char* freeze     = "freeze";
    inline constexpr const char* bypass     = "bypass";
}

//==============================================================================
/** FIFO de un productor (audio) y un consumidor (UI), sin bloqueos ni reservas. */
class ScopeFifo
{
public:
    void push (float x) noexcept
    {
        const auto scope = fifo.write (1); // si está lleno, la muestra se descarta

        if (scope.blockSize1 > 0)
            data[static_cast<size_t> (scope.startIndex1)] = x;
    }

    int pop (float* dest, int maxNum) noexcept
    {
        const auto scope = fifo.read (juce::jmin (maxNum, fifo.getNumReady()));
        int n = 0;

        for (int i = 0; i < scope.blockSize1; ++i)
            dest[n++] = data[static_cast<size_t> (scope.startIndex1 + i)];

        for (int i = 0; i < scope.blockSize2; ++i)
            dest[n++] = data[static_cast<size_t> (scope.startIndex2 + i)];

        return n;
    }

private:
    static constexpr int capacity = 4096;
    juce::AbstractFifo fifo { capacity };
    std::array<float, capacity> data {};
};

//==============================================================================
class SpacialRXAudioProcessor final : public juce::AudioProcessor
{
public:
    SpacialRXAudioProcessor();
    ~SpacialRXAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                       { return true; }

    const juce::String getName() const override           { return "SPACIAL RX"; }
    bool acceptsMidi() const override                     { return false; }
    bool producesMidi() const override                    { return false; }
    double getTailLengthSeconds() const override          { return 10.0; }
    juce::AudioProcessorParameter* getBypassParameter() const override;

    int getNumPrograms() override                         { return 1; }
    int getCurrentProgram() override                      { return 0; }
    void setCurrentProgram (int) override                 {}
    const juce::String getProgramName (int) override      { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Presets y A/B (solo desde el hilo de mensajes).
    static juce::StringArray getPresetNames();
    int getPresetIndex() const;
    void applyPreset (int index);
    void toggleAB();
    bool isShowingB() const noexcept                      { return showingB; }

    juce::AudioProcessorValueTreeState apvts;

    // Comunicación con la interfaz.
    ScopeFifo scope;
    std::array<std::atomic<float>, 2> inputPeak {}, outputPeak {};
    std::atomic<float> outputLevel { 0.0f };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void setParameter (const char* id, float value);

    std::atomic<float>* raw (const char* id) const { return apvts.getRawParameterValue (id); }

    std::atomic<float>* pIn;
    std::atomic<float>* pOut;
    std::atomic<float>* pSmear;
    std::atomic<float>* pGrain;
    std::atomic<float>* pSpray;
    std::atomic<float>* pGlass;
    std::atomic<float>* pDuck;
    std::atomic<float>* pMix;
    std::atomic<float>* pFreeze;
    std::atomic<float>* pBypass;

    juce::SmoothedValue<float> inGain, outGain, smear, grain, spray, glass, duck, mix, bypass, freezeAmount;

    spx::Smear smearFx;
    spx::Granular granularFx;
    spx::Glass glassFx;
    spx::Ducker ducker;

    float scopeSum = 0.0f;
    int scopeCount = 0, scopeDecimation = 12;
    bool prepared = false;

    juce::ValueTree otherSlot;
    bool showingB = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpacialRXAudioProcessor)
};
