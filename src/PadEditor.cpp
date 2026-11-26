#include "PadEditor.h"

#if PAD_WEB
#include "PadWeb.h"
#endif

PadEditor::PadEditor(PadProcessor &p) : AudioProcessorEditor(p), pad(p)
{
    title.setText(juce::String(JucePlugin_Name) + "  ·  build " + PAD_BUILD_ID, juce::dontSendNotification);
    title.setFont(juce::FontOptions(15.f, juce::Font::bold));
    title.setColour(juce::Label::textColourId, juce::Colour(0xffd8f26a));
    addAndMakeVisible(title);

    int id = 1;
    juce::String kind;
    for (auto &pr : pad.presets())
    {
        if (pr.kind != kind.toStdString())
        {
            kind = pr.kind;
            picker.addSectionHeading(kind);
        }
        picker.addItem(juce::String(pr.name) + (pr.isSurge() ? "" : "  (sampled)"), id++);
    }
    picker.onChange = [this] {
        const int i = picker.getSelectedId() - 1;
        if (i >= 0 && i != pad.currentPreset())
            pad.selectPreset(i);
        refresh();
    };
    addAndMakeVisible(picker);

    openSynth.onClick = [this] { pad.openSynthWindow(); };
    addAndMakeVisible(openSynth);

    credit.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.6f));
    credit.setFont(juce::FontOptions(12.f));
    addAndMakeVisible(credit);

#if PAD_WEB
    auto options = juce::WebBrowserComponent::Options{}
                       .withNativeIntegrationEnabled()
                       .withResourceProvider([this](const juce::String &url) { return resource(url); });
    for (auto &r : relays)
        options = options.withOptionsFrom(r);
#if JUCE_WINDOWS
    options = options.withBackend(juce::WebBrowserComponent::Options::Backend::webview2);
#endif
    web = std::make_unique<juce::WebBrowserComponent>(options);
    addAndMakeVisible(*web);
    for (size_t i = 0; i < knobIds.size(); ++i)
        webAttachments.push_back(std::make_unique<juce::WebSliderParameterAttachment>(
            *pad.params.getParameter(knobIds[i]), relays[i], nullptr));
    web->goToURL(juce::WebBrowserComponent::getResourceProviderRoot());
#else
    for (size_t i = 0; i < knobIds.size(); ++i)
    {
        sliders[i].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        sliders[i].setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
        addAndMakeVisible(sliders[i]);
        labels[i].setText(pad.params.getParameter(knobIds[i])->getName(32), juce::dontSendNotification);
        labels[i].setJustificationType(juce::Justification::centred);
        addAndMakeVisible(labels[i]);
        attachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            pad.params, knobIds[i], sliders[i]));
    }
#endif

    setSize(640, 400);
    refresh();
    startTimerHz(4);
}

PadEditor::~PadEditor() { stopTimer(); }

void PadEditor::refresh()
{
    const int i = pad.currentPreset();
    if (i < 0 || i >= int(pad.presets().size()))
        return;
    const auto &pr = pad.presets()[size_t(i)];
    if (i != shownPreset)
    {
        picker.setSelectedId(i + 1, juce::dontSendNotification);
        shownPreset = i;
    }
    openSynth.setEnabled(pr.isSurge());
    openSynth.setButtonText(pr.isSurge() ? "Open synth" : "Sampled sound");
    credit.setText(juce::String(pr.credit) + "  ·  " + juce::String(pr.licence), juce::dontSendNotification);
}

void PadEditor::timerCallback() { refresh(); }

void PadEditor::paint(juce::Graphics &g) { g.fillAll(juce::Colour(0xff17181c)); }

void PadEditor::resized()
{
    auto r = getLocalBounds().reduced(12);
    title.setBounds(r.removeFromTop(24));
    r.removeFromTop(6);
    auto row = r.removeFromTop(30);
    openSynth.setBounds(row.removeFromRight(130));
    row.removeFromRight(8);
    picker.setBounds(row);
    r.removeFromTop(4);
    credit.setBounds(r.removeFromTop(20));
    r.removeFromTop(8);
#if PAD_WEB
    web->setBounds(r);
#else
    const int w = r.getWidth() / int(sliders.size());
    for (size_t i = 0; i < sliders.size(); ++i)
    {
        auto c = r.removeFromLeft(w).reduced(6);
        labels[i].setBounds(c.removeFromTop(20));
        sliders[i].setBounds(c.removeFromTop(120));
    }
#endif
}

#if PAD_WEB
std::optional<juce::WebBrowserComponent::Resource> PadEditor::resource(const juce::String &url)
{
    auto make = [](const char *data, int size, const char *mime) {
        juce::WebBrowserComponent::Resource res;
        res.data.resize(size_t(size));
        std::memcpy(res.data.data(), data, size_t(size));
        res.mimeType = mime;
        return res;
    };
    if (url == "/" || url == "/index.html")
        return make(PadWeb::index_html, PadWeb::index_htmlSize, "text/html");
    if (url == "/juce/index.js")
        return make(PadWeb::index_js, PadWeb::index_jsSize, "text/javascript");
    if (url == "/juce/check_native_interop.js")
        return make(PadWeb::check_native_interop_js, PadWeb::check_native_interop_jsSize, "text/javascript");
    return std::nullopt;
}
#endif
