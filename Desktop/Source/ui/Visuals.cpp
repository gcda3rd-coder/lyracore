// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "Visuals.h"

#include "lyricore/dsp/Decibels.h"
#include "lyricore/dsp/Dynamics.h"
#include "lyricore/dsp/Svf.h"
#include "lyricore/modules/DynamicsModules.h"

#include <algorithm>
#include <cmath>

namespace lyricore::desktop {

using namespace params;

namespace {
constexpr int kBandsShown = 6, kHighCut = 7, kDyn = 8, kEss = 10;   // node order: low cut, bands 1-6, high cut, ...
constexpr float kMinF = 20.f, kMaxF = 20000.f, kRangeDb = 24.f;
constexpr int kHist = 240;   // history points (30 per second -> 8 s)

float peakDb(const AnalyserTap& tap, int n) {
    std::vector<float> l(static_cast<size_t>(n), 0.f), r(static_cast<size_t>(n), 0.f);
    if (!tap.latest(l.data(), r.data(), n)) return -120.f;
    float pk = 0.f;
    for (int i = 0; i < n; ++i) pk = std::max(pk, std::max(std::fabs(l[size_t(i)]), std::fabs(r[size_t(i)])));
    return pk > 1e-6f ? 20.f * std::log10(pk) : -120.f;
}

void drawGrid(juce::Graphics& g, juce::Rectangle<float> r, std::function<float(float)> xForF,
              std::function<float(float)> yForDb, float rangeDb) {
    g.setColour(theme::panel);
    g.fillRoundedRectangle(r, 6.f);
    g.setFont(juce::FontOptions(10.f));
    for (float f : { 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f }) {
        const float x = xForF(f);
        g.setColour(theme::panelEdge.withAlpha(0.6f));
        g.drawVerticalLine(int(x), r.getY(), r.getBottom());
        g.setColour(theme::muted);
        g.drawText(f >= 1000.f ? juce::String(int(f / 1000.f)) + "k" : juce::String(int(f)),
                   juce::Rectangle<float>(x + 2, r.getBottom() - 14, 30, 12), juce::Justification::left);
    }
    for (float db = -rangeDb; db <= rangeDb + 0.1f; db += rangeDb / 2.f) {
        const float y = yForDb(db);
        g.setColour(std::fabs(db) < 0.01f ? theme::muted.withAlpha(0.6f) : theme::panelEdge.withAlpha(0.6f));
        g.drawHorizontalLine(int(y), r.getX(), r.getRight());
        g.setColour(theme::muted);
        g.drawText((db > 0 ? "+" : "") + juce::String(int(db)), juce::Rectangle<float>(r.getX() + 3, y - 12, 30, 12),
                   juce::Justification::left);
    }
}
} // namespace

// ------------------------------------------------------------------------------------------------ PBind
PBind bind(LyricoreProcessor& p, const char* id) {
    const int i = indexOf(id);
    jassert(i >= 0);
    return PBind{ i >= 0 ? &p.param(ParamId(i)) : nullptr };
}
float PBind::get() const { return p ? p->convertFrom0to1(p->getValue()) : 0.f; }
float PBind::lo() const { return p ? p->getNormalisableRange().start : 0.f; }
float PBind::hi() const { return p ? p->getNormalisableRange().end : 1.f; }
void PBind::begin() { if (p) p->beginChangeGesture(); }
void PBind::drag(float v) { if (p) p->setValueNotifyingHost(p->convertTo0to1(juce::jlimit(lo(), hi(), v))); }
void PBind::end() { if (p) p->endChangeGesture(); }
void PBind::set(float v) { begin(); drag(v); end(); }
void PBind::reset() { if (p) { begin(); p->setValueNotifyingHost(p->getDefaultValue()); end(); } }

// ------------------------------------------------------------------------------------------------ spectrum
SpectrumAnalyser::SpectrumAnalyser(int order) : n_(1 << order) {
    fft_.prepare(n_);
    window_.resize(size_t(n_));
    for (int i = 0; i < n_; ++i) window_[size_t(i)] = 0.5f - 0.5f * std::cos(2.f * juce::MathConstants<float>::pi * float(i) / float(n_ - 1));
    re_.resize(size_t(n_)); im_.resize(size_t(n_)); l_.resize(size_t(n_)); r_.resize(size_t(n_));
}

const std::vector<float>& SpectrumAnalyser::update(const AnalyserTap& tap, double sr, int points, float dt) {
    if (int(smoothed_.size()) != points) smoothed_.assign(size_t(points), -120.f);
    if (!tap.latest(l_.data(), r_.data(), n_) || sr <= 0) {
        for (auto& v : smoothed_) v = std::max(-120.f, v - 40.f * dt);
        return smoothed_;
    }
    for (int i = 0; i < n_; ++i) { re_[size_t(i)] = 0.5f * (l_[size_t(i)] + r_[size_t(i)]) * window_[size_t(i)]; im_[size_t(i)] = 0.f; }
    fft_.forward(re_.data(), im_.data());
    const float norm = 4.f / float(n_);   // Hann window: a full-scale sine reads about 0 dBFS
    for (int k = 0; k < points; ++k) {
        // each display point covers a band of FFT bins (max of the band)
        const float f0 = kMinF * std::pow(kMaxF / kMinF, float(k) / float(points));
        const float f1 = kMinF * std::pow(kMaxF / kMinF, float(k + 1) / float(points));
        int b0 = int(f0 / sr * n_), b1 = std::max(b0 + 1, int(f1 / sr * n_));
        b0 = juce::jlimit(1, n_ / 2 - 1, b0); b1 = juce::jlimit(b0 + 1, n_ / 2, b1);
        float m = 0.f;
        for (int b = b0; b < b1; ++b) m = std::max(m, std::sqrt(re_[size_t(b)] * re_[size_t(b)] + im_[size_t(b)] * im_[size_t(b)]));
        const float db = m * norm > 1e-7f ? 20.f * std::log10(m * norm) : -140.f;
        float& s = smoothed_[size_t(k)];
        s = db > s ? db : std::max(db, s - 36.f * dt);   // rise at once, fall 36 dB/s
    }
    return smoothed_;
}

// ------------------------------------------------------------------------------------------------ EQ graph
EqGraph::EqGraph(LyricoreProcessor& p) : proc_(p), specIn_(12), specOut_(12) {
    auto band = [&](const char* name, const char* f, const char* g, const char* q, const char* t, juce::Colour c) {
        nodes_.push_back({ name, bind(p, f), bind(p, g), bind(p, q), bind(p, t), bind(p, "eq.enable"), c, 0 });
    };
    nodes_.push_back({ "Low cut", bind(p, "eq.hpfFreq"), {}, {}, bind(p, "eq.hpfSlope"), bind(p, "eq.enable"), juce::Colour(0xff9aa5b1), 1 });
    band("1", "eq.b1Freq", "eq.b1Gain", "eq.b1Q", "eq.b1Type", juce::Colour(0xffff6b6b));
    band("2", "eq.b2Freq", "eq.b2Gain", "eq.b2Q", "eq.b2Type", juce::Colour(0xffffb84d));
    band("3", "eq.b3Freq", "eq.b3Gain", "eq.b3Q", "eq.b3Type", juce::Colour(0xff58c98a));
    band("4", "eq.b4Freq", "eq.b4Gain", "eq.b4Q", "eq.b4Type", juce::Colour(0xff4ea1ff));
    band("5", "eq.b5Freq", "eq.b5Gain", "eq.b5Q", "eq.b5Type", juce::Colour(0xffff7ad9));
    band("6", "eq.b6Freq", "eq.b6Gain", "eq.b6Q", "eq.b6Type", juce::Colour(0xff7ee0d0));
    nodes_.push_back({ "High cut", bind(p, "eq.lpfFreq"), {}, {}, bind(p, "eq.lpfSlope"), bind(p, "eq.enable"), juce::Colour(0xff9aa5b1), 2 });
    nodes_.push_back({ "Dyn 1", bind(p, "deq.b1Freq"), bind(p, "deq.b1Range"), bind(p, "deq.b1Q"), {}, bind(p, "deq.enable"), juce::Colour(0xffb07cff), 3 });
    nodes_.push_back({ "Dyn 2", bind(p, "deq.b2Freq"), bind(p, "deq.b2Range"), bind(p, "deq.b2Q"), {}, bind(p, "deq.enable"), juce::Colour(0xffd59bff), 3 });
    nodes_.push_back({ "Ess lo", bind(p, "dss.lowFreq"), {}, {}, {}, bind(p, "dss.enable"), juce::Colour(0xff4dd2ff), 4 });
    nodes_.push_back({ "Ess hi", bind(p, "dss.highFreq"), {}, {}, {}, bind(p, "dss.enable"), juce::Colour(0xff4dd2ff), 4 });
    eqOn_ = bind(p, "eq.enable"); deqOn_ = bind(p, "deq.enable"); dssOn_ = bind(p, "dss.enable");
    setTooltip("Drag a point to change frequency and gain. Mouse wheel: width (Q). Right-click a band: type. "
               "Double-click: reset. Shaded areas: the de-esser's bands; dashed points: the dynamic EQ.");
    startTimerHz(30);
}

double EqGraph::sr() const { return proc_.getSampleRate() > 0 ? proc_.getSampleRate() : 48000.0; }

float EqGraph::xForFreq(float f) const {
    return float(getWidth()) * std::log(std::max(f, kMinF) / kMinF) / std::log(kMaxF / kMinF);
}
float EqGraph::freqForX(float x) const {
    return kMinF * std::pow(kMaxF / kMinF, juce::jlimit(0.f, 1.f, x / float(std::max(1, getWidth()))));
}
float EqGraph::yForDb(float db) const { return float(getHeight()) * 0.5f * (1.f - db / kRangeDb); }
float EqGraph::dbForY(float y) const { return kRangeDb * (1.f - 2.f * y / float(std::max(1, getHeight()))); }

float EqGraph::curveDbAt(float freq) const {
    if (eqOn_.get() < 0.5f) return 0.f;
    using dsp::FilterType;
    static constexpr FilterType kTypes[4] = { FilterType::Bell, FilterType::LowShelf, FilterType::HighShelf, FilterType::Notch };
    const double fs = sr();
    double mag = 1.0;
    dsp::ButterworthCascade hp, lp;
    hp.setup(true, (int(nodes_[0].type.get() + 0.5f) + 1) * 2, fs, nodes_[0].freq.get());
    mag *= hp.magnitude(freq, fs);
    if (nodes_[kHighCut].freq.get() < 19900.f) {
        lp.setup(false, (int(nodes_[kHighCut].type.get() + 0.5f) + 1) * 2, fs, nodes_[kHighCut].freq.get());
        mag *= lp.magnitude(freq, fs);
    }
    for (int b = 1; b <= kBandsShown; ++b) {
        const auto& n = nodes_[size_t(b)];
        const auto t = kTypes[int(n.type.get() + 0.5f) & 3];
        const float gain = n.gain.get();
        if (t != FilterType::Notch && std::fabs(gain) <= 0.005f) continue;
        mag *= dsp::svfMagnitude(dsp::SvfCoeffs::make(t, fs, n.freq.get(), n.q.get(), gain), freq, fs);
    }
    return float(20.0 * std::log10(std::max(mag, 1e-6)));
}

juce::Point<float> EqGraph::nodePos(const Node& n) const {
    const float x = xForFreq(n.freq.get());
    switch (n.kind) {
        case 0: {
            const int t = int(n.type.get() + 0.5f);
            return { x, yForDb(t == 3 ? -kRangeDb * 0.8f : n.gain.get()) };
        }
        case 1: case 2: return { x, yForDb(curveDbAt(n.freq.get())) };
        case 3: return { x, yForDb(n.gain.get()) };
        default: return { x, float(getHeight()) - 16.f };
    }
}

void EqGraph::timerCallback() {
    const int pts = std::max(64, getWidth() / 2);
    in_ = specIn_.update(proc_.tapIn(), sr(), pts, 1.f / 30.f);
    out_ = specOut_.update(proc_.tapOut(), sr(), pts, 1.f / 30.f);
    repaint();
}

void EqGraph::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    drawGrid(g, r, [this](float f) { return xForFreq(f); }, [this](float d) { return yForDb(d); }, kRangeDb);
    // spectra: -96..0 dBFS mapped onto the full height (input faint line, output filled)
    auto specY = [&](float db) { return r.getBottom() - r.getHeight() * juce::jlimit(0.f, 1.f, (db + 96.f) / 96.f); };
    auto specPath = [&](const std::vector<float>& s, bool close) {
        juce::Path p;
        if (s.empty()) return p;
        p.startNewSubPath(0, specY(s[0]));
        for (size_t i = 1; i < s.size(); ++i) p.lineTo(r.getWidth() * float(i) / float(s.size() - 1), specY(s[i]));
        if (close) { p.lineTo(r.getRight(), r.getBottom()); p.lineTo(0, r.getBottom()); p.closeSubPath(); }
        return p;
    };
    g.setColour(theme::muted.withAlpha(0.35f));
    g.strokePath(specPath(in_, false), juce::PathStrokeType(1.f));
    g.setColour(theme::accent.withAlpha(0.13f));
    g.fillPath(specPath(out_, true));

