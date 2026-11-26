#pragma once
// The sound format both products use: Beat + Bass's sounds.json instrument entries, grown by optional
// fields only (docs/specs/2026-11-26-pad-with-sounds.md). An entry Beat + Bass writes today reads the
// same, because every new field defaults to what its player does.
//
//   {"id", "name", "release" (s, default 0.1), "gainDb", "detuneCents",     <- Beat + Bass today
//    "oneShot" (ignore note-off, play to the end),                          <- new, optional
//    "mono", "glideMs" (one voice gliding, as Beat + Bass's bass; read, built with its plugin),
//    "samples": [{"root", "file",                                            <- Beat + Bass today
//                 "gainDb", "cents" (added to the instrument's),             <- new, optional
//                 "velLo", "velHi" (the velocity layer, 1..127),
//                 "loopStart", "loopEnd" (frames; held sounds loop while the key is down)}]}

#include "json.h"

#include <cstdint>
#include <string>
#include <vector>

namespace unsquare::sampler
{

struct SampleDesc
{
    int root = 60;
    std::string file;
    float gainDb = 0;  // added to the instrument's gainDb
    float cents = 0;   // how sharp this recording is, added to the instrument's detuneCents
    int velLo = 1, velHi = 127;
    int64_t loopStart = -1, loopEnd = -1; // frames; -1: no loop

    bool loops() const { return loopStart >= 0 && loopEnd > loopStart; }
};

struct InstrumentDesc
{
    std::string id, name;
    float release = 0.1f; // seconds, as Beat + Bass's player (ins.release ?? 0.1)
    float gainDb = 0;
    float detuneCents = 0; // how sharp the recordings are; the player tunes them back
    bool oneShot = false;
    bool mono = false; // read now; built when Beat + Bass's plugin starts
    float glideMs = 45;
    std::vector<SampleDesc> samples;
};

/** One instrument entry. Throws std::runtime_error when it has no samples or a sample lacks root or file. */
InstrumentDesc readInstrument(const json::Value &entry);
/** An array of entries (Beat + Bass's "basses"). */
std::vector<InstrumentDesc> readInstruments(const json::Value &array);

/** Which recording plays a note, as Beat + Bass's player picks it: among the samples whose velocity
 *  layer holds the velocity, the nearest root; a tie keeps the one listed first. If no layer holds
 *  the velocity, every sample is a candidate. Returns -1 only for an instrument with no samples. */
int pickSample(const InstrumentDesc &ins, int note, int velocity127);

} // namespace unsquare::sampler
