#include "Chain.h"

#include "SurgeStorage.h"
#include "Effect.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace pad
{

namespace
{
constexpr int types[Chain::numSlots] = {fxt_nimbus, fxt_delay, fxt_reverb2};
}

Chain::Chain()
{
    auto cfg = SurgeStorage::SurgeStorageConfig::fromDataPath("");
    cfg.createUserDirectory = false;
    cfg.scanWavetableAndPatches = false;
    storage = std::make_unique<SurgeStorage>(cfg);

    auto &patch = storage->getPatch();
    for (int s = 0; s < numSlots; ++s)
    {
        auto &fs = patch.fx[s];
        fs.type.val.i = types[s];
        for (int i = 0; i < n_fx_params; ++i)
            fs.p[i].set_type(ct_none);
        fx[size_t(s)].reset(spawn_effect(types[s], storage.get(), &fs, patch.globaldata));
        mixParam[size_t(s)] = -1;
        if (fx[size_t(s)])
        {
            fx[size_t(s)]->init_ctrltypes();
            fx[size_t(s)]->init_default_values();
            for (int i = 0; i < n_fx_params; ++i)
                if (fs.p[i].ctrltype != ct_none && std::string(fs.p[i].get_name()) == "Mix")
                    mixParam[size_t(s)] = i;
        }
    }

    // The parameter ids the effects read from globaldata.
    int lo = 1 << 30, hi = -1;
    for (int s = 0; s < numSlots; ++s)
        for (int i = 0; i < n_fx_params; ++i)
        {
            auto id = patch.fx[s].p[i].id;
            if (id >= 0)
            {
                lo = std::min(lo, id);
                hi = std::max(hi, id);
            }
        }
    idStart = hi >= 0 ? lo : 0;
    idEnd = hi + 1;
}

Chain::~Chain() = default;

void Chain::prepare(double sampleRate)
{
    storage->setSamplerate(float(sampleRate));
    reset();
}

void Chain::reset()
{
    for (auto &e : fx)
        if (e)
        {
            e->init();
        }
    std::memset(inL, 0, sizeof(inL));
    std::memset(inR, 0, sizeof(inR));
    std::memset(outL, 0, sizeof(outL));
    std::memset(outR, 0, sizeof(outR));
    fill = 0;
}

void Chain::runBlock()
{
    auto &patch = storage->getPatch();
    storage->temposyncratio = float(tempo / 120.0);
    storage->temposyncratio_inv = 1.f / storage->temposyncratio;
    for (int s = 0; s < numSlots; ++s)
        if (mixParam[size_t(s)] >= 0)
            patch.fx[s].p[mixParam[size_t(s)]].val.f = std::clamp(mix[size_t(s)], 0.f, 1.f);
    for (int i = idStart; i < idEnd; ++i)
        patch.globaldata[i].i = patch.param_ptr[i]->val.i;

    std::memcpy(outL, inL, sizeof(outL));
    std::memcpy(outR, inR, sizeof(outR));
    for (int s = 0; s < numSlots; ++s)
        if (fx[size_t(s)] && mix[size_t(s)] > 0.0001f)
            fx[size_t(s)]->process(outL, outR);
}

void Chain::process(float *left, float *right, int frames)
{
    for (int n = 0; n < frames; ++n)
    {
        inL[fill] = left[n];
        inR[fill] = right[n];
        left[n] = outL[fill];
        right[n] = outR[fill];
        if (++fill == block)
        {
            runBlock();
            fill = 0;
        }
    }
}

} // namespace pad