    // de-esser bands (shaded; brighter while reducing)
    if (dssOn_.get() > 0.5f) {
        for (int i = 0; i < 2; ++i) {
            const auto& n = nodes_[size_t(kEss + i)];
            const float f = n.freq.get(), red = i == 0 ? proc_.engine().deEssLowDb() : proc_.engine().deEssHighDb();
            const float x0 = xForFreq(i == 0 ? f / 1.35f : f / 1.25f), x1 = xForFreq(i == 0 ? f * 1.35f : kMaxF);
            g.setColour(n.colour.withAlpha(0.08f + juce::jlimit(0.f, 0.35f, -red / 24.f)));
            g.fillRect(juce::Rectangle<float>(x0, r.getY(), x1 - x0, r.getHeight()));
            if (red < -0.1f) {
                g.setColour(n.colour);
                g.setFont(juce::FontOptions(11.f, juce::Font::bold));
                g.drawText(juce::String(red, 1) + " dB", juce::Rectangle<float>(x0 + 4, r.getY() + 4, 70, 14), juce::Justification::left);
            }
        }
    }
    // total EQ curve (static) + dynamic EQ live gain
    juce::Path curve, fill;
    const int W = getWidth();
    for (int x = 0; x <= W; x += 2) {
        const float y = yForDb(juce::jlimit(-kRangeDb, kRangeDb, curveDbAt(freqForX(float(x)))));
        if (x == 0) { curve.startNewSubPath(0, y); fill.startNewSubPath(0, yForDb(0)); }
        else curve.lineTo(float(x), y);
        fill.lineTo(float(x), y);
    }
    fill.lineTo(float(W), yForDb(0)); fill.closeSubPath();
    const bool on = eqOn_.get() > 0.5f;
    g.setColour(theme::accent.withAlpha(on ? 0.18f : 0.05f));
    g.fillPath(fill);
    g.setColour(on ? theme::text : theme::muted);
    g.strokePath(curve, juce::PathStrokeType(2.f));
    if (deqOn_.get() > 0.5f) {
        for (int b = 0; b < 2; ++b) {
            const auto& n = nodes_[size_t(kDyn + b)];
            const float live = proc_.engine().dynEqGainDb(b);
            juce::Path dp;
            for (int x = 0; x <= W; x += 3) {
                const double m = dsp::svfMagnitude(dsp::SvfCoeffs::make(dsp::FilterType::Bell, sr(), n.freq.get(), n.q.get(), live),
                                                   freqForX(float(x)), sr());
                const float y = yForDb(float(20.0 * std::log10(std::max(m, 1e-6))));
                if (x == 0) dp.startNewSubPath(0, y); else dp.lineTo(float(x), y);
            }
            g.setColour(n.colour.withAlpha(0.9f));
            juce::Path dashed;
            const float dash[] = { 5.f, 4.f };
            juce::PathStrokeType(1.5f).createDashedStroke(dashed, dp, dash, 2);
            g.fillPath(dashed);
        }
    }
    // nodes
    for (size_t i = 0; i < nodes_.size(); ++i) {
        const auto& n = nodes_[i];
        if (n.enable.get() < 0.5f) continue;
        if (n.kind == 2 && n.freq.get() >= 19900.f) continue;   // high cut off
        const auto pos = nodePos(n);
        const float rad = int(i) == hover_ || int(i) == drag_ ? 9.f : 7.f;
        g.setColour(n.colour.withAlpha(n.kind >= 3 ? 0.55f : 0.9f));
        g.fillEllipse(pos.x - rad, pos.y - rad, 2 * rad, 2 * rad);
        g.setColour(theme::background);
        g.setFont(juce::FontOptions(10.f, juce::Font::bold));
        g.drawText(n.kind == 0 ? n.name : n.kind == 1 ? "L" : n.kind == 2 ? "H" : n.kind == 3 ? "D" : "S",
                   juce::Rectangle<float>(pos.x - rad, pos.y - rad, 2 * rad, 2 * rad), juce::Justification::centred);
    }
    // read-out of the hovered / dragged point
    const int show = drag_ >= 0 ? drag_ : hover_;
    if (show >= 0) {
        const auto& n = nodes_[size_t(show)];
        juce::String t = n.name + "  " + (n.freq.get() >= 1000.f ? juce::String(n.freq.get() / 1000.f, 2) + " kHz" : juce::String(int(n.freq.get())) + " Hz");
        if (n.kind == 0 || n.kind == 3) t += "  " + juce::String(n.gain.get(), 1) + " dB";
        if (n.q.p) t += "  Q " + juce::String(n.q.get(), 2);
        if (n.type.p) t += "  " + n.type.p->getText(n.type.p->getValue(), 32);
        g.setColour(theme::text);
        g.setFont(juce::FontOptions(12.f));
        g.drawText(t, getLocalBounds().removeFromTop(20).reduced(40, 2), juce::Justification::centredRight);
    }
}

