#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <cmath>
#include <vector>

// Bloques DSP de SPACIAL RX. Solo prepare() reserva memoria.
namespace spx
{
constexpr float pi = juce::MathConstants<float>::pi;

inline float finiteOrZero (float x) noexcept { return std::isfinite (x) ? x : 0.0f; }

// Lineal hasta -3 dBFS; por encima se curva con tanh y nunca pasa de 0 dBFS.
inline float softClip (float x) noexcept
{
    constexpr float knee = 0.708f;
    const float a = std::abs (x);
    if (a <= knee)
        return x;

    return std::copysign (knee + (1.0f - knee) * std::tanh ((a - knee) / (1.0f - knee)), x);
}

//==============================================================================
/** All-pass de 2.º orden (SVF TPT): estable aunque se module la frecuencia. */
struct AllPass
{
    float g = 0.0f, k = 1.0f, a1 = 1.0f, ic1 = 0.0f, ic2 = 0.0f;

    void set (float freq, float q, float sampleRate) noexcept
    {
        g  = std::tan (pi * juce::jlimit (20.0f, sampleRate * 0.45f, freq) / sampleRate);
        k  = 1.0f / q;
        a1 = 1.0f / (1.0f + g * (g + k));
    }

    float process (float x) noexcept
    {
        const float v1 = a1 * (ic1 + g * (x - ic2));
        const float v2 = ic2 + g * v1;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        return x - 2.0f * k * v1;
    }

    void reset() noexcept { ic1 = ic2 = 0.0f; }
};

//==============================================================================
/** Cadena de 4 a 8 all-pass por canal (dispersión de fase). */
class Smear
{
public:
    static constexpr int numStages = 8;

    static float centreFrequency (float amount) noexcept { return 600.0f * std::pow (0.15f, amount); }
    static float resonance (float amount) noexcept       { return 0.7f + 7.0f * amount; }
    static float stageCount (float amount) noexcept      { return 4.0f + 4.0f * amount; }

    /** Retardo de grupo aproximado (ms), para mostrarlo en la interfaz. */
    static float approximateDelayMs (float amount) noexcept
    {
        if (amount <= 0.0f)
            return 0.0f;

        const float perStage = 4.0f * resonance (amount) / (2.0f * pi * centreFrequency (amount));
        return 1000.0f * perStage * stageCount (amount) * juce::jmin (1.0f, amount * 10.0f);
    }

    void prepare (double newSampleRate) noexcept
    {
        sampleRate = static_cast<float> (newSampleRate);
        reset();
    }

    void reset() noexcept
    {
        for (auto& channel : filters)
            for (auto& f : channel)
                f.reset();

        counter = 0;
        lfoPhase = 0.0f;
    }

    void process (float& left, float& right, float amount) noexcept
    {
        if (counter == 0)
            update (amount);

        counter = (counter + 1) % updateInterval;

        float* io[2] = { &left, &right };

        for (size_t ch = 0; ch < 2; ++ch)
        {
            float x = *io[ch];

            for (size_t i = 0; i < numStages; ++i)
            {
                // Todas las etapas procesan siempre; así activarlas no produce clics.
                const float y = filters[ch][i].process (x);
                x += stageMix[i] * (y - x);
            }

            *io[ch] = x;
        }
    }

private:
    static constexpr int updateInterval = 16;

    void update (float amount) noexcept
    {
        lfoPhase += 0.23f * updateInterval / sampleRate;
        lfoPhase -= std::floor (lfoPhase);

        const float centre = centreFrequency (amount);
        const float q = resonance (amount);
        const float count = stageCount (amount);
        const float engage = juce::jmin (1.0f, amount * 10.0f); // 0 % = transparente

        for (size_t ch = 0; ch < 2; ++ch)
        {
            const float wobble = 1.0f + 0.04f * amount
                                          * std::sin (2.0f * pi * (lfoPhase + 0.25f * static_cast<float> (ch)));

            for (size_t i = 0; i < numStages; ++i)
            {
                const float spread = std::pow (2.0f, (static_cast<float> (i) - 3.5f) * 0.11f);
                filters[ch][i].set (centre * spread * wobble, q, sampleRate);
            }
        }

        for (size_t i = 0; i < numStages; ++i)
            stageMix[i] = engage * juce::jlimit (0.0f, 1.0f, count - static_cast<float> (i));
    }

    std::array<std::array<AllPass, numStages>, 2> filters;
    std::array<float, numStages> stageMix {};
    float sampleRate = 44100.0f, lfoPhase = 0.0f;
    int counter = 0;
};

//==============================================================================
/** Nube granular estéreo sobre un buffer circular de 2 segundos. */
class Granular
{
public:
    void prepare (double newSampleRate)
    {
        sampleRate = static_cast<float> (newSampleRate);
        size = static_cast<int> (newSampleRate * 2.0);

        for (auto& b : buffer)
            b.assign (static_cast<size_t> (size), 0.0f);

        for (size_t i = 0; i < window.size(); ++i)
            window[i] = 0.5f - 0.5f * std::cos (2.0f * pi * static_cast<float> (i)
                                                / static_cast<float> (window.size() - 1));

        freezeStep = 1.0f / (0.03f * sampleRate);
        reset();
    }

