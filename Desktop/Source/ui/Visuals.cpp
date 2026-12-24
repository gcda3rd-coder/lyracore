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
constexpr float kMinF = 20.f, kMaxF = 20000.f;
constexpr int kHist = 240;   // history points (30 per second -> 8 s)

float peakDb(const AnalyserTap& tap, int n) {
    std::vector<float> l(static_cast<size_t>(n), 0.f), r(static_cast<size_t>(n), 0.f);
    if (!tap.latest(l.data(), r.data(), n)) return -120.f;
    float pk = 0.f;
    for (int i = 0; i < n; ++i) pk = std::max(pk, std::max(std::fabs(l[size_t(i)]), std::fabs(r[size_t(i)])));
    return pk > 1e-6f ? 20.f * std::log10(pk) : -120.f;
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
namespace {
constexpr int kSizes[3] = { 16384, 4096, 2048 };
constexpr float kSplitLo = 320.f, kSplitHi = 2500.f;   // which FFT size reads which part of the range
}

SpectrumAnalyser::SpectrumAnalyser() {
    for (int i = 0; i < 3; ++i) {
        auto& r = res_[size_t(i)];
        r.n = kSizes[i];
        r.fft.prepare(r.n);
        r.window.resize(size_t(r.n));
        for (int k = 0; k < r.n; ++k)
            r.window[size_t(k)] = 0.5f - 0.5f * std::cos(2.f * juce::MathConstants<float>::pi * float(k) / float(r.n - 1));
        r.re.resize(size_t(r.n)); r.im.resize(size_t(r.n)); r.power.resize(size_t(r.n / 2 + 1));
    }
    l_.resize(size_t(kSizes[0])); r_.resize(size_t(kSizes[0]));
}

float SpectrumAnalyser::frequencyAt(int k, int points) noexcept {
    return kMinF * std::pow(kMaxF / kMinF, float(k) / float(std::max(1, points - 1)));
}

void SpectrumAnalyser::transform(Res& r, const float* L, const float* R, int available) {
    const int off = available - r.n;   // the newest r.n samples
    for (int i = 0; i < r.n; ++i) {
        r.re[size_t(i)] = 0.5f * (L[off + i] + R[off + i]) * r.window[size_t(i)];
        r.im[size_t(i)] = 0.f;
    }
    r.fft.forward(r.re.data(), r.im.data());
    const float norm = 4.f / float(r.n);   // Hann coherent gain 0.5, one-sided: full-scale sine -> amplitude 1
    for (int b = 0; b <= r.n / 2; ++b) {
        const float a = std::sqrt(r.re[size_t(b)] * r.re[size_t(b)] + r.im[size_t(b)] * r.im[size_t(b)]) * norm;
        r.power[size_t(b)] = a * a;
    }
}

float SpectrumAnalyser::readAt(double sr, float f, float fLo, float fHi) const {
    const auto& r = res_[f < kSplitLo ? 0 : f < kSplitHi ? 1 : 2];
    const double binHz = sr / double(r.n);
    const int last = r.n / 2;
    const double bLo = fLo / binHz, bHi = fHi / binHz;
    if (bHi - bLo < 1.0) {   // narrower than a bin: straight interpolation in dB (never overshoots); the exact
        // peaks are placed afterwards in analyse()
        const double x = juce::jlimit(1.0, double(last - 1), double(f) / binHz);
        const int b = int(x);
        const float t = float(x - b);
        const float d0 = 10.f * std::log10(std::max(r.power[size_t(b)], 1e-14f));
        const float d1 = 10.f * std::log10(std::max(r.power[size_t(b + 1)], 1e-14f));
        return d0 + (d1 - d0) * t;
    } else {                 // wider than a bin: the loudest bin, so a narrow peak is never averaged away
        const int b0 = juce::jlimit(1, last, int(std::ceil(bLo))), b1 = juce::jlimit(b0, last, int(std::floor(bHi)));
        float pw = 0.f;
        for (int b = b0; b <= b1; ++b) pw = std::max(pw, r.power[size_t(b)]);
        return pw > 1e-14f ? 10.f * std::log10(pw) : -140.f;
    }
}

std::vector<float> SpectrumAnalyser::analyse(const float* L, const float* R, double sr, int points) {
    for (auto& r : res_) transform(r, L, R, kSizes[0]);
    std::vector<float> out(static_cast<size_t>(points), 0.f);
    const float step = std::pow(kMaxF / kMinF, 0.5f / float(std::max(1, points - 1)));
    for (int k = 0; k < points; ++k) {
        const float f = frequencyAt(k, points);
        out[size_t(k)] = readAt(sr, f, f / step, f * step);
    }
    // exact peaks: where points are finer than the bins, each local maximum is placed at its true frequency and
    // level (parabola through the bin and its neighbours, the standard estimate for a Hann window)
    const float lnSpan = std::log(kMaxF / kMinF);
    for (int ri = 0; ri < 3; ++ri) {
        const auto& r = res_[size_t(ri)];
        const float fLo = ri == 0 ? kMinF : ri == 1 ? kSplitLo : kSplitHi, fHi = ri == 0 ? kSplitLo : ri == 1 ? kSplitHi : kMaxF;
        const double binHz = sr / double(r.n);
        auto dB = [&](int b) { return 10.f * std::log10(std::max(r.power[size_t(b)], 1e-14f)); };
        const int b0 = std::max(2, int(fLo / binHz)), b1 = std::min(r.n / 2 - 2, int(fHi / binHz) + 1);
        for (int b = b0; b <= b1; ++b) {
            if (!(r.power[size_t(b)] > r.power[size_t(b - 1)] && r.power[size_t(b)] >= r.power[size_t(b + 1)])) continue;
            const float ym = dB(b - 1), y0 = dB(b), yp = dB(b + 1), den = ym - 2.f * y0 + yp;
            const float delta = den < -1e-6f ? juce::jlimit(-0.5f, 0.5f, 0.5f * (ym - yp) / den) : 0.f;
            const float fp = float((b + delta) * binHz);
            if (fp < fLo || fp >= fHi) continue;
            const float level = y0 - 0.25f * (ym - yp) * delta;
            const float pos = float(points - 1) * std::log(fp / kMinF) / lnSpan;
            const int k = int(std::lround(pos));
            if (k < 0 || k >= points) continue;
            const float ptHz = fp * (step * step - 1.f);   // spacing of the points here
            if (ptHz >= float(binHz)) continue;           // points coarser than bins: the max-of-bins already shows it
            out[size_t(k)] = std::max(out[size_t(k)], level);
        }
    }
    return out;
}

const std::vector<float>& SpectrumAnalyser::update(const AnalyserTap& tap, double sr, int points, float dt) {
    if (int(smoothed_.size()) != points) {
        smoothed_.assign(size_t(points), -120.f);
        out_.assign(size_t(points), -120.f);
        peak_.assign(size_t(points), -120.f);
        peakAge_.assign(size_t(points), 0.f);
    }
    static constexpr float kAttack[3] = { 0.f, 0.02f, 0.25f }, kRelease[3] = { 0.12f, 0.4f, 1.2f };
    const int sp = int(speed_);
    const bool have = sr > 0 && tap.latest(l_.data(), r_.data(), kSizes[0]);
    std::vector<float> now;
    if (have) now = analyse(l_.data(), r_.data(), sr, points);
    for (int k = 0; k < points; ++k) {
        float& s = smoothed_[size_t(k)];
        const float db = have ? now[size_t(k)] : -140.f;
        const float tau = db > s ? kAttack[sp] : kRelease[sp];
        s = tau <= 0.f ? db : s + (db - s) * (1.f - std::exp(-dt / tau));
        s = std::max(s, -140.f);
        const float f = frequencyAt(k, points);
        const float v = s + tilt_ * std::log2(f / 1000.f);
        out_[size_t(k)] = v;
        float& pk = peak_[size_t(k)];
        float& age = peakAge_[size_t(k)];
        if (v >= pk) { pk = v; age = 0.f; }
        else if ((age += dt) > 1.5f) pk = std::max(v, pk - 12.f * dt);   // hold 1.5 s, then fall 12 dB/s
    }
    return out_;
}

// ------------------------------------------------------------------------------------------------ EQ graph
namespace {
juce::String freqText(float f) {
    if (f >= 1000.f) return juce::String(f / 1000.f, f >= 10000.f ? 1 : 2) + " kHz";
    return juce::String(f, f < 100.f ? 1 : 0) + " Hz";
}
// "G7 +12c": the nearest note (A4 = 440 Hz) and how far off it is, in cents
juce::String noteText(float f) {
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const float midi = 69.f + 12.f * std::log2(std::max(f, 1.f) / 440.f);
    const int n = int(std::lround(midi));
    const int cents = int(std::lround((midi - float(n)) * 100.f));
    juce::String t = juce::String(names[((n % 12) + 12) % 12]) + juce::String(n / 12 - 1);
    if (cents != 0) t << (cents > 0 ? " +" : " ") << cents << "c";
    return t;
}
float parseFreq(juce::String s) {
    s = s.trim().toLowerCase().removeCharacters(" hz");
    float mult = 1.f;
    if (s.endsWithChar('k')) { mult = 1000.f; s = s.dropLastCharacters(1); }
    return s.getFloatValue() * mult;
}
} // namespace

// ------------------------------------------------------------------------------------------------ EQ graph
EqGraph::EqGraph(LyricoreProcessor& p) : proc_(p) {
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
    setTooltip("Drag a point: frequency and gain (Shift or Ctrl: fine). Alt + drag up/down: width (Q). Alt + click: "
               "reset. Double-click: type exact values. Click a point, then arrow keys to nudge it (Shift: bigger "
               "steps), + / - for width. Mouse wheel: width. Right-click a band: shape.");
    setWantsKeyboardFocus(true);
    applyViewPrefs();
    startTimerHz(60);
}

void EqGraph::applyViewPrefs() {
    const auto& v = proc_.viewPrefs();
    for (auto* s : { &specIn_, &specOut_ }) {
        s->setSpeed(SpectrumAnalyser::Speed(v.speed));
        s->setTilt(v.tilt);
    }
}

void EqGraph::setRangeDb(int db) {
    proc_.viewPrefs().eqRangeDb = (db == 3 || db == 6 || db == 12 || db == 24) ? db : 12;
    curveKey_.clear();
    repaint();
}

double EqGraph::sr() const { return proc_.getSampleRate() > 0 ? proc_.getSampleRate() : 48000.0; }

float EqGraph::xForFreq(float f) const {
    return float(getWidth()) * std::log(std::max(f, kMinF) / kMinF) / std::log(kMaxF / kMinF);
}
float EqGraph::freqForX(float x) const {
    return kMinF * std::pow(kMaxF / kMinF, juce::jlimit(0.f, 1.f, x / float(std::max(1, getWidth()))));
}
float EqGraph::yForDb(float db) const { return float(getHeight()) * 0.5f * (1.f - db / rangeDb()); }
float EqGraph::dbForY(float y) const { return rangeDb() * (1.f - 2.f * y / float(std::max(1, getHeight()))); }

float EqGraph::bandDbAt(int node, float freq) const {
    using dsp::FilterType;
    static constexpr FilterType kTypes[4] = { FilterType::Bell, FilterType::LowShelf, FilterType::HighShelf, FilterType::Notch };
    const auto& n = nodes_[size_t(node)];
    const double fs = sr();
    if (n.kind == 1 || n.kind == 2) {
        if (n.kind == 2 && n.freq.get() >= 19900.f) return 0.f;
        dsp::ButterworthCascade c;
        c.setup(n.kind == 1, (int(n.type.get() + 0.5f) + 1) * 2, fs, n.freq.get());
        return float(20.0 * std::log10(std::max(c.magnitude(freq, fs), 1e-6)));
    }
    const auto t = kTypes[int(n.type.get() + 0.5f) & 3];
    const float gain = n.gain.get();
    if (t != FilterType::Notch && std::fabs(gain) <= 0.005f) return 0.f;
    const double m = dsp::svfMagnitude(dsp::SvfCoeffs::make(t, fs, n.freq.get(), n.q.get(), gain), freq, fs);
    return float(20.0 * std::log10(std::max(m, 1e-6)));
}

float EqGraph::curveDbAt(float freq) const {
    if (eqOn_.get() < 0.5f) return 0.f;
    float db = bandDbAt(0, freq) + bandDbAt(kHighCut, freq);
    for (int b = 1; b <= kBandsShown; ++b) db += bandDbAt(b, freq);
    return std::max(db, -120.f);
}

juce::Point<float> EqGraph::nodePos(const Node& n) const {
    const float x = xForFreq(n.freq.get());
    const float R = rangeDb();
    switch (n.kind) {
        case 0: {
            const int t = int(n.type.get() + 0.5f);
            return { x, yForDb(juce::jlimit(-R, R, t == 3 ? -R * 0.8f : n.gain.get())) };
        }
        case 1: case 2: return { x, yForDb(juce::jlimit(-R, R, curveDbAt(n.freq.get()))) };
        case 3: return { x, yForDb(juce::jlimit(-R, R, n.gain.get())) };
        default: return { x, float(getHeight()) - 16.f };
    }
}

void EqGraph::layoutChips() {
    chips_.clear();
    auto& v = proc_.viewPrefs();
    float x = 6.f;
    auto add = [&](juce::String label, std::function<bool()> on, std::function<void()> click) {
        const float w = 9.f + 6.5f * float(label.length());
        chips_.push_back({ label, { x, 5.f, w, 17.f }, std::move(on), std::move(click) });
        x += w + 3.f;
    };
    for (int db : { 3, 6, 12, 24 })
        add(juce::String::fromUTF8("\xc2\xb1") + juce::String(db), [&v, db] { return v.eqRangeDb == db; }, [this, db] { setRangeDb(db); });
    x += 8.f;
    const char* speeds[] = { "Fast", "Med", "Slow" };
    for (int s = 0; s < 3; ++s)
        add(speeds[s], [&v, s] { return v.speed == s; }, [this, &v, s] { v.speed = s; applyViewPrefs(); });
    x += 8.f;
    for (float t : { 0.f, 3.f, 4.5f })
        add(t == 0.f ? "Flat" : "Tilt " + juce::String(t, t == 4.5f ? 1 : 0), [&v, t] { return v.tilt == t; },
            [this, &v, t] { v.tilt = t; applyViewPrefs(); });
    x += 8.f;
    add("Peak", [&v] { return v.peakHold; }, [&v] { v.peakHold = !v.peakHold; });
    add("Spectrum", [&v] { return v.showSpectrum; }, [&v] { v.showSpectrum = !v.showSpectrum; });
}

void EqGraph::timerCallback() {
    const auto& v = proc_.viewPrefs();
    if (v.showSpectrum) {
        const int pts = std::max(64, getWidth());   // one point per pixel
        in_ = specIn_.update(proc_.tapIn(), sr(), pts, 1.f / 60.f);
        out_ = specOut_.update(proc_.tapOut(), sr(), pts, 1.f / 60.f);
    }
    repaint();
}

void EqGraph::rebuildCurves() {
    // everything the static curves depend on: only rebuilt when one of them changes
    juce::String key;
    key << getWidth() << "x" << getHeight() << "r" << rangeDb() << "e" << eqOn_.get();
    for (int i = 0; i <= kHighCut; ++i) {
        const auto& n = nodes_[size_t(i)];
        key << "|" << n.freq.get() << "," << n.gain.get() << "," << n.q.get() << "," << n.type.get();
    }
    if (key == curveKey_) return;
    curveKey_ = key;
    const int W = std::max(1, getWidth());
    const float R = rangeDb();
    curve_.clear(); fill_.clear();
    bandFills_.assign(size_t(kBandsShown + 2), juce::Path());
    std::vector<float> fx(size_t(W + 1));
    for (int x = 0; x <= W; ++x) fx[size_t(x)] = freqForX(float(x));
    const float y0 = yForDb(0);
    for (int x = 0; x <= W; ++x) {
        const float y = yForDb(juce::jlimit(-R * 1.05f, R * 1.05f, curveDbAt(fx[size_t(x)])));
        if (x == 0) { curve_.startNewSubPath(0, y); fill_.startNewSubPath(0, y0); }
        else curve_.lineTo(float(x), y);
        fill_.lineTo(float(x), y);
    }
    fill_.lineTo(float(W), y0); fill_.closeSubPath();
    if (eqOn_.get() < 0.5f) return;
    // each band's own shape, shaded in its colour
    for (int b = 0; b <= kHighCut; ++b) {
        const auto& n = nodes_[size_t(b)];
        if (n.kind == 0 && std::fabs(n.gain.get()) <= 0.005f && int(n.type.get() + 0.5f) != 3) continue;
        if (n.kind == 2 && n.freq.get() >= 19900.f) continue;
        auto& p = bandFills_[size_t(b)];
        p.startNewSubPath(0, y0);
        for (int x = 0; x <= W; ++x)
            p.lineTo(float(x), yForDb(juce::jlimit(-R * 1.05f, R * 1.05f, bandDbAt(b, fx[size_t(x)]))));
        p.lineTo(float(W), y0); p.closeSubPath();
    }
}

juce::String EqGraph::describe(const Node& n) const {
    juce::String t = (n.kind == 0 ? "Band " + n.name : n.name) + "  " + freqText(n.freq.get()) + "  (" + noteText(n.freq.get()) + ")";
    if (n.kind == 0 || n.kind == 3) t += "  " + juce::String(n.gain.get() > 0 ? "+" : "") + juce::String(n.gain.get(), 1) + " dB";
    if (n.q.p) t += "  Q " + juce::String(n.q.get(), 2);
    if (n.type.p) t += "  " + n.type.p->getText(n.type.p->getValue(), 32);
    return t;
}

void EqGraph::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    const float R = rangeDb();
    const auto& v = proc_.viewPrefs();
    // grid: every decade line with labels, the 2-9 lines faint; dB lines at a step that suits the zoom
    g.setColour(theme::panel);
    g.fillRoundedRectangle(r, 6.f);
    g.setFont(juce::FontOptions(10.f));
    for (float dec : { 10.f, 100.f, 1000.f, 10000.f })
        for (int m = 1; m <= 9; ++m) {
            const float f = dec * float(m);
            if (f < kMinF || f > kMaxF) continue;
            const float x = xForFreq(f);
            const bool major = m == 1 || m == 2 || m == 5;
            g.setColour(theme::panelEdge.withAlpha(major ? 0.65f : 0.25f));
            g.drawVerticalLine(int(x), r.getY(), r.getBottom());
            if (major && f >= 20.f) {
                g.setColour(theme::muted);
                g.drawText(f >= 1000.f ? juce::String(int(f / 1000.f)) + "k" : juce::String(int(f)),
                           juce::Rectangle<float>(x + 2, r.getBottom() - 14, 30, 12), juce::Justification::left);
            }
        }
    const float step = R >= 24.f ? 6.f : R >= 12.f ? 3.f : R >= 6.f ? 2.f : 1.f;
    for (float db = -R; db <= R + 0.01f; db += step) {
        const float y = yForDb(db);
        g.setColour(std::fabs(db) < 0.01f ? theme::muted.withAlpha(0.7f) : theme::panelEdge.withAlpha(0.5f));
        g.drawHorizontalLine(int(y), r.getX(), r.getRight());
        g.setColour(theme::muted);
        g.drawText((db > 0 ? "+" : "") + juce::String(db, 0), juce::Rectangle<float>(r.getRight() - 30, y - 12, 27, 12),
                   juce::Justification::right);
    }
    // spectra: -96..0 dBFS over the full height (input faint line, output filled, peak hold dotted)
    if (v.showSpectrum) {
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
        if (v.peakHold) {
            juce::Path pk = specPath(specOut_.peaks(), false), dotted;
            const float dash[] = { 2.f, 3.f };
            juce::PathStrokeType(1.f).createDashedStroke(dotted, pk, dash, 2);
            g.setColour(theme::accent.withAlpha(0.45f));
            g.fillPath(dotted);
        }
    }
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
                g.drawText(juce::String(red, 1) + " dB", juce::Rectangle<float>(x0 + 4, r.getY() + 26, 70, 14), juce::Justification::left);
            }
        }
    }
    // each band's own shape, then the total curve
    rebuildCurves();
    const bool on = eqOn_.get() > 0.5f;
    for (size_t b = 0; b < bandFills_.size(); ++b) {
        if (bandFills_[b].isEmpty()) continue;
        const bool focus = int(b) == hover_ || int(b) == drag_ || int(b) == selected_;
        g.setColour(nodes_[b].colour.withAlpha(focus ? 0.22f : 0.09f));
        g.fillPath(bandFills_[b]);
    }
    g.setColour(theme::accent.withAlpha(on ? 0.10f : 0.04f));
    g.fillPath(fill_);
    g.setColour(on ? theme::text : theme::muted);
    g.strokePath(curve_, juce::PathStrokeType(2.f));
    // dynamic EQ bands: their live gain, dashed
    const int W = getWidth();
    if (deqOn_.get() > 0.5f) {
        for (int b = 0; b < 2; ++b) {
            const auto& n = nodes_[size_t(kDyn + b)];
            const float live = proc_.engine().dynEqGainDb(b);
            juce::Path dp;
            for (int x = 0; x <= W; x += 2) {
                const double m = dsp::svfMagnitude(dsp::SvfCoeffs::make(dsp::FilterType::Bell, sr(), n.freq.get(), n.q.get(), live),
                                                   freqForX(float(x)), sr());
                const float y = yForDb(juce::jlimit(-R, R, float(20.0 * std::log10(std::max(m, 1e-6)))));
                if (x == 0) dp.startNewSubPath(0, y); else dp.lineTo(float(x), y);
            }
            g.setColour(n.colour.withAlpha(0.9f));
            juce::Path dashed;
            const float dash[] = { 5.f, 4.f };
            juce::PathStrokeType(1.5f).createDashedStroke(dashed, dp, dash, 2);
            g.fillPath(dashed);
            if (std::fabs(live) > 0.05f) {
                g.setFont(juce::FontOptions(10.f, juce::Font::bold));
                g.drawText(juce::String(live, 1) + " dB", juce::Rectangle<float>(xForFreq(n.freq.get()) - 30, yForDb(juce::jlimit(-R, R, live)) - 22, 60, 12),
                           juce::Justification::centred);
            }
        }
    }
    // nodes
    for (size_t i = 0; i < nodes_.size(); ++i) {
        const auto& n = nodes_[i];
        if (n.enable.get() < 0.5f) continue;
        if (n.kind == 2 && n.freq.get() >= 19900.f) continue;   // high cut off
        const auto pos = nodePos(n);
        const bool focus = int(i) == hover_ || int(i) == drag_;
        const float rad = focus ? 9.f : 7.f;
        g.setColour(n.colour.withAlpha(n.kind >= 3 ? 0.55f : 0.9f));
        g.fillEllipse(pos.x - rad, pos.y - rad, 2 * rad, 2 * rad);
        if (int(i) == selected_) {   // selected (keyboard target): ring
            g.setColour(theme::text);
            g.drawEllipse(pos.x - rad - 3, pos.y - rad - 3, 2 * rad + 6, 2 * rad + 6, 1.5f);
        }
        g.setColour(theme::background);
        g.setFont(juce::FontOptions(10.f, juce::Font::bold));
        g.drawText(n.kind == 0 ? n.name : n.kind == 1 ? "L" : n.kind == 2 ? "H" : n.kind == 3 ? "D" : "S",
                   juce::Rectangle<float>(pos.x - rad, pos.y - rad, 2 * rad, 2 * rad), juce::Justification::centred);
    }
    // read-out: the hovered / dragged / selected point in a box beside it; otherwise what's under the cursor
    const int show = drag_ >= 0 ? drag_ : hover_ >= 0 ? hover_ : selected_;
    g.setFont(juce::FontOptions(12.f));
    if (show >= 0 && nodes_[size_t(show)].enable.get() > 0.5f) {
        const auto& n = nodes_[size_t(show)];
        const juce::String t = describe(n);
        const auto pos = nodePos(n);
        const float w = 14.f + 6.6f * float(t.length()), h = 20.f;
        float bx = pos.x + 14.f, by = pos.y - h - 10.f;
        if (bx + w > r.getRight() - 4) bx = pos.x - 14.f - w;
        if (by < 26.f) by = pos.y + 14.f;
        const juce::Rectangle<float> box(juce::jmax(4.f, bx), by, w, h);
        g.setColour(theme::background.withAlpha(0.92f));
        g.fillRoundedRectangle(box, 5.f);
        g.setColour(n.colour);
        g.drawRoundedRectangle(box, 5.f, 1.f);
        g.setColour(theme::text);
        g.drawText(t, box.reduced(7, 0), juce::Justification::centredLeft);
        if (drag_ >= 0) {
            g.setColour(theme::muted);
            g.setFont(juce::FontOptions(10.5f));
            g.drawText(altDrag_ ? "width (Q)" : "Shift/Ctrl: fine", box.translated(0, h + 2).withHeight(13), juce::Justification::centredLeft);
        }
    } else if (cursorX_ >= 0 && cursorY_ > 26.f) {
        const float f = freqForX(cursorX_);
        juce::String t = freqText(f) + "  " + noteText(f) + "   EQ " + juce::String(curveDbAt(f), 1) + " dB";
        if (v.showSpectrum && !out_.empty()) {
            const int k = juce::jlimit(0, int(out_.size()) - 1, int(std::lround(cursorX_ / std::max(1.f, r.getWidth()) * float(out_.size() - 1))));
            t << "   level " << juce::String(out_[size_t(k)], 1) << " dB";
        }
        g.setColour(theme::muted.withAlpha(0.5f));
        g.drawVerticalLine(int(cursorX_), r.getY() + 24, r.getBottom());
        g.setColour(theme::text.withAlpha(0.85f));
        g.drawText(t, getLocalBounds().removeFromTop(22).withTrimmedLeft(int(chips_.empty() ? 40.f : chips_.back().r.getRight() + 12.f)).reduced(6, 4),
                   juce::Justification::centredRight);
    }
    // the view chips (zoom, analyser speed, tilt, peak hold, spectrum on/off)
    if (chips_.empty()) layoutChips();
    g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    for (auto& c : chips_) {
        const bool o = c.on();
        g.setColour(o ? theme::accent.withAlpha(0.85f) : theme::background.withAlpha(0.7f));
        g.fillRoundedRectangle(c.r, 4.f);
        g.setColour(o ? theme::background : theme::muted);
        g.drawText(c.label, c.r, juce::Justification::centred);
    }
}

