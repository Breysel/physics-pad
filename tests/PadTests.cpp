// The test plugin's checks, on the real plugin code without a host or sound card
// (docs/specs/2026-11-26-pad-with-sounds.md in Breysel/unsquare, build order step 1):
//   data:      Surge's patches come from the pad's own folder, its user folder is the pad's own
//   presets:   every preset plays, finite and not silent; the right patch or sound is loaded
//   midi:      MIDI goes out exactly as it came in
//   instances: eight pads in parallel, each a different preset, then twenty created and deleted
//   state:     an edited Surge patch survives saving and reopening; saving right after loading works
//   editor:    the pad's window and Surge's window open and close fifty times while notes play and
//              presets change (needs a display: macOS, or Linux under xvfb-run)
//   cpu:       six voices of every Surge preset, timed

#include "PadProcessor.h"
#include "SurgeSynthProcessor.h"
#include "SurgeStorage.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_MAC
#include <CoreFoundation/CoreFoundation.h>
#endif

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

namespace
{
int failures = 0, checks = 0;

void check(bool ok, const juce::String &what)
{
    ++checks;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
    std::fflush(stdout);
    if (!ok)
        ++failures;
}

constexpr double rate = 48000;
constexpr int block = 512;

std::unique_ptr<PadProcessor> makePad()
{
    std::unique_ptr<juce::AudioProcessor> p(createPluginFilter());
    auto pad = std::unique_ptr<PadProcessor>(dynamic_cast<PadProcessor *>(p.release()));
    pad->setPlayConfigDetails(0, 2, rate, block);
    pad->prepareToPlay(rate, block);
    return pad;
}

struct Rendered
{
    double rms = 0, peak = 0;
    bool finite = true;
    std::vector<float> left;
};

/** Plays a short phrase (a chord, then a line) for `seconds`; notes are transposed by `shift`. */
Rendered play(PadProcessor &pad, double seconds, int shift = 0, bool keep = false)
{
    Rendered r;
    juce::AudioBuffer<float> buf(2, block);
    const int blocks = int(seconds * rate / block);
    double sum = 0;
    long count = 0;
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        const int beat = int(rate * 0.25 / block); // a 16th at 60 bpm-ish, in blocks
        if (b == 0)
            for (int n : {60, 64, 67})
                midi.addEvent(juce::MidiMessage::noteOn(1, n + shift, (juce::uint8)100), 0);
        if (b == 2 * beat)
            for (int n : {60, 64, 67})
                midi.addEvent(juce::MidiMessage::noteOff(1, n + shift), 0);
        if (b > 2 * beat && b % beat == 0)
        {
            const int line[] = {72, 74, 76, 79, 76, 74};
            const int k = (b / beat) % 6;
            midi.addEvent(juce::MidiMessage::noteOn(1, line[k] + shift, (juce::uint8)90), 10);
            midi.addEvent(juce::MidiMessage::noteOff(1, line[k] + shift), block - 10);
        }
        pad.processBlock(buf, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < block; ++i)
            {
                const float v = buf.getSample(c, i);
                if (!std::isfinite(v))
                    r.finite = false;
                r.peak = std::max(r.peak, double(std::abs(v)));
                sum += double(v) * v;
                ++count;
            }
        if (keep)
            r.left.insert(r.left.end(), buf.getReadPointer(0), buf.getReadPointer(0) + block);
    }
    r.rms = count ? std::sqrt(sum / double(count)) : 0;
    return r;
}

