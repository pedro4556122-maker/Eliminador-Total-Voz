#pragma once
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>
#include <atomic>

class EliminadorTotalDSP
{
public:
    static constexpr int fftOrder = 11; // 2048
    static constexpr int fftSize = 1 << fftOrder;
    static constexpr int numBins = fftSize / 2 + 1;
    static constexpr int hopSize = fftSize / 4; // 512

    EliminadorTotalDSP()
        : forwardFFT(fftOrder),
          window(fftSize, juce::dsp::WindowingFunction<float>::hann)
    {
    }

    void prepare(double sampleRate, int samplesPerBlock, int numChannels)
    {
        sr = sampleRate;
        channels = std::max(1, numChannels);

        juce::dsp::ProcessSpec spec{ sampleRate, static_cast<juce::uint32>(samplesPerBlock), static_cast<juce::uint32>(channels) };
        hpf.prepare(spec);
        lpf.prepare(spec);
        limiter.prepare(spec);

        limiter.setThreshold(-1.0f);
        limiter.setRelease(30.0f);

        channelStates.resize(channels);
        for (auto& st : channelStates)
            st.reset();

        gateEnv = 0.0f;
        currentRedDb = 0.0f;
        updateFilters(105.0f, 12500.0f);
    }

    void triggerLearnNoise() { learnRequested.store(true); }
    void triggerClearNoise() { clearRequested.store(true); }

    void updateFilters(float hpfHz, float lpfHz)
    {
        if (sr <= 0.0) return;
        *hpf.state = *juce::dsp::IIR::Coefficients<float>::makeHighPass(
            sr, juce::jlimit(40.0f, 260.0f, hpfHz), 0.78f);
        *lpf.state = *juce::dsp::IIR::Coefficients<float>::makeLowPass(
            sr, juce::jlimit(5000.0f, 18000.0f, lpfHz), 0.72f);
    }

    void process(juce::AudioBuffer<float>& buffer,
                 float hpfHz,
                 float lpfHz,
                 float spectralAmtPct,
                 float floorDb,
                 float gateThreshDb,
                 float gateRangeDb,
                 float transientAmtPct,
                 float outGainDb)
    {
        const int numChannels = buffer.getNumChannels();
        const int numSamples = buffer.getNumSamples();
        if (numChannels == 0 || numSamples == 0) return;

        updateFilters(hpfHz, lpfHz);

        juce::dsp::AudioBlock<float> block(buffer);
        juce::dsp::ProcessContextReplacing<float> ctx(block);

        // 1. Corte de retumbo/hum y siseo extremo fuera del rango vocal
        hpf.process(ctx);
        lpf.process(ctx);

        // 2. Sustracción espectral agresiva (ruido constante + adaptación en silencios)
        const bool doLearn = learnRequested.exchange(false);
        const bool doClear = clearRequested.exchange(false);
        const float specAmt = juce::jlimit(0.0f, 1.0f, spectralAmtPct * 0.01f);
        const float floorGain = juce::Decibels::decibelsToGain(floorDb);

        float redSum = 0.0f;
        int redFrames = 0;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& st = channelStates[ch % static_cast<int>(channelStates.size())];
            if (doClear) st.clearProfile();

            float* data = buffer.getWritePointer(ch);
            for (int i = 0; i < numSamples; ++i)
            {
                st.inputFifo[st.fifoWritePos] = data[i];
                st.fifoWritePos = (st.fifoWritePos + 1) % fftSize;
                st.samplesSinceHop++;

                if (st.samplesSinceHop >= hopSize)
                {
                    st.samplesSinceHop = 0;
                    processSpectralFrame(st, specAmt, floorGain, doLearn, redSum, redFrames);
                }

                data[i] = st.outputAccum[st.accumReadPos] * 1.5f;
                st.outputAccum[st.accumReadPos] = 0.0f;
                st.accumReadPos = (st.accumReadPos + 1) % fftSize;
            }
        }

        // 3. Compuerta/atenuador de pausas + supresor de picos impulsivos (clics/golpes)
        const float gateThreshLin = juce::Decibels::decibelsToGain(gateThreshDb);
        const float gateFloorLin = juce::Decibels::decibelsToGain(-std::abs(gateRangeDb));
        const float transAmt = juce::jlimit(0.0f, 1.0f, transientAmtPct * 0.01f);
        const float atk = 1.0f - std::exp(-1.0f / (static_cast<float>(sr) * 0.0015f));
        const float rel = 1.0f - std::exp(-1.0f / (static_cast<float>(sr) * 0.085f));

        for (int i = 0; i < numSamples; ++i)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
                peak = std::max(peak, std::abs(buffer.getSample(ch, i)));

            gateEnv += (peak - gateEnv) * (peak > gateEnv ? atk : rel);

            float gateGain = 1.0f;
            if (gateEnv < gateThreshLin)
            {
                float ratio = juce::jlimit(0.0f, 1.0f, gateEnv / std::max(gateThreshLin, 1e-6f));
                gateGain = gateFloorLin + (1.0f - gateFloorLin) * (ratio * ratio);
            }