int EqGraph::hit(juce::Point<float> pt) const {
    int best = -1;
    float bestD = 14.f;
    for (size_t i = 0; i < nodes_.size(); ++i) {
        if (nodes_[i].enable.get() < 0.5f) continue;
        if (nodes_[i].kind == 2 && nodes_[i].freq.get() >= 19900.f) continue;
        const float d = nodePos(nodes_[i]).getDistanceFrom(pt);
        if (d < bestD) { bestD = d; best = int(i); }
    }
    return best;
}

void EqGraph::mouseMove(const juce::MouseEvent& e) {
    const int h = hit(e.position);
    cursorX_ = e.position.x; cursorY_ = e.position.y;
    if (h != hover_) hover_ = h;
    repaint();
}

void EqGraph::mouseExit(const juce::MouseEvent&) {
    hover_ = -1; cursorX_ = cursorY_ = -1.f;
    repaint();
}

void EqGraph::mouseDown(const juce::MouseEvent& e) {
    for (auto& c : chips_)
        if (c.r.contains(e.position)) { c.click(); curveKey_.clear(); repaint(); drag_ = -1; return; }
    grabKeyboardFocus();
    drag_ = hit(e.position);
    moved_ = false;
    if (drag_ < 0) { selected_ = -1; repaint(); return; }
    selected_ = drag_;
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
    altDrag_ = e.mods.isAltDown();
    dragStart_ = e.position;
    startFreq_ = n.freq.get();
    startGain_ = n.gain.p ? n.gain.get() : 0.f;
    startQ_ = n.q.p ? n.q.get() : 1.f;
    if (altDrag_) { if (n.q.p) n.q.begin(); return; }
    n.freq.begin();
    if (n.gain.p && (n.kind == 0 || n.kind == 3)) n.gain.begin();
}