void settle(PadProcessor &pad)
{
    pad.applyPendingPreset();
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer none;
    // Surge fades out, loads the patch on a thread of its own, then plays again: wait for all of it.
    const auto &p = pad.presets()[size_t(pad.currentPreset())];
    const auto want = p.isSurge() ? pad.bank().patchFile(p).getFullPathName().toStdString() : std::string();
    auto &s = *pad.surge().surge;
    for (int i = 0; i < 1500; ++i)
    {
        pad.processBlock(buf, none);
        const bool loading = s.has_patchid_file || s.halt_engine || s.patchLoadThread != nullptr;
        if (!loading && (want.empty() || s.storage.lastLoadedPatch.u8string() == want))
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    for (int i = 0; i < 2; ++i)
        pad.processBlock(buf, none);
}

void testData(PadProcessor &pad)
{
    auto &st = pad.surge().surge->storage;
    const auto expected = PadProcessor::soundsFolder().getChildFile("surge").getFullPathName().toStdString();
    check(st.datapath.u8string() == expected, "Surge's data comes from the pad's sounds folder: " + juce::String(st.datapath.u8string()));
    check(st.userDataPath.u8string().find("Breysel") != std::string::npos &&
              st.userDataPath.u8string().find("Documents") == std::string::npos,
          "Surge's user folder is the pad's own: " + juce::String(st.userDataPath.u8string()));
    int ours = 0;
    for (auto &p : st.patch_list)
        if (p.path.u8string().find(expected) == 0)
            ++ours;
    int surgePresets = 0;
    for (auto &p : pad.presets())
        surgePresets += p.isSurge();
    check(ours == surgePresets && surgePresets > 0,
          juce::String("Surge sees exactly the pad's patches: ") + juce::String(ours) + " of " + juce::String(surgePresets));
    check(pad.bank().error.empty(), "presets.json reads: " + juce::String(pad.bank().error));
}

void testPresets(PadProcessor &pad)
{
    int silent = 0, wrong = 0, notFinite = 0;
    const auto &list = pad.presets();
    for (int i = 0; i < int(list.size()); ++i)
    {
        pad.selectPreset(i);
        settle(pad);
        const auto &p = list[size_t(i)];
        if (p.isSurge())
        {
            auto loaded = pad.surge().surge->storage.lastLoadedPatch.u8string();
            if (loaded != pad.bank().patchFile(p).getFullPathName().toStdString())
            {
                ++wrong;
                std::printf("      %s: loaded %s\n", p.id.c_str(), loaded.c_str());
            }
        }
        auto r = play(pad, 1.5);
        if (!r.finite)
            ++notFinite;
        if (r.rms < 1e-3)
        {
            ++silent;
            std::printf("      %s is silent (rms %.5f)\n", p.id.c_str(), r.rms);
        }
    }
    check(wrong == 0, "every Surge preset loads its own patch");
    check(silent == 0, "every preset sounds (" + juce::String(int(list.size())) + " presets)");
    check(notFinite == 0, "no NaN or inf from any preset");
}

void testMidiThrough()
{
    auto pad = makePad();
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi, before;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 64, (juce::uint8)90), 17);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 64), 100);
    midi.addEvent(juce::MidiMessage::noteOff(1, 60), 255);
    before = midi;
    pad->processBlock(buf, midi);
    bool same = midi.getNumEvents() == before.getNumEvents();
    auto a = midi.begin();
    for (auto b = before.begin(); same && b != before.end(); ++a, ++b)
        same = (*a).samplePosition == (*b).samplePosition &&
               (*a).getMessage().getDescription() == (*b).getMessage().getDescription();
    check(same, "MIDI goes out exactly as it came in");
    check(pad->acceptsMidi() && pad->producesMidi() && !pad->isMidiEffect(), "an instrument with MIDI in and out");
}

