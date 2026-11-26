#pragma once
// The pad's processor. Test-plugin stage (docs/specs/2026-11-26-pad-with-sounds.md in Breysel/unsquare,
// build order step 1): it holds a whole Surge XT inside and the shared sampler, plays the preset picked,
// runs Surge's effects after both, opens Surge's own editor in its own window, and passes its MIDI
// through unchanged (the fit comes later). Surge's parameters never reach the host.

#include "Bank.h"
#include "Chain.h"
#include "sampler.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include <atomic>
#include <memory>

class SurgeSynthProcessor;

namespace pad
{
class SynthWindow;
}

class PadProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
{
  public:
    /** Where the sounds folder is, when not inside the plugin's bundle (the tests set it). */
    static juce::File soundsFolderOverride;
    static juce::File soundsFolder();

    PadProcessor();
    ~PadProcessor() override;

    // presets ------------------------------------------------------------------------------
    const std::vector<pad::Preset> &presets() const;
    int currentPreset() const { return presetIndex.load(); }
    /** From any thread; the sound changes within a block or two. */
    void selectPreset(int index);
    /** Applies a pending preset now (the message thread; tests call it, the UI gets it via an async update). */
    void applyPendingPreset();
    const pad::Bank &bank() const { return *soundBank; }

    // Surge's own editor in its own window ---------------------------------------------------
    void openSynthWindow();
    void closeSynthWindow();
    bool synthWindowOpen() const;
    SurgeSynthProcessor &surge() { return *inner; }

    juce::AudioProcessorValueTreeState params;
    std::atomic<int> processedBlocks{0};

    // juce::AudioProcessor -------------------------------------------------------------------
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout &layouts) const override;
    void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor *createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String &) override {}

    void getStateInformation(juce::MemoryBlock &destData) override;
    void setStateInformation(const void *data, int sizeInBytes) override;

  private:
    void handleAsyncUpdate() override;
    void loadPresetSound(int index, bool loadSurgePatch);
    void renderSampler(juce::AudioBuffer<float> &buffer, const juce::MidiBuffer &midi);
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    juce::MemoryBlock surgeState();

    std::shared_ptr<pad::Bank> soundBank;
    std::unique_ptr<SurgeSynthProcessor> inner;
    unsquare::sampler::Sampler sampler{24};
    pad::Chain chain;
    std::unique_ptr<pad::SynthWindow> window;

    std::atomic<int> presetIndex{0};    // what the picker shows
    std::atomic<int> requested{-1};     // waiting to be loaded on the message thread
    std::atomic<int> engineSurge{0};    // 1: Surge plays, 0: the sampler
    std::atomic<int> transpose{0};
    std::atomic<bool> silenceNotes{false};
    std::shared_ptr<const unsquare::sampler::Instrument> pendingInstrument; // guarded by instrumentLock
    std::atomic<bool> instrumentReady{false};
    juce::SpinLock instrumentLock;
    bool surgeStateRestoring = false;

    juce::MidiBuffer engineMidi;
    juce::AudioBuffer<float> innerBuffer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PadProcessor)
};
