#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
struct Preset
{
    const char* name;
    float smear, grain, spray, glass, duck, mix;
};

constexpr std::array<Preset, 4> presets {{
    //  nombre                  smear  grain  spray  glass  duck   mix
    { "Liquid Crystal Cloud",   42.0f,  32.0f, 70.0f, 45.0f, 22.0f,  75.0f },
    { "Phase Smear",            85.0f,  20.0f, 12.0f, 15.0f, 10.0f,  65.0f },
    { "Frozen Glass",           30.0f, 160.0f, 85.0f, 78.0f, 15.0f,  85.0f },
    { "Init",                    0.0f,  32.0f,  0.0f,  0.0f,  0.0f, 100.0f },
}};

void updatePeak (std::atomic<float>& peak, float value) noexcept
{
    if (value > peak.load (std::memory_order_relaxed))
        peak.store (value, std::memory_order_relaxed);
}
} // namespace

//==============================================================================
SpacialRXAudioProcessor::SpacialRXAudioProcessor()
    : juce::AudioProcessor (BusesProperties()
                                .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SPACIALRX", createLayout())
{
    pIn     = raw (ParamID::inputGain);
    pOut    = raw (ParamID::outputGain);
    pSmear  = raw (ParamID::smear);
    pGrain  = raw (ParamID::grain);
    pSpray  = raw (ParamID::spray);
    pGlass  = raw (ParamID::glass);
    pDuck   = raw (ParamID::duck);
    pMix    = raw (ParamID::mix);
    pFreeze = raw (ParamID::freeze);
    pBypass = raw (ParamID::bypass);

    apvts.state.setProperty ("preset", 0, nullptr);
    otherSlot = apvts.copyState();
}

juce::AudioProcessorValueTreeState::ParameterLayout SpacialRXAudioProcessor::createLayout()
{
    using Float = juce::AudioParameterFloat;
    using Bool = juce::AudioParameterBool;
    using Attr = juce::AudioParameterFloatAttributes;

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto addFloat = [&layout] (const char* id, const char* name, juce::NormalisableRange<float> range,
                               float def, const char* unit, int decimals)
    {
        layout.add (std::make_unique<Float> (
            juce::ParameterID { id, 1 }, name, range, def,
            Attr().withLabel (unit)
                  .withStringFromValueFunction ([decimals] (float v, int)
                  {
                      return decimals == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, decimals);
                  })));
    };

    const juce::NormalisableRange<float> db { -12.0f, 12.0f, 0.1f };
    const juce::NormalisableRange<float> percent { 0.0f, 100.0f, 0.1f };
    juce::NormalisableRange<float> grainRange { 5.0f, 250.0f, 0.1f };
    grainRange.setSkewForCentre (50.0f);

    addFloat (ParamID::inputGain,  "Input",  db,         0.0f,  "dB", 1);
    addFloat (ParamID::outputGain, "Output", db,         0.0f,  "dB", 1);
    addFloat (ParamID::smear,      "Smear",  percent,    42.0f, "%",  0);
    addFloat (ParamID::grain,      "Grain",  grainRange, 32.0f, "ms", 0);
    addFloat (ParamID::spray,      "Spray",  percent,    70.0f, "%",  0);
    addFloat (ParamID::glass,      "Glass",  percent,    45.0f, "%",  0);
    addFloat (ParamID::duck,       "Duck",   percent,    22.0f, "%",  0);
    addFloat (ParamID::mix,        "Mix",    percent,    75.0f, "%",  0);

    layout.add (std::make_unique<Bool> (juce::ParameterID { ParamID::freeze, 1 }, "Freeze", false));
    layout.add (std::make_unique<Bool> (juce::ParameterID { ParamID::bypass, 1 }, "Bypass", false));

    return layout;
}

juce::AudioProcessorParameter* SpacialRXAudioProcessor::getBypassParameter() const
{
    return apvts.getParameter (ParamID::bypass);
}