int EqGraph::hit(juce::Point<float> pt) const {
    int best = -1;
    float bestD = 14.f;
    for (size_t i = 0; i < nodes_.size(); ++i) {
        if (nodes_[i].enable.get() < 0.5f) continue;
        const float d = nodePos(nodes_[i]).getDistanceFrom(pt);
        if (d < bestD) { bestD = d; best = int(i); }
    }
    return best;
}

void EqGraph::mouseMove(const juce::MouseEvent& e) {
    const int h = hit(e.position);
    if (h != hover_) { hover_ = h; repaint(); }
}

void EqGraph::mouseDown(const juce::MouseEvent& e) {
    drag_ = hit(e.position);
    if (drag_ < 0) return;
    auto& n = nodes_[size_t(drag_)];
    if (e.mods.isPopupMenu() && n.type.p && n.kind == 0) {
        juce::PopupMenu m;
        const int cur = int(n.type.get() + 0.5f);
        const char* names[] = { "Bell", "Low shelf", "High shelf", "Notch" };
        for (int t = 0; t < 4; ++t) m.addItem(t + 1, names[t], true, t == cur);
        auto type = n.type;
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [type](int r) mutable { if (r > 0) type.set(float(r - 1)); });
        drag_ = -1;
        return;
    }
    n.freq.begin();
    if (n.gain.p && (n.kind == 0 || n.kind == 3)) n.gain.begin();
}

