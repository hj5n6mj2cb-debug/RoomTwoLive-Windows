#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "BinaryData.h"
using APVTS = juce::AudioProcessorValueTreeState;
using Col = juce::Colour;
namespace {
struct Spec { const char* id; const char* name; float lo, hi, def; };
const Spec knobSpecs[] = {
  {"decay","DECAY s",0.6f,3,1.2f}, {"size","SIZE",0.6f,1.4f,1}, {"predelay","PRE ms",0,200,0},
  {"spread","SPREAD m",0.1f,4,1.8f}, {"height","HEIGHT m",1,5,2.5f}, {"source","SOURCE m",-4,4,0},
  {"drive","P.A. DRIVE",0,100,20}, {"lowcut","LOW CUT",20,600,60}, {"highcut","HIGH CUT",2000,20000,14000},
  {"eqlow","EQ LOW",-12,12,0}, {"eqmid","EQ MID",-12,12,0}, {"eqhigh","EQ HIGH",-12,12,0},
  {"smash","SMASH",0,100,0}, {"mix","MIX %",0,100,100}, {"output","OUTPUT",-24,12,0} };
const char* micName[] = {"CLOSE", "ROOM", "FAR"};
const Spec levels[] = {{"lvl0","",-60,6,-3}, {"lvl1","",-60,6,0}, {"lvl2","",-60,6,-6}};
const Spec dists[] = {{"dist0","",1,3,1.5f}, {"dist1","",2,9,5}, {"dist2","",7,15,11}};

APVTS::ParameterLayout layout() {
    APVTS::ParameterLayout l;
    auto add = [&l](const Spec& s) { l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{s.id, 1},
        s.id, juce::NormalisableRange<float>(s.lo, s.hi, 0.01f), s.def)); };
    for (auto& s : knobSpecs) add(s);
    for (int i = 0; i < 3; ++i) {
        add(levels[i]); add(dists[i]);
        for (auto* k : {"mute", "solo"})
            l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{k + juce::String(i), 1}, k + juce::String(i), false));
    }
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"voicing", 1}, "Voicing", juce::StringArray{"Drums", "Vocals", "P.A. Re-Mic"}, 0));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"mic", 1}, "Mic Type", juce::StringArray{"Tube", "Ribbon", "Dynamic"}, 0));
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"bypass", 1}, "Bypass", false));
    return l;
}

