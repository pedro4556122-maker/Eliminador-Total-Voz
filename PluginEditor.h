#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include "PluginProcessor.h"

class EliminadorTotalEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit EliminadorTotalEditor(EliminadorTotalProcessor&);
    ~EliminadorTotalEditor() override = default;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    EliminadorTotalProcessor& processor;

    struct KnobItem
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    std::array<KnobItem, 8> knobs;
    juce::TextButton learnButton { "Aprender Ruido" };
    juce::TextButton clearButton { "Limpiar Perfil" };

    float redDb = 0.0f;
    bool hasProf = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EliminadorTotalEditor)
};
