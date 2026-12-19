#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "EliminadorTotalDSP.h"

class EliminadorTotalProcessor : public juce::AudioProcessor
{
public:
    EliminadorTotalProcessor();
    ~EliminadorTotalProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Eliminador Total Voz"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    juce::AudioProcessorValueTreeState apvts;

    void learnNoise() { dsp.triggerLearnNoise(); }
    void clearNoise() { dsp.triggerClearNoise(); }
    float getReductionDb() const noexcept { return dsp.getReductionDb(); }
    bool hasProfile() const noexcept { return dsp.hasProfile(); }

private:
    EliminadorTotalDSP dsp;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EliminadorTotalProcessor)
};