juce::AudioBuffer<float> makeIR(double fs, float rt, float size, float dist, float spread, float height, float srcX, int voice) {
    const float W = 11.6f * size, L = 18.3f * size, H = 8.5f * size;
    const float early = voice == 0 ? 1.3f : voice == 1 ? 0.6f : 1.0f;
    const float lowT = voice == 0 ? 0.85f : voice == 1 ? 0.9f : 1.15f, highT = voice == 1 ? 0.55f : 0.65f;
    const int len = int(fs * (rt * 1.15f + 0.1f));
    juce::AudioBuffer<float> ir(2, len);
    ir.clear();
    const float sx = juce::jlimit(0.5f, W - 0.5f, W * 0.5f + srcX);
    const float sy = voice == 2 ? 0.5f : 3.0f * size, sz = voice == 0 ? 1.0f : voice == 1 ? 1.5f : 3.5f * size;
    const float my = juce::jmin(sy + dist, L - 0.5f), mz = juce::jmin(height, H - 0.5f);
    const float direct = std::sqrt(juce::square(sx - W * 0.5f) + juce::square(my - sy) + juce::square(mz - sz));
    auto image = [](int n, float s, float room) { return (n & 1) ? (n + 1) * room - s : n * room + s; };
    for (int ch = 0; ch < 2; ++ch) {
        auto* d = ir.getWritePointer(ch);
        const float mx = juce::jlimit(0.2f, W - 0.2f, W * 0.5f + (ch == 0 ? -0.5f : 0.5f) * spread);
        juce::Random jitter(1931), noise(2024 + ch);
        for (int i = -6; i <= 6; ++i) for (int j = -6; j <= 6; ++j) for (int k = -6; k <= 6; ++k) {
            const float shift = (jitter.nextFloat() - 0.5f) * 0.0008f;
            const int order = std::abs(i) + std::abs(j) + std::abs(k);
            if (order == 0 || order > 6) continue;
            const float r = std::sqrt(juce::square(image(i, sx, W) - mx) + juce::square(image(j, sy, L) - my)
                                      + juce::square(image(k, sz, H) - mz));
            const float pos = float(fs) * juce::jmax(0.0f, (r - direct) / 343.0f + shift);
            const int p = int(pos);
            if (p + 1 >= len) continue;
            const float g = std::pow(0.8f, float(order)) * direct / r * early;
            d[p] += g * (1.0f - (pos - p));
            d[p + 1] += g * (pos - p);
        }
        if (voice == 2) d[0] += 1.0f;
        const float level = dist / (0.057f * std::sqrt(W * L * H / rt)) * std::sqrt(3.0f * 13.8f / float(fs * rt));
        const float kLo = 1.0f - std::exp(-1570.8f / float(fs)), kHi = 1.0f - std::exp(-25132.7f / float(fs));
        float lo = 0, mid = 0;
        for (int n = 0; n < len; ++n) {
            const float t = float(n / fs), w = noise.nextFloat() * 2.0f - 1.0f;
            lo += kLo * (w - lo);
            mid += kHi * (w - mid);
            auto env = [t](float T) { return std::exp(-6.91f * t / T); };
            d[n] += level * juce::jlimit(0.0f, 1.0f, (t - 0.015f) / 0.06f)
                    * (lo * env(rt * lowT) + (mid - lo) * env(rt) + (w - mid) * env(rt * highT));
        }
    }
    double energy = 0;
    for (int ch = 0; ch < 2; ++ch) for (int n = 0; n < len; ++n) energy += juce::square(double(ir.getSample(ch, n)));
    ir.applyGain(float(0.18 / std::sqrt(energy + 1.0e-9)));
    return ir;
}
}

