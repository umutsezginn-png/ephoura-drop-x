#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include <optional>

class DropXAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  private juce::Timer
{
public:
    explicit DropXAudioProcessorEditor (DropXAudioProcessor&);
    ~DropXAudioProcessorEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void handleSetParam (const juce::var& payload);
    void handleTriggerBars (const juce::var& payload);
    void pushFullStateToUI();

    static std::optional<juce::WebBrowserComponent::Resource> getResource (const juce::String& url);

    DropXAudioProcessor& processorRef;
    juce::WebBrowserComponent webView;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DropXAudioProcessorEditor)
};