void EqGraph::mouseDrag(const juce::MouseEvent& e) {
    if (drag_ < 0) return;
    auto& n = nodes_[size_t(drag_)];
    n.freq.drag(freqForX(e.position.x));
    if (n.gain.p && (n.kind == 0 || n.kind == 3)) n.gain.drag(dbForY(e.position.y));
    repaint();
}

void EqGraph::mouseUp(const juce::MouseEvent&) {
    if (drag_ >= 0) {
        auto& n = nodes_[size_t(drag_)];
        n.freq.end();
        if (n.gain.p && (n.kind == 0 || n.kind == 3)) n.gain.end();
    }
    drag_ = -1;
}

void EqGraph::mouseDoubleClick(const juce::MouseEvent& e) {
    const int h = hit(e.position);
    if (h < 0) return;
    auto& n = nodes_[size_t(h)];
    n.freq.reset();
    if (n.gain.p) n.gain.reset();
    if (n.q.p) n.q.reset();
}

void EqGraph::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const int h = hit(e.position);
    if (h < 0 || !nodes_[size_t(h)].q.p) return;
    auto& q = nodes_[size_t(h)].q;
    q.set(q.get() * std::pow(1.25f, w.deltaY * 4.f));
}

// ------------------------------------------------------------------------------------------------ compressor
CompGraph::CompGraph(LyricoreProcessor& p, Kind k) : proc_(p), kind_(k) {
    if (k == Kind::Fet) {
        amount_ = bind(p, "fet.amount"); ratioSel_ = bind(p, "fet.ratio"); outGain_ = bind(p, "fet.output"); inGain_ = bind(p, "fet.input");
    } else {
        amount_ = bind(p, "opto.amount"); outGain_ = bind(p, "opto.gain"); mode_ = bind(p, "opto.mode");
    }
    histIn_.assign(kHist, -120.f);
    histGr_.assign(kHist, 0.f);
    setTooltip("Curve: what the compressor does to each input level. Drag the threshold point to change Amount. "
               "Right: input level (grey) and gain reduction (orange) over the last 8 seconds.");
    startTimerHz(30);
}

