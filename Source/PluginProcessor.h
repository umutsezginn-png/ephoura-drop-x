#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "DSP/TransitionEngine.h"
#include <atomic>

class DropXAudioProcessor : public juce::AudioProcessor
{
public:
    DropXAudioProcessor();
    ~DropXAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    void triggerAutoBuild (int bars);

    std::atomic<float> meterLeft { 0.0f };
    std::atomic<float> meterRight { 0.0f };
    std::atomic<double> currentBpm { 126.0 };
    std::atomic<bool> autoTriggerActive { false };
    std::atomic<int> autoTriggerBars { 0 };
    std::atomic<bool> dropFlashFlag { false };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    TransitionEngine engine;
    double currentSampleRate = 44100.0;
    double triggerProgress = 0.0;
    int activeTriggerBars = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DropXAudioProcessor)
};
