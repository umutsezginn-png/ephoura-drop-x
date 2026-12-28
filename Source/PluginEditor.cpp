#include "PluginEditor.h"
#include "BinaryData.h"

static juce::WebBrowserComponent::Options makeWebOptions (
    std::function<std::optional<juce::WebBrowserComponent::Resource> (const juce::String&)> provider,
    std::function<void (const juce::var&)> onSetParam,
    std::function<void (const juce::var&)> onTriggerBars,
    std::function<void (const juce::var&)> onReady)
{
    auto opts = juce::WebBrowserComponent::Options{}
        .withBackend (juce::WebBrowserComponent::Options::Backend::webview2)
        .withWinWebView2Options (
            juce::WebBrowserComponent::Options::WinWebView2{}
                .withUserDataFolder (juce::File::getSpecialLocation (juce::File::tempDirectory)
                                         .getChildFile ("ephouraDropXWebView2")))
        .withNativeIntegrationEnabled()
        .withResourceProvider (std::move (provider))
        .withEventListener ("setParam", std::move (onSetParam))
        .withEventListener ("triggerBars", std::move (onTriggerBars))
        .withEventListener ("uiReady", std::move (onReady));
    return opts;
}

DropXAudioProcessorEditor::DropXAudioProcessorEditor (DropXAudioProcessor& p)
    : AudioProcessorEditor (&p),
      processorRef (p),
      webView (makeWebOptions (
          [] (const juce::String& url) { return getResource (url); },
          [this] (const juce::var& payload) { handleSetParam (payload); },
          [this] (const juce::var& payload) { handleTriggerBars (payload); },
          [this] (const juce::var&) { pushFullStateToUI(); }))
{
    setSize (780, 560);
    setResizable (false, false);

    addAndMakeVisible (webView);
    webView.goToURL (juce::WebBrowserComponent::getResourceProviderRoot());

    startTimerHz (30);
}

void DropXAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xffece6dc));
}

void DropXAudioProcessorEditor::resized()
{
    webView.setBounds (getLocalBounds());
}

std::optional<juce::WebBrowserComponent::Resource> DropXAudioProcessorEditor::getResource (const juce::String& url)
{
    const auto cleanUrl = url == "/" ? juce::String ("/index.html") : url;
    if (cleanUrl == "/index.html")
    {
        const auto* raw = reinterpret_cast<const std::byte*> (DropXAssets::index_html);
        std::vector<std::byte> bytes (raw, raw + DropXAssets::index_htmlSize);
        return juce::WebBrowserComponent::Resource { std::move (bytes), "text/html; charset=utf-8" };
    }
    return std::nullopt;
}

void DropXAudioProcessorEditor::handleSetParam (const juce::var& payload)
{
    if (auto* obj = payload.getDynamicObject())
    {
        const auto id = obj->getProperty ("id").toString();
        const float value = static_cast<float> (obj->getProperty ("value"));

        if (auto* param = processorRef.apvts.getParameter (id))
        {
            const float norm = param->convertTo0to1 (value);
            param->beginChangeGesture();
            param->setValueNotifyingHost (norm);
            param->endChangeGesture();
        }
    }
}

void DropXAudioProcessorEditor::handleTriggerBars (const juce::var& payload)
{
    if (auto* obj = payload.getDynamicObject())
    {
        const int bars = static_cast<int> (obj->getProperty ("bars"));
        processorRef.triggerAutoBuild (bars);
    }
}

void DropXAudioProcessorEditor::pushFullStateToUI()
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("build",      processorRef.apvts.getRawParameterValue ("build")->load());
    obj->setProperty ("mode",       static_cast<int> (processorRef.apvts.getRawParameterValue ("mode")->load()));
    obj->setProperty ("curve",      static_cast<int> (processorRef.apvts.getRawParameterValue ("curve")->load()));
    obj->setProperty ("autoCut",    processorRef.apvts.getRawParameterValue ("autoCut")->load() > 0.5f);
    obj->setProperty ("dropImpact", processorRef.apvts.getRawParameterValue ("dropImpact")->load() > 0.5f);
    obj->setProperty ("bypass",     processorRef.apvts.getRawParameterValue ("bypass")->load() > 0.5f);
    obj->setProperty ("transient",  processorRef.apvts.getRawParameterValue ("transient")->load());
    obj->setProperty ("drive",      processorRef.apvts.getRawParameterValue ("drive")->load());
    obj->setProperty ("output",     processorRef.apvts.getRawParameterValue ("output")->load());
    obj->setProperty ("bpm",        processorRef.currentBpm.load());
    obj->setProperty ("trigBars",   processorRef.autoTriggerBars.load());

    webView.emitEventIfBrowserIsVisible ("state", juce::var (obj));
}

void DropXAudioProcessorEditor::timerCallback()
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("build",    processorRef.apvts.getRawParameterValue ("build")->load());
    obj->setProperty ("mode",     static_cast<int> (processorRef.apvts.getRawParameterValue ("mode")->load()));
    obj->setProperty ("curve",    static_cast<int> (processorRef.apvts.getRawParameterValue ("curve")->load()));
    obj->setProperty ("autoCut",  processorRef.apvts.getRawParameterValue ("autoCut")->load() > 0.5f);
    obj->setProperty ("dropImpact", processorRef.apvts.getRawParameterValue ("dropImpact")->load() > 0.5f);
    obj->setProperty ("bypass",   processorRef.apvts.getRawParameterValue ("bypass")->load() > 0.5f);
    obj->setProperty ("transient", processorRef.apvts.getRawParameterValue ("transient")->load());
    obj->setProperty ("drive",    processorRef.apvts.getRawParameterValue ("drive")->load());
    obj->setProperty ("output",   processorRef.apvts.getRawParameterValue ("output")->load());
    obj->setProperty ("meterL",   processorRef.meterLeft.load());
    obj->setProperty ("meterR",   processorRef.meterRight.load());
    obj->setProperty ("bpm",      processorRef.currentBpm.load());
    obj->setProperty ("trigBars", processorRef.autoTriggerBars.load());
    obj->setProperty ("dropFlash", processorRef.dropFlashFlag.exchange (false));

    webView.emitEventIfBrowserIsVisible ("telemetry", juce::var (obj));
}
