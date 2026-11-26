#pragma once
// The test plugin's window: the preset picker, "Open synth" (Surge's own editor in its own window),
// and the knobs as a web page in JUCE's web view, which proves the web stack works on Surge's JUCE fork
// (the pad's real window will be that web page). Linux test builds have no web view and show sliders.

#include "PadProcessor.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <array>
#include <memory>

class PadEditor : public juce::AudioProcessorEditor, private juce::Timer
{
  public:
    explicit PadEditor(PadProcessor &);
    ~PadEditor() override;
    void paint(juce::Graphics &) override;
    void resized() override;

  private:
    void timerCallback() override;
    void refresh();

    PadProcessor &pad;
    juce::Label title, credit;
    juce::ComboBox picker;
    juce::TextButton openSynth{"Open synth"};
    int shownPreset = -1;

    static constexpr std::array<const char *, 4> knobIds{"level", "grain", "echo", "space"};
#if PAD_WEB
    std::optional<juce::WebBrowserComponent::Resource> resource(const juce::String &url);
    std::array<juce::WebSliderRelay, 4> relays{juce::WebSliderRelay{"level"}, juce::WebSliderRelay{"grain"},
                                               juce::WebSliderRelay{"echo"}, juce::WebSliderRelay{"space"}};
    std::unique_ptr<juce::WebBrowserComponent> web;
    std::vector<std::unique_ptr<juce::WebSliderParameterAttachment>> webAttachments;
#else
    std::array<juce::Slider, 4> sliders;
    std::array<juce::Label, 4> labels;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> attachments;
#endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PadEditor)
};