float CompGraph::ratio() const {
    if (kind_ == Kind::Fet) return modules::kFetRatios[juce::jlimit(0, 4, int(ratioSel_.get() + 0.5f))];
    return mode_.get() > 0.5f ? 12.f : 3.f;
}
float CompGraph::knee() const {
    if (kind_ == Kind::Fet) return int(ratioSel_.get() + 0.5f) == 4 ? 2.f : 6.f;
    return modules::kOptoKneeDb;
}
float CompGraph::thresholdDb() const {
    return modules::amountToThreshold(amount_.get() / 100.f, kind_ == Kind::Fet ? modules::kFetMaxDepthDb : modules::kOptoMaxDepthDb);
}
float CompGraph::outputDb(float in) const {
    const float t = thresholdDb(), r = ratio(), k = knee();
    const float makeup = outGain_.get() + (t < 0.f ? modules::autoMakeupDb(t, r, k) : 0.f);
    const float drive = kind_ == Kind::Fet ? inGain_.get() : 0.f;
    return in + drive + dsp::compressorGain(in + drive, t, r, k) + makeup;
}

juce::Rectangle<float> CompGraph::curveArea() const {
    auto r = getLocalBounds().toFloat().reduced(4);
    return r.removeFromLeft(std::min(r.getHeight(), r.getWidth() * 0.4f));
}

void CompGraph::timerCallback() {
    inNow_ = peakDb(proc_.tapIn(), 1024);
    const float gr = kind_ == Kind::Fet ? proc_.engine().meters().fet.read() : proc_.engine().meters().opto.read();
    std::rotate(histIn_.begin(), histIn_.begin() + 1, histIn_.end()); histIn_.back() = inNow_;
    std::rotate(histGr_.begin(), histGr_.begin() + 1, histGr_.end()); histGr_.back() = gr;
    repaint();
}

