#pragma once
// The chain after both engines, built from Surge's own effect units (docs/specs/2026-11-26-pad-with-sounds.md
// in Breysel/unsquare). For the test plugin: a grain stage (Nimbus), a ping-pong delay and Reverb 2,
// each with its mix on a knob; the full chain with filter, Ensemble and width comes with the presets.
// Surge's effects work in blocks of 32 samples; the chain buffers to that size and reports its latency.

#include <array>
#include <memory>

class SurgeStorage;
class Effect;

namespace pad
{

class Chain
{
  public:
    static constexpr int block = 32; // Surge's BLOCK_SIZE
    enum Slot
    {
        Grain,
        Echo,
        Space,
        numSlots
    };

    Chain();
    ~Chain();

    void prepare(double sampleRate);
    void setMix(Slot s, float mix01) { mix[size_t(s)] = mix01; }
    void setTempo(double bpm) { tempo = bpm > 0 ? bpm : 120; }
    /** In place; the output lags the input by `latency()` samples. */
    void process(float *left, float *right, int frames);
    int latency() const { return block; }
    void reset();

  private:
    void runBlock();

    std::unique_ptr<SurgeStorage> storage;
    std::array<std::unique_ptr<Effect>, numSlots> fx;
    std::array<int, numSlots> mixParam{};
    std::array<float, numSlots> mix{};
    int idStart = 0, idEnd = 0;
    double tempo = 120;
    alignas(16) float inL[block]{}, inR[block]{}, outL[block]{}, outR[block]{};
    int fill = 0;
};

} // namespace pad
