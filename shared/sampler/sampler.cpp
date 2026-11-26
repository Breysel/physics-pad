#include "sampler.h"

#include <algorithm>
#include <cmath>

namespace unsquare::sampler
{

namespace
{
constexpr double pi = 3.14159265358979323846;

float dbToGain(float db) { return std::pow(10.f, db / 20.f); }

/** Modified Bessel function of the first kind, order 0 (for the Kaiser window). */
double besselI0(double x)
{
    double sum = 1, term = 1, q = x * x / 4;
    for (int k = 1; k < 50; ++k)
    {
        term *= q / (double(k) * double(k));
        sum += term;
        if (term < 1e-12 * sum)
            break;
    }
    return sum;
}

constexpr double kaiserBeta = 7.0;
constexpr float stolenFadeSec = 0.003f;
} // namespace

Sampler::Sampler(int poly) : voices(size_t(std::max(1, poly) * 2)), polyphony(std::max(1, poly)) {}

void Sampler::prepare(double sampleRate)
{
    rate = sampleRate > 0 ? sampleRate : 48000;
    for (auto &v : voices)
    {
        v.stage = Stage::Free;
        v.instrument.reset();
    }
}

void Sampler::setInstrument(std::shared_ptr<const Instrument> instrument) { current = std::move(instrument); }

/** The Kaiser window at every tap and phase; it doesn't depend on the pitch, so it is computed once. */
static const std::array<std::array<double, Sampler::taps>, Sampler::phases + 1> &kaiserTable()
{
    static const auto table = [] {
        std::array<std::array<double, Sampler::taps>, Sampler::phases + 1> t{};
        const double half = Sampler::taps / 2;
        const double i0beta = besselI0(kaiserBeta);
        for (int p = 0; p <= Sampler::phases; ++p)
            for (int j = 0; j < Sampler::taps; ++j)
            {
                const double x = double(j - (Sampler::taps / 2 - 1)) - double(p) / Sampler::phases;
                const double w = x / half;
                t[size_t(p)][size_t(j)] =
                    std::abs(w) >= 1 ? 0.0 : besselI0(kaiserBeta * std::sqrt(1 - w * w)) / i0beta;
            }
        return t;
    }();
    return table;
}

void Sampler::buildKernel(Voice &v) const
{
    // Cutoff relative to the recording's Nyquist: pitched up by `step`, the output's Nyquist sits at
    // 1/step of it, so the kernel narrows with the pitch. A little margin keeps the transition band
    // under Nyquist.
    const double fc = 0.85 * std::min(1.0, 1.0 / v.step);
    const auto &window = kaiserTable();
    for (int p = 0; p <= phases; ++p)
    {
        const double frac = double(p) / phases;
        double sum = 0;
        for (int j = 0; j < taps; ++j)
        {
            const double x = double(j - (taps / 2 - 1)) - frac; // distance from the read point
            const double arg = fc * x;
            const double sinc = std::abs(arg) < 1e-9 ? 1.0 : std::sin(pi * arg) / (pi * arg);
            const double h = fc * sinc * window[size_t(p)][size_t(j)];
            v.kernel[size_t(p)][size_t(j)] = float(h);
            sum += h;
        }
        if (sum != 0)
            for (int j = 0; j < taps; ++j)
                v.kernel[size_t(p)][size_t(j)] = float(v.kernel[size_t(p)][size_t(j)] / sum);
    }
}

void Sampler::noteOn(int note, int velocity)
{
    if (!current || current->desc.samples.empty())
        return;
    velocity = std::clamp(velocity, 1, 127);
    const auto &d = current->desc;
    const int si = pickSample(d, note, velocity);
    if (si < 0 || size_t(si) >= current->audio.size() || !current->audio[size_t(si)])
        return;
    const auto &sd = d.samples[size_t(si)];
    const Audio *audio = current->audio[size_t(si)].get();
    if (audio->frames() == 0)
        return;

    // Over the voice limit: the oldest note gives way, released ones first, with a quick fade.
    int live = 0;
    for (auto &v : voices)
        if (v.stage != Stage::Free && !v.stolen)
            ++live;
    if (live >= polyphony)
    {
        Voice *oldest = nullptr;
        for (auto &v : voices)
            if (v.stage != Stage::Free && !v.stolen)
            {
                const bool rel = v.stage == Stage::Release;
                if (!oldest || (rel && oldest->stage != Stage::Release) ||
                    (rel == (oldest->stage == Stage::Release) && v.age < oldest->age))
                    oldest = &v;
            }
        if (oldest)
        {
            oldest->stolen = true;
            startRelease(*oldest, stolenFadeSec);
        }
    }

    Voice *slot = nullptr;
    for (auto &v : voices)
        if (v.stage == Stage::Free)
        {
            slot = &v;
            break;
        }
    if (!slot) // every slot is fading: take the quietest
    {
        slot = &voices[0];
        for (auto &v : voices)
            if (v.env < slot->env)
                slot = &v;
    }

    Voice &v = *slot;
    v.instrument = current;
    v.audio = audio;
    v.note = note;
    v.age = ++counter;
    v.stolen = false;
    v.keyDown = true;
    v.oneShot = d.oneShot;
    v.loops = !d.oneShot && sd.loops() && sd.loopEnd <= audio->frames();
    v.loopStart = sd.loopStart;
    v.loopEnd = sd.loopEnd;
    const double cents = settings.tuneCents - d.detuneCents - sd.cents;
    v.step = std::pow(2.0, (note - sd.root) / 12.0 + cents / 1200.0) * audio->sampleRate / rate;
    v.pos = std::max(0.0, double(settings.startSec) * audio->sampleRate);
    v.gain = dbToGain(d.gainDb + sd.gainDb) * std::pow(float(velocity) / 127.f, settings.velocityExponent) *
             settings.level;
    v.env = 0;
    const float attackFrames = std::max(1.f, settings.attackSec * float(rate));
    v.attackInc = 1.f / attackFrames;
    v.releaseSec = std::max(0.001f, d.release * settings.releaseScale);
    v.elapsed = 0;
    v.fadeAfter = settings.fadeAfterSec > 0 ? int64_t(settings.fadeAfterSec * rate) : 0;
    v.stage = Stage::Attack;
    buildKernel(v);
}

void Sampler::startRelease(Voice &v, float seconds)
{
    if (v.stage == Stage::Free)
        return;
    const float frames = std::max(1.f, seconds * float(rate));
    const float dec = std::max(v.env, 1e-6f) / frames;
    if (v.stage != Stage::Release || dec > v.releaseDec)
        v.releaseDec = dec;
    v.stage = Stage::Release;
}

void Sampler::noteOff(int note)
{
    for (auto &v : voices)
        if (v.stage != Stage::Free && v.note == note && v.keyDown)
        {
            v.keyDown = false;
            if (!v.oneShot)
                startRelease(v, v.releaseSec);
        }
}

void Sampler::allNotesOff()
{
    for (auto &v : voices)
        if (v.stage != Stage::Free && v.keyDown)
        {
            v.keyDown = false;
            if (!v.oneShot)
                startRelease(v, v.releaseSec);
        }
}

void Sampler::stopAll()
{
    for (auto &v : voices)
        if (v.stage != Stage::Free)
        {
            v.keyDown = false;
            startRelease(v, stolenFadeSec);
        }
}

int Sampler::sounding() const
{
    int n = 0;
    for (auto &v : voices)
        if (v.stage != Stage::Free)
            ++n;
    return n;
}

float Sampler::tap(const Voice &v, const std::vector<float> &x, int64_t i) const
{
    if (v.loops && i >= v.loopEnd)
        i = v.loopStart + (i - v.loopStart) % (v.loopEnd - v.loopStart);
    if (i < 0 || i >= int64_t(x.size()))
        return 0.f;
    return x[size_t(i)];
}

void Sampler::renderVoice(Voice &v, float *left, float *right, int frames)
{
    const auto &L = v.audio->left;
    const auto &R = v.audio->stereo() ? v.audio->right : v.audio->left;
    const int64_t end = v.audio->frames() + taps / 2; // the interpolator's tail rings past the last frame
    for (int n = 0; n < frames; ++n)
    {
        if (v.fadeAfter > 0 && v.elapsed >= v.fadeAfter && v.stage != Stage::Release)
            startRelease(v, v.releaseSec);

        switch (v.stage)
        {
        case Stage::Attack:
            v.env += v.attackInc;
            if (v.env >= 1.f)
            {
                v.env = 1.f;
                v.stage = Stage::Hold;
            }
            break;
        case Stage::Hold:
            break;
        case Stage::Release:
            v.env -= v.releaseDec;
            break;
        case Stage::Free:
            return;
        }
        if (v.env <= 0.f && v.stage == Stage::Release)
        {
            v.stage = Stage::Free;
            v.instrument.reset();
            return;
        }

        const double fl = std::floor(v.pos);
        const int64_t base = int64_t(fl) - (taps / 2 - 1);
        const double fp = (v.pos - fl) * phases;
        const int p0 = std::min(phases - 1, int(fp));
        const float t = float(fp - p0);
        const auto &k0 = v.kernel[size_t(p0)];
        const auto &k1 = v.kernel[size_t(p0 + 1)];
        float sl = 0, sr = 0;
        const bool fast = !v.loops && base >= 0 && base + taps <= int64_t(L.size());
        for (int j = 0; j < taps; ++j)
        {
            const float c = k0[size_t(j)] + t * (k1[size_t(j)] - k0[size_t(j)]);
            if (fast)
            {
                sl += c * L[size_t(base + j)];
                sr += c * R[size_t(base + j)];
            }
            else
            {
                sl += c * tap(v, L, base + j);
                sr += c * tap(v, R, base + j);
            }
        }
        const float g = v.gain * v.env;
        left[n] += sl * g;
        right[n] += sr * g;

        v.pos += v.step;
        if (v.loops && v.pos >= double(v.loopEnd))
            v.pos -= double(v.loopEnd - v.loopStart);
        ++v.elapsed;
        if (!v.loops && v.pos >= double(end))
        {
            v.stage = Stage::Free;
            v.instrument.reset();
            return;
        }
    }
}

void Sampler::render(float *left, float *right, int frames)
{
    for (auto &v : voices)
        if (v.stage != Stage::Free)
            renderVoice(v, left, right, frames);
}

} // namespace unsquare::sampler
