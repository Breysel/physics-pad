#include "Bank.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace pad
{

std::shared_ptr<Bank> Bank::forFolder(const juce::File &soundsDir)
{
    static std::mutex m;
    static std::map<std::string, std::weak_ptr<Bank>> banks;
    std::lock_guard<std::mutex> g(m);
    auto key = soundsDir.getFullPathName().toStdString();
    if (auto b = banks[key].lock())
        return b;
    auto b = std::shared_ptr<Bank>(new Bank(soundsDir));
    banks[key] = b;
    return b;
}

Bank::Bank(const juce::File &soundsDir) : dir(soundsDir)
{
    try
    {
        auto text = soundsDir.getChildFile("presets.json").loadFileAsString().toStdString();
        if (text.empty())
        {
            error = "no presets.json in " + soundsDir.getFullPathName().toStdString();
            return;
        }
        auto doc = unsquare::json::parse(text);
        auto arr = doc.get("presets");
        if (!arr || !arr->isArray())
        {
            error = "presets.json has no presets";
            return;
        }
        for (auto &e : arr->array)
        {
            Preset p;
            p.id = e.stringOr("id", "");
            p.name = e.stringOr("name", p.id);
            p.kind = e.stringOr("kind", "");
            p.engine = e.stringOr("engine", "");
            p.patch = e.stringOr("patch", "");
            p.sound = e.stringOr("sound", "");
            p.credit = e.stringOr("credit", "");
            p.licence = e.stringOr("licence", "");
            p.transpose = int(e.numberOr("transpose", 0));
            list.push_back(std::move(p));
        }
    }
    catch (const std::exception &e)
    {
        error = e.what();
    }
}

int Bank::indexOf(const std::string &id) const
{
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].id == id)
            return int(i);
    return -1;
}

std::shared_ptr<const unsquare::sampler::Instrument> Bank::loaded(const Preset &p) const
{
    std::unique_lock<std::mutex> g(lock, std::try_to_lock);
    if (!g.owns_lock())
        return nullptr;
    auto it = cache.find(p.sound);
    return it == cache.end() ? nullptr : it->second;
}

std::shared_ptr<const unsquare::sampler::Instrument> Bank::instrument(const Preset &p)
{
    {
        std::lock_guard<std::mutex> g(lock);
        auto it = cache.find(p.sound);
        if (it != cache.end())
            return it->second;
    }
    auto folder = dir.getChildFile(p.sound);
    auto ins = std::make_shared<unsquare::sampler::Instrument>();
    ins->desc = unsquare::sampler::readInstrument(
        unsquare::json::parse(folder.getChildFile("sound.json").loadFileAsString().toStdString()));
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    for (auto &s : ins->desc.samples)
    {
        auto audio = std::make_shared<unsquare::sampler::Audio>();
        std::unique_ptr<juce::AudioFormatReader> reader(
            formats.createReaderFor(folder.getChildFile(juce::String(s.file))));
        if (reader)
        {
            const auto n = int(reader->lengthInSamples);
            juce::AudioBuffer<float> buf(int(reader->numChannels), n);
            reader->read(&buf, 0, n, 0, true, true);
            audio->sampleRate = reader->sampleRate;
            audio->left.assign(buf.getReadPointer(0), buf.getReadPointer(0) + n);
            if (reader->numChannels > 1)
                audio->right.assign(buf.getReadPointer(1), buf.getReadPointer(1) + n);
        }
        ins->audio.push_back(audio);
    }
    std::lock_guard<std::mutex> g(lock);
    cache[p.sound] = ins;
    return ins;
}

} // namespace pad
