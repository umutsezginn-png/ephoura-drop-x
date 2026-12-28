#include "PluginProcessor.h"
#include "PluginEditor.h"

DropXAudioProcessor::DropXAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout DropXAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "build", 1 }, "Build",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.0f));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "mode", 1 }, "Mode",
        juce::StringArray { "CLUB", "STUTTER", "UKG CHOP", "TAPE", "VORTEX", "WASH" }, 0));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "curve", 1 }, "Curve",
        juce::StringArray { "LIN", "EXP", "S-CRV" }, 1));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "autoCut", 1 }, "Auto Cut", true));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "dropImpact", 1 }, "Drop Impact", true));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "bypass", 1 }, "Bypass", false));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "transient", 1 }, "Transient",
        juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "drive", 1 }, "Drive",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.25f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "output", 1 }, "Output",
        juce::NormalisableRange<float> (-12.0f, 6.0f, 0.1f), 0.0f));

    return { params.begin(), params.end() };
}

void DropXAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = currentSampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (samplesPerBlock);
    spec.numChannels = static_cast<juce::uint32> (juce::jmax (1, getTotalNumOutputChannels()));
    engine.prepare (spec);
}

void DropXAudioProcessor::releaseResources()
{
    engine.reset();
}

bool DropXAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto outSet = layouts.getMainOutputChannelSet();
    if (outSet != juce::AudioChannelSet::mono() && outSet != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == outSet;
}

void DropXAudioProcessor::triggerAutoBuild (int bars)
{
    if (bars <= 0)
    {
        autoTriggerActive.store (false);
        autoTriggerBars.store (0);
        activeTriggerBars = 0;
        return;
    }
    activeTriggerBars = bars;
    triggerProgress = 0.0;
    autoTriggerBars.store (bars);
    autoTriggerActive.store (true);
}

void DropXAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // Read DAW BPM
    double bpm = 126.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (pos->getBpm().hasValue() && *pos->getBpm() > 20.0)
                bpm = *pos->getBpm();
    currentBpm.store (bpm);

    // Handle 1 / 2 / 4 BAR automatic build ramp
    if (autoTriggerActive.load() && activeTriggerBars > 0)
    {
        const double barSeconds = (60.0 / bpm) * 4.0 * static_cast<double> (activeTriggerBars);
        const double blockSeconds = static_cast<double> (buffer.getNumSamples()) / currentSampleRate;
        triggerProgress += blockSeconds / juce::jmax (0.1, barSeconds);

        if (auto* buildParam = apvts.getParameter ("build"))
        {
            if (triggerProgress >= 1.0)
            {
                buildParam->setValueNotifyingHost (0.0f);
                autoTriggerActive.store (false);
                autoTriggerBars.store (0);
                activeTriggerBars = 0;
            }
            else
            {
                buildParam->setValueNotifyingHost (static_cast<float> (triggerProgress));
            }
        }
    }

    TransitionEngine::Parameters p;
    p.build      = apvts.getRawParameterValue ("build")->load();
    p.mode       = static_cast<TransitionEngine::Mode> (static_cast<int> (apvts.getRawParameterValue ("mode")->load()));
    p.curve      = static_cast<TransitionEngine::Curve> (static_cast<int> (apvts.getRawParameterValue ("curve")->load()));
    p.autoCut    = apvts.getRawParameterValue ("autoCut")->load() > 0.5f;
    p.dropImpact = apvts.getRawParameterValue ("dropImpact")->load() > 0.5f;
    p.bypass     = apvts.getRawParameterValue ("bypass")->load() > 0.5f;
    p.transient  = apvts.getRawParameterValue ("transient")->load();
    p.drive      = apvts.getRawParameterValue ("drive")->load();
    p.outputDb   = apvts.getRawParameterValue ("output")->load();
    p.bpm        = bpm;

    engine.process (buffer, p);

    if (engine.consumeDropTriggeredFlag())
        dropFlashFlag.store (true);

    // Update stereo peak meters
    const int numSamples = buffer.getNumSamples();
    const float peakL = buffer.getMagnitude (0, 0, numSamples);
    const float peakR = buffer.getNumChannels() > 1 ? buffer.getMagnitude (1, 0, numSamples) : peakL;

    meterLeft.store (peakL);
    meterRight.store (peakR);
}

void DropXAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void DropXAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* DropXAudioProcessor::createEditor()
{
    return new DropXAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DropXAudioProcessor();
}