class Desk : public juce::AudioProcessor, private juce::Timer {
public:
    Desk() : AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo())
                                             .withOutput("Out", juce::AudioChannelSet::stereo())),
             state(*this, nullptr, "STATE", layout()) { startTimerHz(5); }
    ~Desk() override { stopTimer(); }
    float get(const juce::String& id) const { return state.getRawParameterValue(id)->load(); }

    void prepareToPlay(double sr, int block) override {
        const juce::dsp::ProcessSpec s{sr, juce::uint32(block), 2};
        { const juce::ScopedLock lock(irLock); rate = sr; for (auto& k : last) k.clear(); }
        rebuild();
        for (auto& c : conv) c.prepare(s);
        fs = sr; updateFilters();
        for (auto* f : {&spk, &low, &mid, &high, &colourLo, &colourHi, &lowCut, &highCut}) f->prepare(s);
        delay.prepare(s); comp.prepare(s); gain.prepare(s); mixer.prepare(s);
        in.setSize(2, block); tmp.setSize(2, block); sum.setSize(2, block);
    }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        return b.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
            && b.getMainInputChannelSet().size() >= 1 && b.getMainInputChannelSet().size() <= 2;
    }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        const int n = buffer.getNumSamples();
        if (getTotalNumInputChannels() == 1) buffer.copyFrom(1, 0, buffer, 0, 0, n);
        if (get("bypass") > 0.5f) return;
        juce::dsp::AudioBlock<float> block(buffer);
        juce::dsp::ProcessContextReplacing<float> ctx(block);
        mixer.setWetMixProportion(get("mix") / 100.0f);
        mixer.pushDrySamples(block);
        updateFilters();
        if (int(get("voicing")) == 2) {
            spk.process(ctx);
            const float k = 1.0f + get("drive") * 0.08f;
            for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < n; ++i)
                buffer.setSample(ch, i, std::tanh(k * buffer.getSample(ch, i)) / k);
        }
        for (int ch = 0; ch < 2; ++ch) in.copyFrom(ch, 0, buffer, ch, 0, n);
        sum.clear();
        const bool anySolo = get("solo0") > 0.5f || get("solo1") > 0.5f || get("solo2") > 0.5f;
        for (int m = 0; m < 3; ++m) {
            const juce::String i(m);
            for (int ch = 0; ch < 2; ++ch) tmp.copyFrom(ch, 0, in, ch, 0, n);
            auto part = juce::dsp::AudioBlock<float>(tmp).getSubBlock(0, size_t(n));
            conv[m].process(juce::dsp::ProcessContextReplacing<float>(part));
            const bool on = get("mute" + i) < 0.5f && (!anySolo || get("solo" + i) > 0.5f);
            const float g = on ? juce::Decibels::decibelsToGain(get("lvl" + i), -59.9f) : 0.0f;
            for (int ch = 0; ch < 2; ++ch) sum.addFromWithRamp(ch, 0, tmp.getReadPointer(ch), n, old[m], g);
            old[m] = g;
        }
        for (int ch = 0; ch < 2; ++ch) buffer.copyFrom(ch, 0, sum, ch, 0, n);
        delay.setDelay(get("predelay") * 0.001f * float(fs));
        delay.process(ctx);
        for (auto* f : {&lowCut, &highCut, &low, &mid, &high, &colourLo, &colourHi}) f->process(ctx);
        const float smash = get("smash");
        comp.setAttack(3); comp.setRelease(120);
        comp.setThreshold(-6.0f - smash * 0.34f); comp.setRatio(1.0f + smash * 0.09f);
        comp.process(ctx);
        block.multiplyBy(juce::Decibels::decibelsToGain(smash * 0.15f));
        mixer.mixWetSamples(block);
        gain.setGainDecibels(get("output"));
        gain.process(ctx);
    }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Room Two Live"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& m) override { if (auto x = state.copyState().createXml()) copyXmlToBinary(*x, m); }
    void setStateInformation(const void* d, int n) override { if (auto x = getXmlFromBinary(d, n)) state.replaceState(juce::ValueTree::fromXml(*x)); }
    APVTS state;
    juce::AudioProcessorParameter* getBypassParameter() const override { return state.getParameter("bypass"); }
    int slot = 0;
    void compare(int to) { // A/B
        if (to == slot) return;
        ab[slot] = state.copyState();
        if (ab[to].isValid()) state.replaceState(ab[to].createCopy());
        slot = to;
    }
    juce::ValueTree ab[2];
private:
    using Filter = juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>>;
    void updateFilters() {
        using C = juce::dsp::IIR::ArrayCoefficients<float>;
        const int mic = int(get("mic"));
        auto db = [](float v) { return juce::Decibels::decibelsToGain(v); };
        *spk.state = C::makeBandPass(fs, 1200.0f, 0.3f);
        *lowCut.state = C::makeHighPass(fs, get("lowcut"));
        *highCut.state = C::makeLowPass(fs, juce::jmin(get("highcut"), float(fs) * 0.45f));
        *low.state = C::makeLowShelf(fs, 110.0f, 0.7f, db(get("eqlow")));
        *mid.state = C::makePeakFilter(fs, 1000.0f, 0.8f, db(get("eqmid")));
        *high.state = C::makeHighShelf(fs, 7000.0f, 0.7f, db(get("eqhigh")));
        *colourLo.state = C::makeLowShelf(fs, 180.0f, 0.7f, db(mic == 0 ? 1.0f : mic == 1 ? 2.5f : -4.0f));
        *colourHi.state = mic == 2 ? C::makePeakFilter(fs, 4000.0f, 0.8f, db(4.0f))
                                   : C::makeHighShelf(fs, 6000.0f, 0.7f, db(mic == 0 ? 2.0f : -5.0f));
    }
    void timerCallback() override { rebuild(); }
    void rebuild() {
        const juce::ScopedLock lock(irLock);
        if (rate <= 0) return;
        for (int m = 0; m < 3; ++m) {
            std::vector<float> v;
            for (auto* id : {"decay", "size", "spread", "height", "source", "voicing"}) v.push_back(get(id));
            v.push_back(get("dist" + juce::String(m)));
            if (v == last[m]) continue;
            last[m] = v;
            conv[m].loadImpulseResponse(makeIR(rate, v[0], v[1], v[6], v[2], v[3] + (m == 2 ? 1.5f : 0.0f), v[4], int(v[5])), rate,
                juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
        }
    }
    juce::CriticalSection irLock;
    double rate = 0, fs = 44100;
    std::vector<float> last[3];
    float old[3] = {0, 0, 0};
    juce::AudioBuffer<float> in, tmp, sum;
    juce::dsp::Convolution conv[3];
    Filter spk, low, mid, high, colourLo, colourHi, lowCut, highCut;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> delay{96000};
    juce::dsp::Compressor<float> comp;
    juce::dsp::Gain<float> gain;
    juce::dsp::DryWetMixer<float> mixer;
};