void EqGraph::mouseDrag(const juce::MouseEvent& e) {
    if (drag_ < 0) return;
    auto& n = nodes_[size_t(drag_)];
    const auto d = e.position - dragStart_;
    if (std::abs(d.x) + std::abs(d.y) > 2.f) moved_ = true;
    const float k = (e.mods.isShiftDown() || e.mods.isCtrlDown() || e.mods.isCommandDown()) ? kFine : 1.f;
    if (altDrag_) {   // width: up = narrower (higher Q), 100 px = x4
        if (n.q.p) n.q.drag(startQ_ * std::pow(4.f, -d.y * k / 100.f));
    } else {
        // relative to where the drag started, so the point never jumps to the cursor; fine mode scales the move
        const float octPerPx = std::log2(kMaxF / kMinF) / float(std::max(1, getWidth()));
        n.freq.drag(startFreq_ * std::pow(2.f, d.x * k * octPerPx));
        if (n.gain.p && (n.kind == 0 || n.kind == 3)) {
            const float dbPerPx = 2.f * rangeDb() / float(std::max(1, getHeight()));
            n.gain.drag(startGain_ - d.y * k * dbPerPx);
        }
    }
    cursorX_ = -1.f;
    repaint();
}

void EqGraph::mouseUp(const juce::MouseEvent&) {
    if (drag_ >= 0) {
        auto& n = nodes_[size_t(drag_)];
        if (altDrag_) {
            if (n.q.p) n.q.end();
            if (!moved_) {   // Alt + click: back to the default
                n.freq.reset();
                if (n.gain.p) n.gain.reset();
                if (n.q.p) n.q.reset();
            }
        } else {
            n.freq.end();
            if (n.gain.p && (n.kind == 0 || n.kind == 3)) n.gain.end();
        }
    }
    drag_ = -1;
    altDrag_ = false;
    repaint();
}