    // No reserva memoria: se puede llamar desde el hilo de audio.
    void reset() noexcept
    {
        for (auto& b : buffer)
            std::fill (b.begin(), b.end(), 0.0f);

        for (auto& g : grains)
            g.active = false;

        writePos = 0;
        filled = 0;
        samplesToNextGrain = 0.0f;
        writeGate = 1.0f;
        hasSignal = false;
    }

    void process (float inL, float inR, float& outL, float& outR,
                  float grainMs, float spray, bool freeze) noexcept
    {
        // No se congela un buffer vacío (p. ej. al abrir un proyecto con FREEZE activo).
        const bool canFreeze = hasSignal && filled > static_cast<int> (sampleRate * 0.25f);
        const float target = (freeze && canFreeze) ? 0.0f : 1.0f;

        writeGate = target > writeGate ? juce::jmin (target, writeGate + freezeStep)
                                       : juce::jmax (target, writeGate - freezeStep);

        if (writeGate > 0.0f)
        {
            const auto w = static_cast<size_t> (writePos);
            buffer[0][w] += writeGate * (inL - buffer[0][w]);
            buffer[1][w] += writeGate * (inR - buffer[1][w]);

            hasSignal = hasSignal || std::abs (inL) + std::abs (inR) > 0.002f;
            writePos = (writePos + 1) % size;
            filled = juce::jmin (filled + 1, size);
        }

        samplesToNextGrain -= 1.0f;

        if (samplesToNextGrain <= 0.0f)
        {
            const float length = juce::jmax (32.0f, grainMs * 0.001f * sampleRate);
            spawn (length, spray, writeGate < 0.5f);
            samplesToNextGrain += length * 0.25f * (1.0f + spray * (random.nextFloat() - 0.5f));
        }

        outL = 0.0f;
        outR = 0.0f;

        for (auto& g : grains)
        {
            if (! g.active)
                continue;

            const float env = window[static_cast<size_t> (g.phase * static_cast<float> (window.size() - 1))];
            outL += env * g.gainL * read (0, g.readL);
            outR += env * g.gainR * read (1, g.readR);

            advance (g.readL, g.rate);
            advance (g.readR, g.rate);
            g.phase += g.phaseStep;
            g.active = g.phase < 1.0f;
        }

        outL *= 0.6f; // compensa el solapamiento de 4 granos
        outR *= 0.6f;
    }

private:
    struct Grain
    {
        double readL = 0.0, readR = 0.0;
        float rate = 1.0f, phase = 0.0f, phaseStep = 0.0f, gainL = 1.0f, gainR = 1.0f;
        bool active = false;
    };

    void spawn (float length, float spray, bool frozen) noexcept
    {
        for (auto& g : grains)
        {
            if (g.active)
                continue;

            // La distancia mínima impide que el grano cruce el punto de escritura.
            const float minDelay = length * 1.02f + 64.0f;
            const float maxDelay = static_cast<float> (size) - length - 0.02f * sampleRate;
            const float spread = (frozen ? juce::jmax (0.35f, spray * 1.4f) : spray * 0.6f) * sampleRate;

            float delay = minDelay + random.nextFloat() * spread;
            delay = juce::jlimit (minDelay, juce::jmax (minDelay, maxDelay), delay);

            if (frozen)
                delay = juce::jmin (delay, juce::jmax (minDelay, static_cast<float> (filled)));

            const float offset = spray * random.nextFloat() * 0.008f * sampleRate;
            const float pan = (random.nextFloat() * 2.0f - 1.0f) * spray * 0.6f;

            g.readL = wrap (static_cast<double> (writePos) - static_cast<double> (delay));
            g.readR = wrap (g.readL - static_cast<double> (offset));
            g.rate = 1.0f + (random.nextFloat() - 0.5f) * spray * 0.008f;
            g.phase = 0.0f;
            g.phaseStep = 1.0f / length;
            g.gainL = 1.0f - juce::jmax (0.0f, pan);
            g.gainR = 1.0f + juce::jmin (0.0f, pan);
            g.active = true;
            return;
        }
    }

    double wrap (double p) const noexcept
    {
        const auto s = static_cast<double> (size);
        while (p < 0.0) p += s;
        while (p >= s)  p -= s;
        return p;
    }

    void advance (double& p, float rate) const noexcept
    {
        p += static_cast<double> (rate);
        if (p >= static_cast<double> (size))
            p -= static_cast<double> (size);
    }

    float read (size_t channel, double pos) const noexcept
    {
        const int i0 = static_cast<int> (pos);
        const int i1 = (i0 + 1) % size;
        const float frac = static_cast<float> (pos - static_cast<double> (i0));
        const float a = buffer[channel][static_cast<size_t> (i0)];
        return a + frac * (buffer[channel][static_cast<size_t> (i1)] - a);
    }