bool SpacialRXAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

//==============================================================================
void SpacialRXAudioProcessor::prepareToPlay (double sampleRate, int)
{
    smearFx.prepare (sampleRate);
    granularFx.prepare (sampleRate);
    glassFx.prepare (sampleRate);
    ducker.prepare (sampleRate);

    auto init = [sampleRate] (juce::SmoothedValue<float>& s, float value, double seconds = 0.03)
    {
        s.reset (sampleRate, seconds);
        s.setCurrentAndTargetValue (value);
    };

    init (inGain,  juce::Decibels::decibelsToGain (pIn->load()));
    init (outGain, juce::Decibels::decibelsToGain (pOut->load()));
    init (smear,   pSmear->load() * 0.01f, 0.08);
    init (grain,   pGrain->load(), 0.08);
    init (spray,   pSpray->load() * 0.01f);
    init (glass,   pGlass->load() * 0.01f);
    init (duck,    pDuck->load() * 0.01f);
    init (mix,     pMix->load() * 0.01f);
    init (bypass,  pBypass->load() > 0.5f ? 1.0f : 0.0f, 0.02);
    init (freezeAmount, pFreeze->load() > 0.5f ? 1.0f : 0.0f);

    scopeDecimation = juce::jmax (1, juce::roundToInt (sampleRate / 4000.0));
    scopeSum = 0.0f;
    scopeCount = 0;
    prepared = true;
}

void SpacialRXAudioProcessor::reset()
{
    if (! prepared)
        return;

    smearFx.reset();
    granularFx.reset();
    glassFx.reset();
    ducker.reset();
}

void SpacialRXAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    if (! prepared || buffer.getNumChannels() < 2)
        return;

    const bool frozen = pFreeze->load() > 0.5f;

    inGain.setTargetValue (juce::Decibels::decibelsToGain (pIn->load()));
    outGain.setTargetValue (juce::Decibels::decibelsToGain (pOut->load()));
    smear.setTargetValue (pSmear->load() * 0.01f);
    grain.setTargetValue (pGrain->load());
    spray.setTargetValue (pSpray->load() * 0.01f);
    glass.setTargetValue (pGlass->load() * 0.01f);
    duck.setTargetValue (pDuck->load() * 0.01f);
    mix.setTargetValue (pMix->load() * 0.01f);
    bypass.setTargetValue (pBypass->load() > 0.5f ? 1.0f : 0.0f);
    freezeAmount.setTargetValue (frozen ? 1.0f : 0.0f);

    auto* left = buffer.getWritePointer (0);
    auto* right = buffer.getWritePointer (1);

    std::array<float, 2> inMax {}, outMax {};

    for (int i = 0; i < numSamples; ++i)
    {
        const float rawL = juce::jlimit (-8.0f, 8.0f, spx::finiteOrZero (left[i]));
        const float rawR = juce::jlimit (-8.0f, 8.0f, spx::finiteOrZero (right[i]));

        const float ig = inGain.getNextValue();
        const float dryL = rawL * ig;
        const float dryR = rawR * ig;

        // 1. SMEAR
        float sL = dryL, sR = dryR;
        smearFx.process (sL, sR, smear.getNextValue());

        // 2. GRAIN / SPRAY / FREEZE
        const float sprayNow = spray.getNextValue();
        float cloudL = 0.0f, cloudR = 0.0f;
        granularFx.process (sL, sR, cloudL, cloudR, grain.getNextValue(), sprayNow, frozen);

        const float fz = freezeAmount.getNextValue();
        const float cloudMix = juce::jmap (fz, 0.25f + 0.6f * sprayNow, 1.0f);
        const float directMix = juce::jmap (fz, 1.0f - 0.65f * sprayNow, 0.3f);

        float wetL = sL * directMix + cloudL * cloudMix;
        float wetR = sR * directMix + cloudR * cloudMix;

        // 3. GLASS
        glassFx.process (wetL, wetR, glass.getNextValue());

        // 4. DUCK
        const float duckGain = ducker.process (dryL, dryR, duck.getNextValue());
        wetL *= duckGain;
        wetR *= duckGain;

        // 5. MIX, OUTPUT, limitador de seguridad y BYPASS
        const float m = mix.getNextValue();
        const float og = outGain.getNextValue();
        float outL = spx::softClip ((dryL + m * (wetL - dryL)) * og);
        float outR = spx::softClip ((dryR + m * (wetR - dryR)) * og);

        if (! std::isfinite (outL) || ! std::isfinite (outR))
        {
            reset();
            outL = outR = 0.0f;
        }

        const float b = bypass.getNextValue();

        if (b > 0.0f)
        {
            outL += b * (rawL - outL);
            outR += b * (rawR - outR);
        }

        left[i] = outL;
        right[i] = outR;

        inMax[0] = juce::jmax (inMax[0], std::abs (dryL));
        inMax[1] = juce::jmax (inMax[1], std::abs (dryR));
        outMax[0] = juce::jmax (outMax[0], std::abs (outL));
        outMax[1] = juce::jmax (outMax[1], std::abs (outR));

        scopeSum += 0.5f * (outL + outR);

        if (++scopeCount >= scopeDecimation)
        {
            scope.push (scopeSum / static_cast<float> (scopeCount));
            scopeSum = 0.0f;
            scopeCount = 0;
        }
    }

    for (size_t ch = 0; ch < 2; ++ch)
    {
        updatePeak (inputPeak[ch], inMax[ch]);
        updatePeak (outputPeak[ch], outMax[ch]);
    }

    outputLevel.store (juce::jmax (outMax[0], outMax[1]), std::memory_order_relaxed);
}

