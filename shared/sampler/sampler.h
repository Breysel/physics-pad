#pragma once
// The sampler both products play their recorded sounds with (docs/specs/2026-11-26-pad-with-sounds.md).
// It works like Beat + Bass's player: the nearest recorded note is pitched to the note played, with a
// level trim, a tuning fix and a release fade. Pitching uses a windowed-sinc interpolator whose cutoff
// follows the pitch, so notes pitched up don't alias. Plain C++17: no JUCE, no Surge (README.md).
//
// Built now (what the pad plays): several voices, velocity layers, one-shots that play to the end,
// loop points, attack, release, a fade after a set time, tune, start offset, velocity curve.
// Read but not built yet: mono with glide; drum chokes and the note-to-drum map come with
// Beat + Bass's plugin.

#include "sound.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace unsquare::sampler
{

/** One recording, decoded. Mono recordings leave `right` empty. */
struct Audio
{
    std::vector<float> left, right;
    double sampleRate = 44100;
    int64_t frames() const { return int64_t(left.size()); }
    bool stereo() const { return !right.empty(); }
};

/** An instrument with its recordings: audio[i] belongs to desc.samples[i]. */
struct Instrument
{
    InstrumentDesc desc;
    std::vector<std::shared_ptr<const Audio>> audio;
};

/** What the knobs set. The defaults play an instrument as Beat + Bass's player does. */
struct Settings
{
    float attackSec = 0.003f;   // player.js ramps in over 3 ms
    float releaseScale = 1;     // × the instrument's release (the pad's Length and its up half)
    float fadeAfterSec = 0;     // > 0: every note starts its release this long after it began
    float tuneCents = 0;
    float velocityExponent = 1; // level = (velocity / 127)^exponent; Beat + Bass is linear
    float startSec = 0;         // cuts into the attack
    float level = 1;
};

class Sampler
{
  public:
    static constexpr int taps = 32;
    static constexpr int phases = 64;

    explicit Sampler(int polyphony = 16);

    void prepare(double sampleRate);
    /** Call between render() calls (the audio thread, or while nothing renders). Sounding notes keep
     *  their own instrument until they end; the caller keeps instruments alive (a preset bank). */
    void setInstrument(std::shared_ptr<const Instrument> instrument);
    void setSettings(const Settings &s) { settings = s; }
    const Settings &getSettings() const { return settings; }

    void noteOn(int note, int velocity127);
    void noteOff(int note);
    void allNotesOff();
    /** Silences everything within a few milliseconds. */
    void stopAll();

    /** Adds the next `frames` of sound into left and right. */
    void render(float *left, float *right, int frames);

    /** Notes still making sound (held, ringing out or fading). */
    int sounding() const;

  private:
    enum class Stage
    {
        Free,
        Attack,
        Hold,
        Release
    };

    struct Voice
    {
        Stage stage = Stage::Free;
        bool stolen = false;
        bool keyDown = false;
        int note = -1;
        uint64_t age = 0;
        std::shared_ptr<const Instrument> instrument;
        const Audio *audio = nullptr;
        bool oneShot = false, loops = false;
        int64_t loopStart = 0, loopEnd = 0;
        double pos = 0, step = 1;
        float gain = 1;
        float env = 0, attackInc = 1, releaseDec = 1;
        float releaseSec = 0.1f;
        int64_t elapsed = 0, fadeAfter = 0;
        std::array<std::array<float, taps>, phases + 1> kernel{};
    };

    void startRelease(Voice &v, float seconds);
    void buildKernel(Voice &v) const;
    float tap(const Voice &v, const std::vector<float> &x, int64_t index) const;
    void renderVoice(Voice &v, float *left, float *right, int frames);

    std::vector<Voice> voices;
    int polyphony;
    double rate = 48000;
    uint64_t counter = 0;
    Settings settings;
    std::shared_ptr<const Instrument> current;
};

} // namespace unsquare::sampler