void EqGraph::mouseDoubleClick(const juce::MouseEvent& e) {
    const int h = hit(e.position);
    if (h >= 0) openEditor(h);
}

void EqGraph::openEditor(int node) {
    auto& n = nodes_[size_t(node)];
    auto* w = new juce::AlertWindow((n.kind == 0 ? "Band " + n.name : n.name) + ": exact values", "",
                                    juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor("f", freqText(n.freq.get()), "Frequency (e.g. 3200, 3.2k)");
    if (n.gain.p && (n.kind == 0 || n.kind == 3)) w->addTextEditor("g", juce::String(n.gain.get(), 1), "Gain (dB)");
    if (n.q.p) w->addTextEditor("q", juce::String(n.q.get(), 2), "Width (Q)");
    w->addButton("Set", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<EqGraph> self(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([self, w, node](int r) {
        if (r != 1 || self == nullptr) return;
        auto& nd = self->nodes()[size_t(node)];
        const float f = parseFreq(w->getTextEditorContents("f"));
        if (f > 0.f) nd.freq.set(f);
        if (auto* ge = w->getTextEditor("g")) if (ge->getText().trim().isNotEmpty()) nd.gain.set(ge->getText().getFloatValue());
        if (auto* qe = w->getTextEditor("q")) { const float q = qe->getText().getFloatValue(); if (q > 0.f) nd.q.set(q); }
        self->repaint();
    }), true);
}

void EqGraph::nudge(int node, float octaves, float db, float qFactor) {
    if (node < 0 || node >= int(nodes_.size())) return;
    auto& n = nodes_[size_t(node)];
    if (octaves != 0.f) n.freq.set(n.freq.get() * std::pow(2.f, octaves));
    if (db != 0.f && n.gain.p && (n.kind == 0 || n.kind == 3)) n.gain.set(n.gain.get() + db);
    if (qFactor != 1.f && n.q.p) n.q.set(n.q.get() * qFactor);
    repaint();
}

bool EqGraph::keyPressed(const juce::KeyPress& k) {
    if (selected_ < 0) return false;
    const bool big = k.getModifiers().isShiftDown();
    const int c = k.getKeyCode();
    if (c == juce::KeyPress::leftKey)  { nudge(selected_, big ? -1.f / 3.f : -1.f / 48.f, 0, 1); return true; }   // 1/48 octave = a quarter semitone
    if (c == juce::KeyPress::rightKey) { nudge(selected_, big ? 1.f / 3.f : 1.f / 48.f, 0, 1); return true; }
    if (c == juce::KeyPress::upKey)    { nudge(selected_, 0, big ? 1.f : 0.1f, 1); return true; }
    if (c == juce::KeyPress::downKey)  { nudge(selected_, 0, big ? -1.f : -0.1f, 1); return true; }
    const auto ch = k.getTextCharacter();
    if (ch == '+' || ch == '=') { nudge(selected_, 0, 0, big ? 1.25f : 1.05f); return true; }
    if (ch == '-' || ch == '_') { nudge(selected_, 0, 0, big ? 0.8f : 1.f / 1.05f); return true; }
    if (c == juce::KeyPress::escapeKey) { selected_ = -1; repaint(); return true; }
    return false;
}

void EqGraph::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const int h = hit(e.position);
    if (h < 0 || !nodes_[size_t(h)].q.p) return;
    auto& q = nodes_[size_t(h)].q;
    const bool fine = e.mods.isShiftDown() || e.mods.isCtrlDown();
    q.set(q.get() * std::pow(1.25f, w.deltaY * (fine ? 0.8f : 4.f)));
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
    for (float d = -54.f; d <= 6.f; d += 6.f) {   // 6 dB grid, labelled every 12
        const bool major = std::fmod(-d, 12.f) < 0.01f;
        g.setColour(theme::panelEdge.withAlpha(major ? 0.9f : 0.35f));
        g.drawVerticalLine(int(px(d)), ca.getY(), ca.getBottom());
        g.drawHorizontalLine(int(py(d)), ca.getX(), ca.getRight());
        if (major && d < 0.f) {
            g.setColour(theme::muted);
            g.setFont(juce::FontOptions(9.5f));
            g.drawText(juce::String(int(d)), juce::Rectangle<float>(px(d) - 14, ca.getBottom() - 12, 28, 11), juce::Justification::centred);
        }
    }
    g.setColour(theme::muted.withAlpha(0.5f));
    g.drawLine(px(lo), py(lo), px(hi), py(hi), 1.f);   // 1:1
    juce::Path p;
    for (float d = lo; d <= hi + 0.001f; d += 0.1f) {   // 0.1 dB steps: the knee is drawn exactly
        const float y = py(outputDb(d));
        if (d < lo + 0.05f) p.startNewSubPath(px(d), y); else p.lineTo(px(d), y);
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
    g.drawText("Threshold " + juce::String(t, 1) + " dB  ·  " + juce::String(ratio(), ratio() < 10.f ? 1 : 0) + ":1"
               + (inNow_ > lo ? "  ·  in " + juce::String(inNow_, 1) + " dB" : juce::String()),
               ca.withHeight(16).translated(4, 2), juce::Justification::left);
    if (hoverIn_ > lo && hoverIn_ < hi) {   // what the curve does to a level, exactly
        const float o = outputDb(hoverIn_);
        g.setColour(theme::text.withAlpha(0.35f));
        g.drawVerticalLine(int(px(hoverIn_)), ca.getY(), ca.getBottom());
        g.setColour(theme::text);
        g.fillEllipse(px(hoverIn_) - 3, py(o) - 3, 6, 6);
        const juce::String txt = "in " + juce::String(hoverIn_, 1) + " dB  ->  out " + juce::String(o, 1) + " dB  (" +
                                 juce::String(o - hoverIn_ > 0 ? "+" : "") + juce::String(o - hoverIn_, 1) + ")";
        g.setFont(juce::FontOptions(11.f));
        g.drawText(txt, ca.withHeight(16).translated(4, 18), juce::Justification::left);
    }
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

void CompGraph::mouseMove(const juce::MouseEvent& e) {
    const auto ca = curveArea();
    hoverIn_ = ca.contains(e.position) ? -60.f + 66.f * (e.position.x - ca.getX()) / std::max(1.f, ca.getWidth()) : -1000.f;
    repaint();
}

void CompGraph::mouseExit(const juce::MouseEvent&) { hoverIn_ = -1000.f; repaint(); }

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