namespace pal { const Col bg{0xff252622}, panel{0xff34332d}, ivory{0xffe5dcc8}, oak{0xff98704e}, brass{0xffae9566}, terra{0xff985747}, dim{0xffaaa493}; }
struct Look : juce::LookAndFeel_V4 {
    Look() {
        setColour(juce::Slider::textBoxTextColourId, pal::ivory);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::trackColourId, pal::brass);
        setColour(juce::Slider::backgroundColourId, Col(0xff171714));
        setColour(juce::Slider::thumbColourId, pal::ivory);
        setColour(juce::TextButton::buttonColourId, Col(0xff45443c));
        setColour(juce::TextButton::buttonOnColourId, pal::terra);
        setColour(juce::TextButton::textColourOffId, pal::ivory);
        setColour(juce::ComboBox::backgroundColourId, Col(0xff45443c));
        setColour(juce::ComboBox::textColourId, pal::ivory);
    }
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override {
        const auto c = juce::Rectangle<int>(x, y, w, h).toFloat().getCentre();
        const float r = juce::jmin(w, h) * 0.40f, a = a0 + pos * (a1 - a0);
        for (int i = 0; i <= 10; ++i) {
            const float t = a0 + (a1 - a0) * i / 10.0f;
            g.setColour(pal::dim); g.fillEllipse(c.x + std::sin(t) * (r + 6) - 1, c.y - std::cos(t) * (r + 6) - 1, 2, 2);
        }
        g.setColour(Col(0x70000000)); g.fillEllipse(c.x - r, c.y - r + 4, 2 * r, 2 * r);
        g.setGradientFill({Col(0xffd2bb8a), c.x - r, c.y - r, Col(0xff665536), c.x + r, c.y + r, false});
        g.fillEllipse(c.x - r, c.y - r, 2 * r, 2 * r);
        g.setGradientFill({Col(0xfff6efdd), c.x - r * 0.5f, c.y - r * 0.7f, Col(0xffc6bb9f), c.x + r * 0.5f, c.y + r, false});
        g.fillEllipse(c.x - r + 3, c.y - r + 3, 2 * r - 6, 2 * r - 6);
        g.setColour(pal::bg);
        g.drawLine(c.x + std::sin(a) * r * 0.3f, c.y - std::cos(a) * r * 0.3f, c.x + std::sin(a) * (r - 4), c.y - std::cos(a) * (r - 4), 3);
    }
};

