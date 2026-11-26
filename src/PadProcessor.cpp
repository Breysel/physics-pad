#include "PadProcessor.h"
#include "PadEditor.h"

#include "SurgeSynthProcessor.h"
#include "SurgeStorage.h"
#include "sst/plugininfra/paths.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstring>

juce::File PadProcessor::soundsFolderOverride;

juce::File PadProcessor::soundsFolder()
{
    if (soundsFolderOverride != juce::File())
        return soundsFolderOverride;
    // The binary sits in <bundle>/Contents/<platform folder>/; the sounds in <bundle>/Contents/Resources/sounds.
    auto bin = juce::File(juce::String(sst::plugininfra::paths::sharedLibraryBinaryPath().u8string()));
    return bin.getParentDirectory().getParentDirectory().getChildFile("Resources").getChildFile("sounds");
}

namespace pad
{
/** Surge's own editor, in a window of its own. The processor owns it, so it stays open while the pad's
 *  window is closed or the track changes, and closes before Surge does. */
class SynthWindow : public juce::DocumentWindow
{
  public:
    SynthWindow(juce::AudioProcessor &surgeIn, juce::AudioProcessorEditor *editorIn, const juce::String &title)
        : juce::DocumentWindow(title, juce::Colours::black, juce::DocumentWindow::closeButton, true),
          surge(surgeIn), editor(editorIn)
    {
        setUsingNativeTitleBar(true);
        setContentOwned(editorIn, true);
        setResizable(false, false);
        setAlwaysOnTop(true); // a plugin's second window would otherwise slip behind the host's
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }
    ~SynthWindow() override
    {
        // As a plugin host does: tell Surge its editor is going before deleting it, or Surge keeps
        // a dangling pointer and the next "Open synth" crashes (pad-tests found this).
        surge.editorBeingDeleted(editor);
        clearContentComponent();
    }
    void closeButtonPressed() override { setVisible(false); }

  private:
    juce::AudioProcessor &surge;
    juce::AudioProcessorEditor *editor;
};
} // namespace pad

static juce::File userFolder()
{
#if JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Application Support/Breysel/physics pad/Surge");
#else
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Breysel/physics pad/Surge");
#endif
}

juce::AudioProcessorValueTreeState::ParameterLayout PadProcessor::layout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<AudioParameterFloat>(ParameterID{"level", 1}, "Level", NormalisableRange<float>(-24.f, 6.f), 0.f,
                                                AudioParameterFloatAttributes().withLabel("dB")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID{"grain", 1}, "Grain", NormalisableRange<float>(0.f, 1.f), 0.f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID{"echo", 1}, "Echo", NormalisableRange<float>(0.f, 1.f), 0.f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID{"space", 1}, "Space", NormalisableRange<float>(0.f, 1.f), 0.f));
    return l;
}

PadProcessor::PadProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "pad", layout())
{
    auto sounds = soundsFolder();
    // Surge's factory data comes from the pad's own bundle and its user folder is the pad's own
    // (surge-patches/embed.patch), so an installed Surge XT is never touched.
    SurgeStorage::embedDataPath = sounds.getChildFile("surge").getFullPathName().toStdString();
    SurgeStorage::embedUserDataPath = userFolder().getFullPathName().toStdString();

    soundBank = pad::Bank::forFolder(sounds);
    inner = std::make_unique<SurgeSynthProcessor>();
    inner->inputIsLatent = true; // its audio input is silent; no block-size warnings
    setLatencySamples(chain.latency());

    if (!soundBank->presets().empty())
    {
        loadPresetSound(0, true);
        sampler.setInstrument(pendingInstrument);
        instrumentReady = false;
    }
}

PadProcessor::~PadProcessor()
{
    cancelPendingUpdate();
    window.reset(); // Surge's editor goes before Surge
    inner.reset();
}

const std::vector<pad::Preset> &PadProcessor::presets() const { return soundBank->presets(); }

void PadProcessor::selectPreset(int index)
{
    if (index < 0 || index >= int(presets().size()))
        return;
    requested = index;
    if (juce::MessageManager::getInstanceWithoutCreating() &&
        juce::MessageManager::getInstance()->isThisTheMessageThread())
        applyPendingPreset();
    else
        triggerAsyncUpdate();
}

