#include "sound.h"

#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace unsquare::sampler
{

InstrumentDesc readInstrument(const json::Value &e)
{
    if (!e.isObject())
        throw std::runtime_error("sound: an instrument entry must be an object");
    InstrumentDesc d;
    d.id = e.stringOr("id", "");
    d.name = e.stringOr("name", d.id);
    d.release = float(e.numberOr("release", 0.1));
    d.gainDb = float(e.numberOr("gainDb", 0));
    d.detuneCents = float(e.numberOr("detuneCents", 0));
    d.oneShot = e.boolOr("oneShot", false);
    d.mono = e.boolOr("mono", false);
    d.glideMs = float(e.numberOr("glideMs", 45));
    auto samples = e.get("samples");
    if (!samples || !samples->isArray() || samples->array.empty())
        throw std::runtime_error("sound: '" + d.id + "' has no samples");
    for (auto &s : samples->array)
    {
        auto root = s.get("root");
        auto file = s.get("file");
        if (!root || !root->isNumber() || !file || !file->isString())
            throw std::runtime_error("sound: a sample of '" + d.id + "' lacks root or file");
        SampleDesc sd;
        sd.root = int(std::lround(root->number));
        sd.file = file->string;
        sd.gainDb = float(s.numberOr("gainDb", 0));
        sd.cents = float(s.numberOr("cents", 0));
        sd.velLo = int(s.numberOr("velLo", 1));
        sd.velHi = int(s.numberOr("velHi", 127));
        sd.loopStart = int64_t(s.numberOr("loopStart", -1));
        sd.loopEnd = int64_t(s.numberOr("loopEnd", -1));
        d.samples.push_back(std::move(sd));
    }
    return d;
}

std::vector<InstrumentDesc> readInstruments(const json::Value &a)
{
    if (!a.isArray())
        throw std::runtime_error("sound: expected an array of instruments");
    std::vector<InstrumentDesc> out;
    for (auto &e : a.array)
        out.push_back(readInstrument(e));
    return out;
}

int pickSample(const InstrumentDesc &ins, int note, int velocity)
{
    int best = -1;
    bool anyLayer = false;
    for (auto &s : ins.samples)
        if (velocity >= s.velLo && velocity <= s.velHi)
            anyLayer = true;
    for (int i = 0; i < int(ins.samples.size()); ++i)
    {
        auto &s = ins.samples[size_t(i)];
        if (anyLayer && (velocity < s.velLo || velocity > s.velHi))
            continue;
        if (best < 0 || std::abs(s.root - note) < std::abs(ins.samples[size_t(best)].root - note))
            best = i;
    }
    return best;
}

} // namespace unsquare::sampler