class Editor : public juce::AudioProcessorEditor, private juce::Timer {
    using Pt = juce::Point<float>;
public:
    explicit Editor(Desk& d) : AudioProcessorEditor(d), p(d) {
        setLookAndFeel(&look);
        static const int order[] = {0,1,2,3,4,5, 7,8,9,10,11, 12,6,13,14};
        static const char* unit[] = {" s"," x"," ms"," m"," m"," m"," %"," Hz"," Hz"," dB"," dB"," dB"," %"," %"," dB"};
        for (int i = 0; i < 15; ++i) {
            const int k = order[i];
            auto& sl = make(knobSpecs[k].id, juce::Slider::RotaryHorizontalVerticalDrag, unit[k], (k == 1 || k == 0 || k == 3 || k == 4 || k == 5) ? 2 : 0);
            const auto c = cell(i);
            sl.setBounds(c.getX(), c.getY() + 14, c.getWidth(), 90);
        }
        for (int i = 0; i < 3; ++i) {
            make(levels[i].id, juce::Slider::LinearVertical, " dB", 1).setBounds(22 + i * 100, 592, 80, 138);
            make(dists[i].id, juce::Slider::LinearHorizontal, " m", 1).setBounds(18 + i * 100, 756, 88, 36);
            button(mutes[i], "M", {30 + i * 100, 732, 30, 22});
            button(solos[i], "S", {64 + i * 100, 732, 30, 22});
            mutes[i].setClickingTogglesState(true); solos[i].setClickingTogglesState(true);
            bl.add(new APVTS::ButtonAttachment(p.state, "mute" + juce::String(i), mutes[i]));
            bl.add(new APVTS::ButtonAttachment(p.state, "solo" + juce::String(i), solos[i]));
        }
        const char* names[] = {"DRUMS", "VOCALS", "P.A. RE-MIC"};
        for (int i = 0; i < 3; ++i) { button(voice[i], names[i], {420 + i * 112, 14, 108, 28}); voice[i].onClick = [this, i] { set("voicing", float(i)); }; }
        mic.addItemList({"Tube mics", "Ribbon mics", "Dynamic mics"}, 1);
        mic.setBounds(780, 14, 140, 28); addAndMakeVisible(mic);
        micLink = std::make_unique<APVTS::ComboBoxAttachment>(p.state, "mic", mic);
        for (int i = 0; i < 2; ++i) { button(ab[i], i ? "B" : "A", {960 + i * 40, 14, 36, 28}); ab[i].onClick = [this, i] { p.compare(i); }; }
        button(bypass, "BYPASS", {1090, 14, 92, 28}); bypass.setClickingTogglesState(true);
        bl.add(new APVTS::ButtonAttachment(p.state, "bypass", bypass));
        setSize(1200, 800);
        drawRoom();
        startTimerHz(24);
    }
    ~Editor() override { setLookAndFeel(nullptr); }