void PadProcessor::handleAsyncUpdate() { applyPendingPreset(); }

void PadProcessor::applyPendingPreset()
{
    const int index = requested.exchange(-1);
    if (index < 0 || index >= int(presets().size()))
        return;
    loadPresetSound(index, !surgeStateRestoring);
    if (window && !presets()[size_t(index)].isSurge())
        window->setVisible(false);
}

void PadProcessor::loadPresetSound(int index, bool loadSurgePatch)
{
    const auto &p = presets()[size_t(index)];
    presetIndex = index;
    transpose = p.transpose;
    silenceNotes = true;
    if (p.isSurge())
    {
        if (loadSurgePatch)
        {
            // Surge's own queued path: it loads the patch at the start of its next block (or now, when
            // no audio runs), the same way its own patch browser does.
            auto path = soundBank->patchFile(p).getFullPathName().toStdString();
            auto &s = *inner->surge;
            std::strncpy(s.patchid_file, path.c_str(), FILENAME_MAX - 1);
            s.patchid_file[FILENAME_MAX - 1] = 0;
            s.has_patchid_file = true;
            s.processAudioThreadOpsWhenAudioEngineUnavailable();
        }
        engineSurge = 1;
    }
    else
    {
        auto ins = soundBank->instrument(p);
        {
            juce::SpinLock::ScopedLockType g(instrumentLock);
            pendingInstrument = ins;
        }
        instrumentReady = true;
        engineSurge = 0;
    }
}

void PadProcessor::openSynthWindow()
{
    if (presets().empty() || !presets()[size_t(currentPreset())].isSurge())
        return;
    if (!window)
    {
        auto *ed = inner->createEditorIfNeeded();
        if (!ed)
            return;
        window = std::make_unique<pad::SynthWindow>(*inner, ed, "Synth: " + juce::String(presets()[size_t(currentPreset())].name));
    }
    window->setName("Synth: " + juce::String(presets()[size_t(currentPreset())].name));
    window->setVisible(true);
    window->toFront(true);
}

void PadProcessor::closeSynthWindow() { window.reset(); }

bool PadProcessor::synthWindowOpen() const { return window && window->isVisible(); }

void PadProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    inner->setPlayConfigDetails(2, 2, sampleRate, samplesPerBlock);
    inner->setRateAndBufferSizeDetails(sampleRate, samplesPerBlock);
    inner->prepareToPlay(sampleRate, samplesPerBlock);
    sampler.prepare(sampleRate);
    chain.prepare(sampleRate);
    innerBuffer.setSize(2, samplesPerBlock);
    engineMidi.ensureSize(4096);
}

void PadProcessor::releaseResources() { inner->releaseResources(); }

bool PadProcessor::isBusesLayoutSupported(const BusesLayout &layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && layouts.getMainInputChannelSet().isDisabled();
}

void PadProcessor::renderSampler(juce::AudioBuffer<float> &buffer, const juce::MidiBuffer &midi)
{
    auto *l = buffer.getWritePointer(0);
    auto *r = buffer.getWritePointer(1);
    int pos = 0;
    const int n = buffer.getNumSamples();
    for (const auto m : midi)
    {
        const int at = juce::jlimit(0, n, m.samplePosition);
        if (at > pos)
        {
            sampler.render(l + pos, r + pos, at - pos);
            pos = at;
        }
        const auto msg = m.getMessage();
        if (msg.isNoteOn())
            sampler.noteOn(msg.getNoteNumber(), msg.getVelocity());
        else if (msg.isNoteOff())
            sampler.noteOff(msg.getNoteNumber());
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            sampler.allNotesOff();
    }
    if (pos < n)
        sampler.render(l + pos, r + pos, n - pos);
}