void CompGraph::paint(juce::Graphics& g) {
    auto ca = curveArea();
    g.setColour(theme::panel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 6.f);
    const float lo = -60.f, hi = 6.f;
    auto px = [&](float db) { return ca.getX() + ca.getWidth() * (db - lo) / (hi - lo); };
    auto py = [&](float db) { return ca.getBottom() - ca.getHeight() * juce::jlimit(0.f, 1.f, (db - lo) / (hi - lo)); };
    g.setColour(theme::panelEdge);
    for (float d = -48.f; d <= 0.f; d += 12.f) { g.drawVerticalLine(int(px(d)), ca.getY(), ca.getBottom()); g.drawHorizontalLine(int(py(d)), ca.getX(), ca.getRight()); }
    g.setColour(theme::muted.withAlpha(0.5f));
    g.drawLine(px(lo), py(lo), px(hi), py(hi), 1.f);   // 1:1
    juce::Path p;
    for (float d = lo; d <= hi; d += 0.5f) {
        const float y = py(outputDb(d));
        if (d < lo + 0.25f) p.startNewSubPath(px(d), y); else p.lineTo(px(d), y);
    }
    const bool on = amount_.get() > 0.f;
    g.setColour(on ? theme::warn : theme::muted);
    g.strokePath(p, juce::PathStrokeType(2.f));
    const float t = thresholdDb();
    g.setColour(theme::text);
    g.fillEllipse(px(t) - 5, py(outputDb(t)) - 5, 10, 10);
    if (inNow_ > lo) {
        g.setColour(theme::good);
        g.fillEllipse(px(inNow_) - 4, py(outputDb(inNow_)) - 4, 8, 8);
    }
    g.setColour(theme::muted);
    g.setFont(juce::FontOptions(11.f));
    g.drawText("Threshold " + juce::String(t, 1) + " dB  ·  " + juce::String(ratio(), 0) + ":1",
               ca.withHeight(16).translated(4, 2), juce::Justification::left);
    // history
    auto hr = getLocalBounds().toFloat().reduced(4);
    hr.removeFromLeft(ca.getWidth() + 10);
    auto hy = [&](float db) { return hr.getY() + hr.getHeight() * juce::jlimit(0.f, 1.f, -db / 60.f); };
    juce::Path in, gr;
    for (int i = 0; i < kHist; ++i) {
        const float x = hr.getX() + hr.getWidth() * float(i) / float(kHist - 1);
        if (i == 0) { in.startNewSubPath(x, hy(histIn_[0])); gr.startNewSubPath(x, hr.getY() + hr.getHeight() * juce::jlimit(0.f, 1.f, -histGr_[0] / 24.f)); }
        else { in.lineTo(x, hy(histIn_[size_t(i)])); gr.lineTo(x, hr.getY() + hr.getHeight() * juce::jlimit(0.f, 1.f, -histGr_[size_t(i)] / 24.f)); }
    }
    g.setColour(theme::muted.withAlpha(0.7f));
    g.strokePath(in, juce::PathStrokeType(1.2f));
    g.setColour(theme::warn);
    g.strokePath(gr, juce::PathStrokeType(2.f));
    g.setColour(theme::text.withAlpha(0.6f));
    g.drawHorizontalLine(int(hy(t)), hr.getX(), hr.getRight());
    g.setColour(theme::warn);
    g.drawText("GR " + juce::String(histGr_.back(), 1) + " dB", hr.withHeight(16).translated(0, 2), juce::Justification::right);
}

void CompGraph::mouseDown(const juce::MouseEvent& e) {
    dragging_ = curveArea().contains(e.position);
    if (dragging_) amount_.begin();
}
void CompGraph::mouseDrag(const juce::MouseEvent& e) {
    if (!dragging_) return;
    auto ca = curveArea();
    const float db = -60.f + 66.f * (e.position.x - ca.getX()) / ca.getWidth();   // threshold under the mouse
    const float depth = kind_ == Kind::Fet ? modules::kFetMaxDepthDb : modules::kOptoMaxDepthDb;
    const float a01 = db >= 0.f ? 0.f : std::pow(juce::jlimit(0.f, 1.f, -db / depth), 1.f / 0.7f);
    amount_.drag(a01 * 100.f);
}
void CompGraph::mouseUp(const juce::MouseEvent&) { if (dragging_) amount_.end(); dragging_ = false; }