    void paint(juce::Graphics& g) override {
        g.fillAll(pal::panel);
        g.drawImage(room, juce::Rectangle<float>(0, 0, 1200, 800));
        g.saveState(); g.reduceClipRegion(0, 56, 1200, 480);
        const int v = int(p.get("voicing"));
        const float sx = p.get("source"), sy = sourceY();
        const auto layer = v == 0 ? pic(BinaryData::drums_png, BinaryData::drums_pngSize)
                         : v == 1 ? pic(BinaryData::singer_png, BinaryData::singer_pngSize)
                                  : pic(BinaryData::pa_png, BinaryData::pa_pngSize);
        g.drawImage(layer, juce::Rectangle<float>(816.0f * sx / (17.0f - sy), 56, 1200, 480));
        const auto head = pic(BinaryData::mic_png, BinaryData::mic_pngSize), feet = pic(BinaryData::tri_png, BinaryData::tri_pngSize);
        for (int m = 0; m < 3; ++m) for (int side : {-1, 1}) {
            const float x = micX(m, side), y = micY(m), ppm = 816.0f / (17.0f - y);
            const Pt top = at(x, y, micZ(m)), base = at(x, y, 0);
            shadow(g, x, y, 0.4f);
            const float ft = ppm / 240.0f * 1.15f, mk = ppm / 400.0f * 1.3f;
            g.drawImageTransformed(feet, juce::AffineTransform::translation(-120, -175).scaled(ft).translated(base.x, base.y));
            g.setColour(Col(0xff121212)); g.drawLine({base.translated(0, -0.25f * ppm), top.translated(0, 0.2f * ppm)}, juce::jmax(2.0f, ppm * 0.03f));
            g.drawImageTransformed(head, juce::AffineTransform::translation(-100, -50).scaled(mk).translated(top.x, top.y));
            g.setColour(tag(m)); g.fillEllipse(top.x - 4, top.y + 0.16f * ppm, 8, 8);
            if (m == selected) { g.setColour(pal::brass); g.drawRoundedRectangle(juce::Rectangle<float>(0.22f * ppm, 0.46f * ppm).withCentre(top.translated(0, 0.07f * ppm)), 6, 1.5f); }
        }
        g.restoreState();
    }
    void mouseDown(const juce::MouseEvent& e) override {
        drag = -1; float best = 22;
        for (int m = 0; m < 3; ++m) for (int side : {-1, 1}) {
            const float d = e.position.getDistanceFrom(at(micX(m, side), micY(m), micZ(m)));
            if (d < best) { best = d; drag = m; selected = m; sign = side; }
        }
        if (drag < 0 && e.position.getDistanceFrom(at(p.get("source"), sourceY(), int(p.get("voicing")) == 2 ? 2.7f : 0.8f)) < 70) drag = 3;
        start = e.position;
        if (drag >= 0) { d0 = p.get(drag == 3 ? "source" : dists[drag].id); s0 = p.get("spread"); }
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        const auto mv = e.position - start;
        if (drag == 3) set("source", d0 + mv.x / (816.0f / (17.0f - sourceY())));
        else if (drag >= 0) { set(dists[drag].id, d0 + mv.y / 16.0f); set("spread", s0 + sign * mv.x / 30.0f); }
    }
private:
    struct V { float x, y, z; };
    static Pt at(float x, float y, float z) { // camera at the control-room end
        const float depth = 17.0f - y;
        return {600.0f + 816.0f * x / depth, 253.0f + 816.0f * (3.0f - z) / depth};
    }
    static void shadow(juce::Graphics& g, float x, float y, float r) {
        const auto c = at(x, y, 0); const float w = 816.0f * r / (17.0f - y);
        g.setGradientFill({Col(0x80000000), c.x, c.y, Col(0x00000000), c.x + w, c.y, true});
        g.fillEllipse(c.x - w, c.y - w * 0.35f, w * 2, w * 0.7f);
    }
    static juce::Image pic(const void* d, int n) { return juce::ImageCache::getFromMemory(d, n); }
    void drawRoom() {
        room = juce::Image(juce::Image::ARGB, 2400, 1600, true);
        juce::Graphics g(room);
        g.addTransform(juce::AffineTransform::scale(2));
        g.saveState(); g.reduceClipRegion(0, 56, 1200, 480);
        g.drawImage(pic(BinaryData::room_jpg, BinaryData::room_jpgSize), juce::Rectangle<float>(0, 56, 1200, 480));
        g.restoreState();
        g.setColour(pal::bg); g.fillRect(0, 0, 1200, 56);
        g.setColour(pal::panel); g.fillRect(0, 536, 1200, 264);
        g.setColour(pal::brass); g.fillRect(0, 55, 1200, 1); g.fillRect(0, 536, 1200, 2);
        for (int x : {322, 624, 926}) g.fillRect(x, 552, 1, 232);
        g.setColour(pal::ivory); g.setFont(juce::Font(juce::FontOptions("Georgia", 24.0f, juce::Font::plain)));
        g.drawText("Room Two", 22, 12, 130, 30, juce::Justification::left);
        g.setColour(pal::dim); g.setFont(juce::Font(juce::FontOptions("Georgia", 15.0f, juce::Font::italic)));
        g.drawText("LIVE 3D room", 152, 17, 160, 24, juce::Justification::left);
        g.setColour(pal::brass); g.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
        const char* head[] = {"MICROPHONES", "ROOM", "TONE", "DYNAMICS & OUTPUT"};
        for (int i = 0; i < 4; ++i) g.drawText(head[i], 22 + i * 302, 546, 280, 16, juce::Justification::left);
        g.setColour(pal::ivory); g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::plain)));
        for (int m = 0; m < 3; ++m) { g.setColour(tag(m)); g.fillEllipse(30.0f + m * 100, 576, 7, 7);
            g.setColour(pal::ivory); g.drawText(micName[m], 22 + m * 100, 571, 80, 16, juce::Justification::centred); }
        const char* label[] = {"DECAY","SIZE","PRE-DELAY","SPREAD","HEIGHT","SOURCE","LOW CUT","HIGH CUT","LOW","MID","HIGH","SMASH","P.A. DRIVE","MIX","OUTPUT"};
        for (int i = 0; i < 15; ++i) g.drawText(label[i], cell(i).removeFromTop(16), juce::Justification::centred);
    }
    static juce::Rectangle<int> cell(int i) {
        const int group = i < 6 ? 0 : i < 11 ? 1 : 2, n = i - (group == 0 ? 0 : group == 1 ? 6 : 11);
        const int cols = group == 2 ? 2 : 3;
        return {332 + group * 302 + (n % cols) * (group == 2 ? 120 : 94) + (group == 2 ? 10 : 0), 570 + (n / cols) * 112, group == 2 ? 110 : 90, 106};
    }
    juce::Slider& make(const char* id, juce::Slider::SliderStyle style, juce::String unit, int places) {
        auto* s = sliders.add(new juce::Slider(style, juce::Slider::TextBoxBelow));
        s->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 76, 16);
        addAndMakeVisible(s);
        links.add(new APVTS::SliderAttachment(p.state, id, *s));
        s->textFromValueFunction = [unit, places](double v) { return (places ? juce::String(v, places) : juce::String(juce::roundToInt(v))) + unit; };
        s->updateText();
        return *s;
    }
    void button(juce::TextButton& b, const char* text, juce::Rectangle<int> r) { b.setButtonText(text); b.setBounds(r); addAndMakeVisible(b); }
    void set(const juce::String& id, float v) { auto* q = p.state.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
    float sourceY() const { return int(p.get("voicing")) == 2 ? 0.4f : 3.0f; }
    float micX(int m, int side) const { return side * (0.5f * p.get("spread") * (1.0f + m * 0.4f) + 0.15f); }
    float micY(int m) const { return juce::jmin(8.0f, sourceY() + 0.8f + p.get(dists[m].id) * 0.35f); } // depth compressed to stay in view
    float micZ(int m) const { return p.get("height") * 0.45f + m * 0.25f; }
    static Col tag(int m) { return m == 0 ? pal::terra : m == 1 ? Col(0xff6f93a8) : Col(0xff829a68); }
    void timerCallback() override {
        for (int i = 0; i < 3; ++i) voice[i].setToggleState(i == int(p.get("voicing")), juce::dontSendNotification);
        for (int i = 0; i < 2; ++i) ab[i].setToggleState(i == p.slot, juce::dontSendNotification);
        repaint(0, 56, 1200, 480);
    }
    Desk& p;
    Look look;
    juce::Image room;
    juce::OwnedArray<juce::Slider> sliders;
    juce::OwnedArray<APVTS::SliderAttachment> links;
    juce::OwnedArray<APVTS::ButtonAttachment> bl;
    juce::TextButton voice[3], mutes[3], solos[3], ab[2], bypass;
    juce::ComboBox mic;
    std::unique_ptr<APVTS::ComboBoxAttachment> micLink;
    Pt start;
    float d0 = 0, s0 = 0;
    int sign = 1, drag = -1, selected = 1;
};
juce::AudioProcessorEditor* Desk::createEditor() { return new Editor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Desk(); }