            for (int ch = 0; ch < numChannels; ++ch)
            {
                float s = buffer.getSample(ch, i) * gateGain;

                // Supresor rápido de picos impulsivos aislados (golpes/chasquidos)
                float& prev = prevSample[ch % 2];
                float diff = std::abs(s - prev);
                if (transAmt > 0.001f && diff > 0.35f && peak < 0.85f)
                {
                    float spikeAtt = 1.0f - transAmt * juce::jlimit(0.0f, 0.75f, (diff - 0.35f) * 1.4f);
                    s *= spikeAtt;
                }
                prev = s;

                buffer.setSample(ch, i, s);
            }
        }

        // 4. Ganancia de salida + limitador de seguridad
        buffer.applyGain(juce::Decibels::decibelsToGain(outGainDb));
        limiter.process(ctx);

        if (redFrames > 0)
        {
            float avgDb = redSum / static_cast<float>(redFrames);
            currentRedDb = currentRedDb * 0.75f + avgDb * 0.25f;
        }
    }

    float getReductionDb() const noexcept { return currentRedDb; }
    bool hasProfile() const noexcept { return !channelStates.empty() && channelStates[0].profileFrames > 0; }

private:
    struct ChannelState
    {
        std::array<float, fftSize> inputFifo{};
        std::array<float, fftSize * 2> fftData{};
        std::array<float, fftSize> outputAccum{};
        std::array<float, numBins> noiseMag{};
        std::array<float, numBins> prevGain{};
        std::array<float, numBins> smoothedMag{};

        int fifoWritePos = 0;
        int accumReadPos = 0;
        int samplesSinceHop = 0;
        int profileFrames = 0;

        void reset()
        {
            inputFifo.fill(0.0f);
            fftData.fill(0.0f);
            outputAccum.fill(0.0f);
            smoothedMag.fill(0.0f);
            prevGain.fill(1.0f);
            fifoWritePos = 0;
            accumReadPos = 0;
            samplesSinceHop = 0;
            clearProfile();
        }

        void clearProfile()
        {
            noiseMag.fill(1e-6f);
            profileFrames = 0;
        }
    };

    void processSpectralFrame(ChannelState& st, float specAmt, float floorGain, bool captureNoise, float& redSum, int& redFrames)
    {
        for (int i = 0; i < fftSize; ++i)
            st.fftData[i] = st.inputFifo[(st.fifoWritePos + i) % fftSize];
        std::fill(st.fftData.begin() + fftSize, st.fftData.end(), 0.0f);

        window.multiplyWithWindowingTable(st.fftData.data(), fftSize);
        forwardFFT.performRealOnlyForwardTransform(st.fftData.data(), true);

        const float binHz = static_cast<float>(sr) / static_cast<float>(fftSize);
        float vocalSum = 0.0f;
        int vocalCount = 0;
        for (int b = 1; b < numBins; ++b)
        {
            float hz = b * binHz;
            if (hz >= 160.0f && hz <= 4000.0f)
            {
                float re = st.fftData[2 * b];
                float im = st.fftData[2 * b + 1];
                vocalSum += std::sqrt(re * re + im * im);
                vocalCount++;
            }
        }
        const bool voiceActive = (vocalCount > 0 ? vocalSum / vocalCount : 0.0f) > 0.015f;

        float avgGain = 1.0f;
        for (int b = 0; b < numBins; ++b)
        {
            float re = st.fftData[2 * b];
            float im = st.fftData[2 * b + 1];
            float mag = std::sqrt(re * re + im * im) + 1e-9f;

            st.smoothedMag[b] = st.smoothedMag[b] * 0.6f + mag * 0.4f;

            if (captureNoise)
            {
                float alpha = st.profileFrames == 0 ? 1.0f : 0.25f;
                st.noiseMag[b] = st.noiseMag[b] * (1.0f - alpha) + mag * alpha;
            }
            else if (!voiceActive)
            {
                float alpha = st.profileFrames < 12 ? 0.25f : 0.02f;
                st.noiseMag[b] = std::min(st.noiseMag[b] * (1.0f - alpha) + mag * alpha, st.noiseMag[b] * 1.15f + 1e-7f);
            }

            float overSub = 1.2f + specAmt * 3.0f;
            float clean = std::max(0.0f, st.smoothedMag[b] - overSub * st.noiseMag[b]);
            float minGain = voiceActive ? std::max(floorGain, 0.06f) : floorGain;
            float targetGain = juce::jlimit(minGain, 1.0f, clean / st.smoothedMag[b]);

            float g = st.prevGain[b] * 0.58f + targetGain * 0.42f;
            st.prevGain[b] = g;

            st.fftData[2 * b] = re * g;
            st.fftData[2 * b + 1] = im * g;
            avgGain += g;
        }

        if (captureNoise || !voiceActive)
            st.profileFrames = std::min(st.profileFrames + 1, 64);

        avgGain /= static_cast<float>(numBins);
        redSum += juce::Decibels::gainToDecibels(juce::jlimit(0.0001f, 1.0f, avgGain));
        redFrames++;

        forwardFFT.performRealOnlyInverseTransform(st.fftData.data());
        window.multiplyWithWindowingTable(st.fftData.data(), fftSize);

        for (int i = 0; i < fftSize; ++i)
            st.outputAccum[(st.accumReadPos + i) % fftSize] += st.fftData[i];
    }

    double sr = 48000.0;
    int channels = 2;
    float gateEnv = 0.0f;
    float currentRedDb = 0.0f;
    std::array<float, 2> prevSample{ 0.0f, 0.0f };

    juce::dsp::FFT forwardFFT;
    juce::dsp::WindowingFunction<float> window;
    std::vector<ChannelState> channelStates;

    std::atomic<bool> learnRequested{ false };
    std::atomic<bool> clearRequested{ false };

    using Filter = juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>>;
    Filter hpf, lpf;
    juce::dsp::Limiter<float> limiter;
};