// ------------------------------------------------------------------------------------------------ saturation
SatCurve::SatCurve(LyricoreProcessor& p) : proc_(p), type_(bind(p, "sat.type")), drive_(bind(p, "sat.drive")) {
    setTooltip("The saturation curve at the current type and drive (drag up / down to change drive). "
               "Straight line = clean; the more it bends, the more harmonics.");
    startTimerHz(30);
}
void SatCurve::timerCallback() { peak_ = std::pow(10.f, peakDb(proc_.tapIn(), 1024) / 20.f); repaint(); }
void SatCurve::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(4);
    g.setColour(theme::panel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 6.f);
    auto sq = r.withSizeKeepingCentre(std::min(r.getWidth(), r.getHeight()), std::min(r.getWidth(), r.getHeight()));
    g.setColour(theme::panelEdge);
    g.drawHorizontalLine(int(sq.getCentreY()), sq.getX(), sq.getRight());
    g.drawVerticalLine(int(sq.getCentreX()), sq.getY(), sq.getBottom());
    g.drawLine(sq.getX(), sq.getBottom(), sq.getRight(), sq.getY(), 1.f);
    const int type = int(type_.get() + 0.5f);
    const float drive = std::pow(10.f, drive_.get() / 20.f);
    float norm = std::max(std::fabs(modules::Saturation::shape(type, drive)), std::fabs(modules::Saturation::shape(type, -drive)));
    norm = norm > 1e-3f ? norm : 1.f;
    juce::Path p;
    for (int i = 0; i <= 200; ++i) {
        const float x = -1.f + 2.f * float(i) / 200.f;
        const float y = modules::Saturation::shape(type, x * drive) / norm;
        const float X = sq.getX() + sq.getWidth() * (x + 1.f) * 0.5f, Y = sq.getBottom() - sq.getHeight() * (juce::jlimit(-1.f, 1.f, y) + 1.f) * 0.5f;
        if (i == 0) p.startNewSubPath(X, Y); else p.lineTo(X, Y);
    }
    g.setColour(theme::accent2);
    g.strokePath(p, juce::PathStrokeType(2.f));
    const float pk = juce::jlimit(0.f, 1.f, peak_);
    g.setColour(theme::good.withAlpha(0.6f));
    g.fillRect(sq.getX() + sq.getWidth() * (1.f - pk) * 0.5f, sq.getBottom() - 4, sq.getWidth() * pk, 4.f);
    g.setColour(theme::muted);
    g.setFont(juce::FontOptions(11.f));
    g.drawText(type_.p ? type_.p->getText(type_.p->getValue(), 32) + "  " + juce::String(drive_.get(), 1) + " dB drive" : "",
               r.withHeight(16), juce::Justification::left);
}
void SatCurve::mouseDown(const juce::MouseEvent& e) { dragStartY_ = e.position.y; dragStartDrive_ = drive_.get(); drive_.begin(); }
void SatCurve::mouseDrag(const juce::MouseEvent& e) { drive_.drag(dragStartDrive_ + (dragStartY_ - e.position.y) * 0.15f); }
void SatCurve::mouseUp(const juce::MouseEvent&) { drive_.end(); }

// ------------------------------------------------------------------------------------------------ level history
LevelHistory::LevelHistory(LyricoreProcessor& p, Kind k)
    : proc_(p), kind_(k), line_(bind(p, k == Kind::Gate ? "nr.gateThresh" : "out.ceiling")) {
    level_.assign(kHist, -120.f);
    gr_.assign(kHist, 0.f);
    setTooltip(k == Kind::Gate ? "Input level over time and the noise gate's threshold (drag the line). Below it the gate closes."
                               : "Output level over time, the limiter's ceiling (drag the line) and its gain reduction (orange).");
    startTimerHz(30);
}
float LevelHistory::yForDb(float db) const { return float(getHeight()) * juce::jlimit(0.f, 1.f, -db / 80.f); }
float LevelHistory::dbForY(float y) const { return -80.f * y / float(std::max(1, getHeight())); }
void LevelHistory::timerCallback() {
    const float lvl = peakDb(kind_ == Kind::Gate ? proc_.tapIn() : proc_.tapOut(), 1024);
    std::rotate(level_.begin(), level_.begin() + 1, level_.end()); level_.back() = lvl;
    std::rotate(gr_.begin(), gr_.begin() + 1, gr_.end()); gr_.back() = kind_ == Kind::Limiter ? proc_.engine().meters().limiter.read() : 0.f;
    repaint();
}
void LevelHistory::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(theme::panel);
    g.fillRoundedRectangle(r, 6.f);
    g.setColour(theme::panelEdge);
    for (float d = -60.f; d <= 0.f; d += 20.f) g.drawHorizontalLine(int(yForDb(d)), 0, r.getRight());
    juce::Path lp, fill;
    fill.startNewSubPath(0, r.getBottom());
    for (int i = 0; i < kHist; ++i) {
        const float x = r.getWidth() * float(i) / float(kHist - 1), y = yForDb(level_[size_t(i)]);
        if (i == 0) lp.startNewSubPath(x, y); else lp.lineTo(x, y);
        fill.lineTo(x, y);
    }
    fill.lineTo(r.getRight(), r.getBottom()); fill.closeSubPath();
    const float thr = line_.get();
    g.setColour(theme::accent.withAlpha(0.18f));
    g.fillPath(fill);
    g.setColour(theme::accent);
    g.strokePath(lp, juce::PathStrokeType(1.4f));
    if (kind_ == Kind::Limiter) {
        juce::Path gp;
        for (int i = 0; i < kHist; ++i) {
            const float x = r.getWidth() * float(i) / float(kHist - 1), y = r.getHeight() * juce::jlimit(0.f, 1.f, -gr_[size_t(i)] / 12.f);
            if (i == 0) gp.startNewSubPath(x, y); else gp.lineTo(x, y);
        }
        g.setColour(theme::warn);
        g.strokePath(gp, juce::PathStrokeType(2.f));
    }
    g.setColour(kind_ == Kind::Gate ? theme::hot : theme::warn);
    g.drawLine(0, yForDb(thr), r.getRight(), yForDb(thr), 2.f);
    g.setFont(juce::FontOptions(11.f));
    g.drawText((kind_ == Kind::Gate ? "Gate " : "Ceiling ") + juce::String(thr, 1) + " dB",
               juce::Rectangle<float>(6, yForDb(thr) - 16, 160, 14), juce::Justification::left);
}
void LevelHistory::mouseDown(const juce::MouseEvent& e) { dragging_ = std::fabs(e.position.y - yForDb(line_.get())) < 12.f; if (dragging_) line_.begin(); }
void LevelHistory::mouseDrag(const juce::MouseEvent& e) { if (dragging_) line_.drag(dbForY(e.position.y)); }
void LevelHistory::mouseUp(const juce::MouseEvent&) { if (dragging_) line_.end(); dragging_ = false; }

