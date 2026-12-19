#include "PluginProcessor.h"
#include "PluginEditor.h"

EliminadorTotalProcessor::EliminadorTotalProcessor()
    : AudioProcessor(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMS", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout EliminadorTotalProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterFloat>("hpfHz", "Corte Graves (Hz)", 40.0f, 260.0f, 105.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("lpfHz", "Corte Agudos (Hz)", 5000.0f, 18000.0f, 12500.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("spectralAmt", "Limpieza Espectral (%)", 0.0f, 100.0f, 92.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("floorDb", "Piso Ruido (dB)", -96.0f, -30.0f, -78.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("gateThresh", "Umbral Pausas (dB)", -65.0f, -15.0f, -42.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("gateRange", "Atenuacion Pausas (dB)", 0.0f, 80.0f, 60.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("transientAmt", "Anti-Clics (%)", 0.0f, 100.0f, 70.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>("outGainDb", "Salida (dB)", -12.0f, 12.0f, 0.0f));

    return { params.begin(), params.end() };
}

void EliminadorTotalProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    dsp.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
}

void EliminadorTotalProcessor::releaseResources() {}

bool EliminadorTotalProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == mainOut;
}

void EliminadorTotalProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    dsp.process(
        buffer,
        apvts.getRawParameterValue("hpfHz")->load(),
        apvts.getRawParameterValue("lpfHz")->load(),
        apvts.getRawParameterValue("spectralAmt")->load(),
        apvts.getRawParameterValue("floorDb")->load(),
        apvts.getRawParameterValue("gateThresh")->load(),
        apvts.getRawParameterValue("gateRange")->load(),
        apvts.getRawParameterValue("transientAmt")->load(),
        apvts.getRawParameterValue("outGainDb")->load()
    );
}

void EliminadorTotalProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void EliminadorTotalProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState && xmlState->hasTagName(apvts.state.getType()))
        apvts.replaceState(juce::ValueTree::fromXml(*xmlState));
}

juce::AudioProcessorEditor* EliminadorTotalProcessor::createEditor()
{
    return new EliminadorTotalEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new EliminadorTotalProcessor();
}
