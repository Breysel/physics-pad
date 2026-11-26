#pragma once
// The pad's presets and the sounds behind them, read from the sounds folder inside the plugin
// (sounds/presets.json, built by pad/sounds/ship.py in Breysel/unsquare). One bank per process:
// every pad instance shares the decoded samples.

#include "sampler.h"

#include <juce_core/juce_core.h>

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace pad
{

struct Preset
{
    std::string id, name, kind, engine, patch, sound, credit, licence;
    int transpose = 0;
    bool isSurge() const { return engine == "surge"; }
};

class Bank
{
  public:
    /** The bank for this sounds folder, loaded once per process. */
    static std::shared_ptr<Bank> forFolder(const juce::File &soundsDir);

    const std::vector<Preset> &presets() const { return list; }
    int indexOf(const std::string &id) const;
    juce::File surgeData() const { return dir.getChildFile("surge"); }
    juce::File patchFile(const Preset &p) const { return surgeData().getChildFile(p.patch); }
    juce::File folder() const { return dir; }

    /** The decoded instrument of a sampled preset; loads it the first time (not on the audio thread). */
    std::shared_ptr<const unsquare::sampler::Instrument> instrument(const Preset &p);
    /** Already loaded, or nullptr: safe on the audio thread. */
    std::shared_ptr<const unsquare::sampler::Instrument> loaded(const Preset &p) const;

    std::string error; // why the presets could not be read, if they couldn't

  private:
    explicit Bank(const juce::File &soundsDir);
    juce::File dir;
    std::vector<Preset> list;
    mutable std::mutex lock;
    std::map<std::string, std::shared_ptr<const unsquare::sampler::Instrument>> cache;
};

} // namespace pad