// ------------------------------------------------------------------------------------------------ vectorscope
Vectorscope::Vectorscope(LyricoreProcessor& p) : proc_(p) {
    l_.resize(1024); r_.resize(1024);
    setTooltip("Stereo image of the output: up = centre (mono), sideways = width. Correlation: +1 mono, 0 wide, below 0 out of phase.");
    startTimerHz(30);
}
void Vectorscope::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setColour(theme::panel);
    g.fillRoundedRectangle(r, 6.f);
    auto sq = r.reduced(8).withTrimmedBottom(18);
    sq = sq.withSizeKeepingCentre(std::min(sq.getWidth(), sq.getHeight()), std::min(sq.getWidth(), sq.getHeight()));
    g.setColour(theme::panelEdge);
    g.drawLine(sq.getCentreX(), sq.getY(), sq.getCentreX(), sq.getBottom());
    g.drawLine(sq.getX(), sq.getCentreY(), sq.getRight(), sq.getCentreY());
    if (proc_.tapOut().latest(l_.data(), r_.data(), int(l_.size()))) {
        double lr = 0, ll = 0, rr = 0;
        g.setColour(theme::good.withAlpha(0.5f));
        for (size_t i = 0; i < l_.size(); ++i) {
            const float m = (l_[i] + r_[i]) * 0.7071f, s = (l_[i] - r_[i]) * 0.7071f;
            const float x = sq.getCentreX() + juce::jlimit(-1.f, 1.f, s) * sq.getWidth() * 0.5f;
            const float y = sq.getCentreY() - juce::jlimit(-1.f, 1.f, m) * sq.getHeight() * 0.5f;
            g.fillRect(x, y, 1.5f, 1.5f);
            lr += l_[i] * r_[i]; ll += l_[i] * l_[i]; rr += r_[i] * r_[i];
        }
        corr_ = (ll > 1e-9 && rr > 1e-9) ? float(lr / std::sqrt(ll * rr)) : 1.f;
    }
    auto bar = r.reduced(8).removeFromBottom(12);
    g.setColour(theme::panelEdge);
    g.fillRect(bar);
    g.setColour(corr_ < 0 ? theme::hot : theme::good);
    const float cx = bar.getCentreX(), x = cx + bar.getWidth() * 0.5f * corr_;
    g.fillRect(juce::Rectangle<float>(std::min(cx, x), bar.getY(), std::fabs(x - cx), bar.getHeight()));
    g.setColour(theme::text);
    g.setFont(juce::FontOptions(10.f));
    g.drawText("correlation " + juce::String(corr_, 2), bar, juce::Justification::centred);
}

// ------------------------------------------------------------------------------------------------ page
VisualPage::VisualPage(std::vector<std::unique_ptr<juce::Component>> displays, std::unique_ptr<SectionsPage> sections, int h)
    : displays_(std::move(displays)), sections_(std::move(sections)), h_(h) {
    for (auto& d : displays_) addAndMakeVisible(*d);
    addAndMakeVisible(*sections_);
}
void VisualPage::resized() {
    auto r = getLocalBounds().reduced(8, 6);
    auto top = r.removeFromTop(std::min(h_, r.getHeight() / 2));
    const int n = int(displays_.size());
    if (n == 1) displays_[0]->setBounds(top);
    else {
        // first display takes the larger share; the rest share the remainder
        auto first = top.removeFromLeft(top.getWidth() * 3 / 5);
        displays_[0]->setBounds(first.withTrimmedRight(6));
        for (int i = 1; i < n; ++i) displays_[size_t(i)]->setBounds(top.removeFromLeft(top.getWidth() / (n - i)).withTrimmedRight(i < n - 1 ? 6 : 0));
    }
    r.removeFromTop(6);
    sections_->setBounds(r);
}

} // namespace lyricore::desktop