    std::array<std::vector<float>, 2> buffer;
    std::array<Grain, 32> grains;
    std::array<float, 1024> window {};
    juce::Random random { 0x5ac1a1 };
    float sampleRate = 44100.0f, samplesToNextGrain = 0.0f, writeGate = 1.0f, freezeStep = 0.001f;
    int size = 1, writePos = 0, filled = 0;
    bool hasSignal = false;
};

//==============================================================================
/** Línea de retardo con lectura fraccional. */
class Delay
{
public:
    void prepare (int maxSamples)
    {
        data.assign (static_cast<size_t> (maxSamples + 4), 0.0f);
        pos = 0;
    }

    void reset() noexcept { std::fill (data.begin(), data.end(), 0.0f); }

    void push (float x) noexcept
    {
        data[static_cast<size_t> (pos)] = x;
        pos = (pos + 1) % static_cast<int> (data.size());
    }

    float read (float delaySamples) const noexcept
    {
        const int n = static_cast<int> (data.size());
        float p = static_cast<float> (pos) - delaySamples;
        if (p < 0.0f)
            p += static_cast<float> (n);

        const int i0 = static_cast<int> (p) % n;
        const float frac = p - std::floor (p);
        const float a = data[static_cast<size_t> (i0)];
        return a + frac * (data[static_cast<size_t> ((i0 + 1) % n)] - a);
    }

private:
    std::vector<float> data;
    int pos = 0;
};

//==============================================================================
/** Delay estéreo cruzado con octava arriba y low-pass (4.2 kHz) en el feedback. */
class Glass
{
public:
    void prepare (double newSampleRate)
    {
        const auto sr = static_cast<float> (newSampleRate);
        const float timesMs[2] = { 37.0f, 53.0f };
        shiftWindow = 0.045f * sr;

        for (size_t ch = 0; ch < 2; ++ch)
        {
            delayTime[ch] = timesMs[ch] * 0.001f * sr;
            lines[ch].prepare (static_cast<int> (delayTime[ch]) + 2);
            shifter[ch].prepare (static_cast<int> (shiftWindow) + 4);
        }

        lowCoeff  = 1.0f - std::exp (-2.0f * pi * 4200.0f / sr);
        highCoeff = 1.0f - std::exp (-2.0f * pi * 220.0f / sr);
        reset();
    }

    void reset() noexcept
    {
        for (size_t ch = 0; ch < 2; ++ch)
        {
            lines[ch].reset();
            shifter[ch].reset();
            low1[ch] = low2[ch] = high[ch] = 0.0f;
        }

        phase = 0.0f;
    }

    void process (float& left, float& right, float amount) noexcept
    {
        const float delayed[2] = { lines[0].read (delayTime[0]), lines[1].read (delayTime[1]) };
        float* io[2] = { &left, &right };
        const float feedback = 0.82f * amount; // siempre < 1

        phase += 1.0f / shiftWindow;
        phase -= std::floor (phase);

        for (size_t ch = 0; ch < 2; ++ch)
        {
            const float source = delayed[1 - ch];
            shifter[ch].push (source);

            // Octava arriba: dos cabezas de lectura con ventanas sin² complementarias.
            float shifted = 0.0f;

            for (int head = 0; head < 2; ++head)
            {
                float ph = phase + 0.5f * static_cast<float> (head);
                ph -= std::floor (ph);
                const float w = std::sin (pi * ph);
                shifted += w * w * shifter[ch].read ((1.0f - ph) * shiftWindow + 2.0f);
            }

            float fb = 0.45f * source + 0.55f * shifted;
            low1[ch] += lowCoeff * (fb - low1[ch]);
            low2[ch] += lowCoeff * (low1[ch] - low2[ch]);
            high[ch] += highCoeff * (low2[ch] - high[ch]);
            fb = low2[ch] - high[ch];

            lines[ch].push (std::tanh (*io[ch] * 0.7f + fb * feedback));
            *io[ch] += delayed[ch] * amount * 0.9f;
        }
    }

private:
    std::array<Delay, 2> lines, shifter;
    std::array<float, 2> delayTime {}, low1 {}, low2 {}, high {};
    float shiftWindow = 2000.0f, phase = 0.0f, lowCoeff = 0.5f, highCoeff = 0.03f;
};

//==============================================================================
/** Seguidor de envolvente de la señal seca; devuelve la ganancia para la señal wet. */
class Ducker
{
public:
    void prepare (double sampleRate) noexcept
    {
        attack  = 1.0f - std::exp (-1.0f / (0.001f * static_cast<float> (sampleRate)));
        release = 1.0f - std::exp (-1.0f / (0.120f * static_cast<float> (sampleRate)));
        reset();
    }

    void reset() noexcept { envelope = 0.0f; }

    float process (float dryL, float dryR, float amount) noexcept
    {
        const float x = juce::jmax (std::abs (dryL), std::abs (dryR));
        envelope += (x > envelope ? attack : release) * (x - envelope);
        return 1.0f - 0.92f * amount * juce::jmin (1.0f, envelope * 3.0f);
    }

private:
    float attack = 0.1f, release = 0.001f, envelope = 0.0f;
};
} // namespace spx