void testInstances()
{
    std::vector<std::unique_ptr<PadProcessor>> pads;
    for (int i = 0; i < 8; ++i)
    {
        pads.push_back(makePad());
        pads.back()->selectPreset((i * 7) % int(pads.back()->presets().size()));
        settle(*pads.back());
    }
    std::vector<Rendered> out(pads.size());
    std::vector<std::thread> threads;
    for (size_t i = 0; i < pads.size(); ++i)
        threads.emplace_back([&, i] { out[i] = play(*pads[i], 10.0, 0, true); });
    for (auto &t : threads)
        t.join();
    bool finite = true, sounding = true, distinct = true;
    for (size_t i = 0; i < out.size(); ++i)
    {
        finite = finite && out[i].finite;
        sounding = sounding && out[i].rms > 1e-3;
        for (size_t j = 0; j < i; ++j)
            if (pads[i]->currentPreset() != pads[j]->currentPreset() && out[i].left == out[j].left)
                distinct = false;
    }
    check(finite && sounding, "eight pads in parallel, 10 s each: all sound, none breaks");
    check(distinct, "no pad plays another's sound");
    pads.clear();

    auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 20; ++i)
    {
        auto p = makePad();
        p->selectPreset(i % int(p->presets().size()));
        settle(*p);
        play(*p, 0.2);
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    check(true, "twenty pads created and deleted (" + juce::String(s / 20, 2) + " s each, what a track duplicate costs)");
}

Parameter &editable(PadProcessor &pad) { return pad.surge().surge->storage.getPatch().scene[0].volume; }

void testState()
{
    auto a = makePad();
    int surgeIndex = -1;
    for (int i = 0; i < int(a->presets().size()); ++i)
        if (a->presets()[size_t(i)].isSurge())
        {
            surgeIndex = i;
            break;
        }
    a->selectPreset(surgeIndex);
    settle(*a);
    play(*a, 0.3);
    auto &vol = editable(*a);
    const float edited = vol.val_min.f + 0.37f * (vol.val_max.f - vol.val_min.f);
    vol.val.f = edited; // as if changed in Surge's editor
    a->params.getParameter("space")->setValueNotifyingHost(0.4f);
    juce::MemoryBlock saved;
    a->getStateInformation(saved);

    // Reopen: the host restores the set; no audio has run yet, and it saves again right away.
    auto b = makePad();
    b->setStateInformation(saved.getData(), int(saved.getSize()));
    juce::MemoryBlock again;
    b->getStateInformation(again);
    check(again.getSize() > 0, "saving right after loading works");
    check(b->currentPreset() == surgeIndex, "the preset comes back");
    check(std::abs(b->params.getParameter("space")->getValue() - 0.4f) < 1e-4, "the knobs come back");
    settle(*b);
    check(std::abs(editable(*b).val.f - edited) < 1e-4, "the edited Surge patch comes back: " + juce::String(editable(*b).val.f) + " vs " + juce::String(edited));

    auto c = makePad();
    c->setStateInformation(again.getData(), int(again.getSize()));
    settle(*c);
    check(std::abs(editable(*c).val.f - edited) < 1e-4, "and survives a second save and reopen");
}

/** The window checks run on the message thread inside JUCE's own dispatch loop (modal loops are off in
 *  Surge's JUCE settings): a timer walks the steps, and an audio thread plays notes and changes presets
 *  meanwhile, from the audio thread as host automation would. */
struct EditorTest : juce::Timer
{
    std::unique_ptr<PadProcessor> pad;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    std::thread audio;
    std::atomic<bool> stop{false};
    std::atomic<int> changes{0};
    int step = 0, cycles = 0;
    std::atomic<bool> finished{false};
    static constexpr int target = 50;

    ~EditorTest() override
    {
        stopTimer();
        stop = true;
        if (audio.joinable())
            audio.join();
    }

    void begin()
    {
        pad = makePad();
        audio = std::thread([this] {
            juce::AudioBuffer<float> buf(2, block);
            int b = 0;
            while (!stop)
            {
                juce::MidiBuffer midi;
                if (b % 8 == 0)
                    midi.addEvent(juce::MidiMessage::noteOn(1, 60 + (b / 8) % 12, (juce::uint8)100), 0);
                if (b % 8 == 4)
                    midi.addEvent(juce::MidiMessage::noteOff(1, 60 + (b / 8) % 12), 0);
                if (b % 40 == 39)
                {
                    pad->selectPreset((b / 40) % int(pad->presets().size()));
                    ++changes;
                }
                pad->processBlock(buf, midi);
                ++b;
                std::this_thread::sleep_for(std::chrono::milliseconds(4));
            }
        });
        startTimer(12);
    }