//==============================================================================
juce::StringArray SpacialRXAudioProcessor::getPresetNames()
{
    juce::StringArray names;

    for (const auto& p : presets)
        names.add (p.name);

    return names;
}

int SpacialRXAudioProcessor::getPresetIndex() const
{
    return juce::jlimit (0, static_cast<int> (presets.size()) - 1,
                         static_cast<int> (apvts.state.getProperty ("preset", 0)));
}

void SpacialRXAudioProcessor::setParameter (const char* id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

void SpacialRXAudioProcessor::applyPreset (int index)
{
    const int count = static_cast<int> (presets.size());
    index = ((index % count) + count) % count;
    const auto& p = presets[static_cast<size_t> (index)];

    setParameter (ParamID::smear, p.smear);
    setParameter (ParamID::grain, p.grain);
    setParameter (ParamID::spray, p.spray);
    setParameter (ParamID::glass, p.glass);
    setParameter (ParamID::duck, p.duck);
    setParameter (ParamID::mix, p.mix);
    setParameter (ParamID::freeze, 0.0f);

    apvts.state.setProperty ("preset", index, nullptr);
}

void SpacialRXAudioProcessor::toggleAB()
{
    const auto current = apvts.copyState();
    const auto target = otherSlot.createCopy();

    for (const auto* id : { ParamID::inputGain, ParamID::outputGain, ParamID::smear, ParamID::grain,
                            ParamID::spray, ParamID::glass, ParamID::duck, ParamID::mix, ParamID::freeze })
    {
        const auto child = target.getChildWithProperty ("id", id);

        if (child.isValid())
            setParameter (id, static_cast<float> (child.getProperty ("value")));
    }

    apvts.state.setProperty ("preset", target.getProperty ("preset", 0), nullptr);
    otherSlot = current;
    showingB = ! showingB;
}

//==============================================================================
void SpacialRXAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (const auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void SpacialRXAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (const auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* SpacialRXAudioProcessor::createEditor()
{
    return new SpacialRXAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SpacialRXAudioProcessor();
}