void PadProcessor::processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();

    if (instrumentReady.exchange(false))
    {
        juce::SpinLock::ScopedTryLockType g(instrumentLock);
        if (g.isLocked())
            sampler.setInstrument(pendingInstrument);
        else
            instrumentReady = true;
    }
    if (silenceNotes.exchange(false))
    {
        sampler.allNotesOff();
        inner->surge->allNotesOff();
    }

    // The engines play the notes in the preset's register; MIDI out stays as played.
    engineMidi.clear();
    const int shift = transpose.load();
    for (const auto m : midi)
    {
        auto msg = m.getMessage();
        if (shift != 0 && (msg.isNoteOn() || msg.isNoteOff()))
            msg.setNoteNumber(juce::jlimit(0, 127, msg.getNoteNumber() + shift));
        engineMidi.addEvent(msg, m.samplePosition);
    }

    // Both engines always run, so a preset change lets the last sound ring out and Surge keeps
    // handling its own queue; only the preset's engine gets the notes.
    const bool surgePlays = engineSurge.load() != 0;
    if (innerBuffer.getNumSamples() < n)
        innerBuffer.setSize(2, n, false, false, true);
    juce::AudioBuffer<float> view(innerBuffer.getArrayOfWritePointers(), 2, n);
    view.clear();
    inner->setPlayHead(getPlayHead());
    if (surgePlays)
        inner->processBlock(view, engineMidi);
    else
    {
        juce::MidiBuffer none;
        inner->processBlock(view, none);
    }
    if (surgePlays)
        sampler.render(buffer.getWritePointer(0), buffer.getWritePointer(1), n);
    else
        renderSampler(buffer, engineMidi);
    buffer.addFrom(0, 0, view, 0, 0, n);
    buffer.addFrom(1, 0, view, 1, 0, n);

    double bpm = 120;
    if (auto *ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto b = pos->getBpm())
                bpm = *b;
    chain.setTempo(bpm);
    chain.setMix(pad::Chain::Grain, params.getRawParameterValue("grain")->load());
    chain.setMix(pad::Chain::Echo, params.getRawParameterValue("echo")->load());
    chain.setMix(pad::Chain::Space, params.getRawParameterValue("space")->load());
    chain.process(buffer.getWritePointer(0), buffer.getWritePointer(1), n);
    buffer.applyGain(juce::Decibels::decibelsToGain(params.getRawParameterValue("level")->load()));
    ++processedBlocks;
    // midi stays in the buffer: the pad passes its MIDI on unchanged (the fit comes later)
}

juce::MemoryBlock PadProcessor::surgeState()
{
    juce::MemoryBlock blob;
    auto &s = *inner->surge;
    {
        // A load still queued (the host restored a set and no audio ran since) is saved as it came
        // in: Surge's own save would read a half-loaded patch (a known crash).
        std::lock_guard<std::mutex> g(s.rawLoadQueueMutex);
        if (s.rawLoadEnqueued && s.enqueuedLoadData)
        {
            blob.append(s.enqueuedLoadData.get(), size_t(s.enqueuedLoadSize));
            return blob;
        }
    }
    inner->getStateInformation(blob);
    return blob;
}

void PadProcessor::getStateInformation(juce::MemoryBlock &dest)
{
    auto state = params.copyState();
    juce::ValueTree t("PadState");
    t.setProperty("version", 1, nullptr);
    const int idx = currentPreset();
    if (idx >= 0 && idx < int(presets().size()))
        t.setProperty("preset", juce::String(presets()[size_t(idx)].id), nullptr);
    t.appendChild(state, nullptr);
    if (idx >= 0 && idx < int(presets().size()) && presets()[size_t(idx)].isSurge())
        t.setProperty("surge", surgeState().toBase64Encoding(), nullptr); // the patch with any edits
    juce::MemoryOutputStream out(dest, false);
    t.writeToStream(out);
}

void PadProcessor::setStateInformation(const void *data, int size)
{
    auto t = juce::ValueTree::readFromData(data, size_t(size));
    if (!t.isValid() || t.getType().toString() != "PadState")
        return;
    if (auto p = t.getChildWithName(params.state.getType()); p.isValid())
        params.replaceState(p);
    const auto surgeBlob = t.getProperty("surge").toString();
    int idx = soundBank->indexOf(t.getProperty("preset").toString().toStdString());
    if (idx < 0)
        idx = 0;
    surgeStateRestoring = surgeBlob.isNotEmpty();
    requested = idx;
    applyPendingPreset();
    surgeStateRestoring = false;
    if (surgeBlob.isNotEmpty())
    {
        juce::MemoryBlock blob;
        blob.fromBase64Encoding(surgeBlob);
        inner->setStateInformation(blob.getData(), int(blob.getSize()));
    }
}

juce::AudioProcessorEditor *PadProcessor::createEditor() { return new PadEditor(*this); }

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() { return new PadProcessor(); }