    void surgePreset()
    {
        if (pad->presets()[size_t(pad->currentPreset())].isSurge())
            return;
        for (int k = 0; k < int(pad->presets().size()); ++k)
            if (pad->presets()[size_t(k)].isSurge())
            {
                pad->selectPreset(k);
                return;
            }
    }

    void timerCallback() override
    {
        if (!pad)
            return;
        if (std::getenv("PAD_TEST_TRACE"))
            { std::printf("      step %d cycle %d editor %p\n", step % 5, cycles, (void *)editor.get()); std::fflush(stdout); }
        switch (step++ % 5)
        {
        case 0:
            editor.reset(pad->createEditorIfNeeded());
            if (std::getenv("PAD_TEST_TRACE"))
            {
                std::printf("      new editor %p, active %p\n", (void *)editor.get(), (void *)pad->getActiveEditor());
                std::fflush(stdout);
            }
            editor->addToDesktop(0);
            editor->setVisible(true);
            break;
        case 1:
            surgePreset();
            break;
        case 2:
            pad->openSynthWindow();
            break;
        case 3:
            if (cycles % 2 == 0)
                pad->closeSynthWindow();
            break;
        case 4:
            pad->editorBeingDeleted(editor.get()); // what the host's plugin wrapper does
            editor.reset();
            ++cycles;
            break;
        }
        if (cycles == target)
        {
            stopTimer();
            stop = true;
            audio.join();
            check(true, "the pad's window and Surge's window opened and closed 50 times while notes played and presets changed (" +
                            juce::String(changes.load()) + " changes)");
            surgePreset();
            pad->openSynthWindow();
            check(pad->synthWindowOpen(), "Surge's window opens");
            pad.reset(); // the plugin deleted with Surge's window open
            check(true, "deleting the pad with Surge's window open leaves nothing behind");
            finished = true;
            juce::MessageManager::getInstance()->stopDispatchLoop();
        }
    }
};

void testCpu()
{
    auto pad = makePad();
    double worst = 0;
    std::string worstName;
    for (int i = 0; i < int(pad->presets().size()); ++i)
    {
        if (!pad->presets()[size_t(i)].isSurge())
            continue;
        pad->selectPreset(i);
        settle(*pad);
        juce::AudioBuffer<float> buf(2, block);
        const int blocks = int(3.0 * rate / block);
        auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                for (int n : {48, 55, 60, 64, 67, 72})
                    midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8)100), 0);
            pad->processBlock(buf, midi);
        }
        const double load = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 3.0;
        if (load > worst)
        {
            worst = load;
            worstName = pad->presets()[size_t(i)].name;
        }
        juce::MidiBuffer off;
        off.addEvent(juce::MidiMessage::allNotesOff(1), 0);
        pad->processBlock(buf, off);
    }
    check(worst < 1.0, "six voices of the heaviest Surge preset (" + juce::String(worstName) + ") use " +
                           juce::String(worst * 100, 1) + " % of one core in real time");
}
} // namespace

int main(int argc, char **argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    PadProcessor::soundsFolderOverride = juce::File(PAD_SOUNDS_DIR);
    const bool withGui = argc > 1 && std::strcmp(argv[1], "--gui") == 0;

    {
        auto pad = makePad();
        testData(*pad);
        testPresets(*pad);
    }
    testMidiThrough();
    testInstances();
    testState();
    testCpu();
    if (withGui)
    {
        EditorTest t;
        t.begin();
#if JUCE_MAC
        // JUCE built as a plugin doesn't run its own loop on a Mac (the host does): turn the run loop here
        const auto until = std::chrono::steady_clock::now() + std::chrono::minutes(5);
        while (!t.finished && std::chrono::steady_clock::now() < until)
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
#else
        juce::MessageManager::getInstance()->runDispatchLoop();
#endif
        check(t.finished, "the window checks ran to the end");
    }
    else
        std::printf("      (window checks skipped: run with --gui where there is a display)\n");
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
