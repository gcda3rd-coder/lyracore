// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Visual displays: interactive EQ graph (live spectrum, draggable bands, dynamic EQ and de-esser bands),
// compressor transfer curves with gain-reduction history, saturation curve, gate / limiter level history and a
// stereo vectorscope. Every curve is computed from the same functions the DSP uses, so what you see is what
// you hear. All of them edit the plugin's own parameters (with host automation gestures).
#pragma once

#include <cstddef>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../PluginProcessor.h"
#include "Controls.h"
#include "Theme.h"
#include "lyricore/dsp/Fft.h"

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace lyricore::desktop {

// Parameter helper used by the displays: real value in / out, with automation gestures.
struct PBind {
    LyricoreParameter* p = nullptr;
    float get() const;
    void set(float realValue);          // one-off change (begin / set / end gesture)
    void begin();
    void drag(float realValue);         // inside a gesture
    void end();
    void reset();                       // back to default
    float lo() const;
    float hi() const;
};

PBind bind(LyricoreProcessor& p, const char* id);

// Log-frequency spectrum of the newest samples of a tap, for display.
// Three FFT sizes are used so every part of the range is sharp without making the display sluggish: 16384 points
// below 320 Hz (about 3 Hz per bin at 48 kHz, so the low end isn't blocky), 4096 up to 2.5 kHz and 2048 above
// (faster response where detail is finer anyway). Each display point reads its frequency exactly: between bins it
// interpolates, across several bins it takes the loudest, so peaks are never smeared away. Hann window, scaled so
// a full-scale sine reads 0 dBFS.
class SpectrumAnalyser {
public:
    enum class Speed { Fast = 0, Medium = 1, Slow = 2 };
    SpectrumAnalyser();
    // Updates and returns the smoothed magnitude (dBFS, tilt applied) at `points` log-spaced frequencies from
    // 20 Hz to 20 kHz (point k is at frequencyAt(k, points)).
    const std::vector<float>& update(const AnalyserTap& tap, double sampleRate, int points, float dtSeconds);
    const std::vector<float>& peaks() const noexcept { return peak_; }     // peak-hold line (same points)
    void setSpeed(Speed s) noexcept { speed_ = s; }
    void setTilt(float dbPerOctave) noexcept { tilt_ = dbPerOctave; }       // 0, 3 or 4.5, pivot at 1 kHz
    static float frequencyAt(int k, int points) noexcept;
    // One analysis without smoothing (tests): dBFS at each point.
    std::vector<float> analyse(const float* L, const float* R, double sampleRate, int points);

private:
    struct Res {
        int n = 0;
        dsp::Fft fft;
        std::vector<float> window, re, im, power;
    };
    void transform(Res& r, const float* L, const float* R, int available);
    float readAt(double sr, float f, float fLo, float fHi) const;
    std::array<Res, 3> res_;
    std::vector<float> l_, r_, smoothed_, out_, peak_, peakAge_;
    Speed speed_ = Speed::Medium;
    float tilt_ = 0.f;
};

// The visual EQ: 20 Hz - 20 kHz, zoomable to +/-3, 6, 12 or 24 dB. Nodes: low cut, bands 1-6, high cut, dynamic
// EQ 1-2 (dashed, show their live gain) and the de-esser's two bands (shaded, show their live reduction).
// Precise control: Shift or Ctrl drag = fine (1/10 speed); Alt + drag up/down = width (Q); Alt + click = reset;
// double-click = type exact values; click a band then arrow keys to nudge it (Shift = bigger steps), +/- for Q.
class EqGraph final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer {
public:
    explicit EqGraph(LyricoreProcessor& p);
    ~EqGraph() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed(const juce::KeyPress&) override;

    // geometry (public for tests)
    float xForFreq(float f) const;
    float freqForX(float x) const;
    float yForDb(float db) const;
    float dbForY(float y) const;
    float curveDbAt(float freq) const;   // total static EQ response (low/high cut + 6 bands) at freq
    float bandDbAt(int node, float freq) const;   // one band's own response
    float rangeDb() const noexcept { return float(proc_.viewPrefs().eqRangeDb); }
    void setRangeDb(int db);
    int selected() const noexcept { return selected_; }
    void select(int node) { selected_ = node; repaint(); }
    // value nudges used by the keyboard (public for tests): octaves, dB, Q factor
    void nudge(int node, float octaves, float db, float qFactor);
    // drags in "fine" mode move this much of the mouse distance
    static constexpr float kFine = 0.1f;

    struct Node {
        juce::String name;
        PBind freq, gain, q, type, enable;   // gain / q / type may be unset
        juce::Colour colour;
        int kind = 0;   // 0 band, 1 low cut, 2 high cut, 3 dynamic EQ, 4 de-esser
    };
    std::vector<Node>& nodes() noexcept { return nodes_; }
    SpectrumAnalyser& analyserOut() noexcept { return specOut_; }

private:
    struct Chip { juce::String label; juce::Rectangle<float> r; std::function<bool()> on; std::function<void()> click; };
    void timerCallback() override;
    int hit(juce::Point<float>) const;
    juce::Point<float> nodePos(const Node&) const;
    double sr() const;
    void layoutChips();
    void rebuildCurves();
    void openEditor(int node);
    juce::String describe(const Node& n) const;
    void applyViewPrefs();
    LyricoreProcessor& proc_;
    std::vector<Node> nodes_;
    SpectrumAnalyser specIn_, specOut_;
    std::vector<float> in_, out_;
    std::vector<Chip> chips_;
    int drag_ = -1, hover_ = -1, selected_ = -1;
    bool altDrag_ = false, moved_ = false;
    juce::Point<float> dragStart_;
    float startFreq_ = 0.f, startGain_ = 0.f, startQ_ = 1.f;
    float cursorX_ = -1.f, cursorY_ = -1.f;
    // cached curves (rebuilt only when a value or the size changes)
    juce::Path curve_, fill_;
    std::vector<juce::Path> bandFills_;
    juce::String curveKey_;
    PBind eqOn_, deqOn_, dssOn_;
};

// Compressor display: static transfer curve (input -> output, threshold handle draggable = Amount), the live
// input level on the curve, and a scrolling history of input level and gain reduction.
class CompGraph final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer {
public:
    enum class Kind { Fet, Opto };
    CompGraph(LyricoreProcessor& p, Kind k);
    ~CompGraph() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    float thresholdDb() const;
    float ratio() const;
    float knee() const;
    float outputDb(float inDb) const;   // static curve incl. makeup / output gain

private:
    void timerCallback() override;
    juce::Rectangle<float> curveArea() const;
    LyricoreProcessor& proc_;
    Kind kind_;
    PBind amount_, ratioSel_, outGain_, inGain_, mode_;
    std::vector<float> histIn_, histGr_;
    float inNow_ = -120.f, hoverIn_ = -1000.f;
    bool dragging_ = false;
};

// Saturation transfer curve (the module's own shaper) at the current type and drive, with the live peak.
class SatCurve final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer {
public:
    explicit SatCurve(LyricoreProcessor& p);
    ~SatCurve() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    LyricoreProcessor& proc_;
    PBind type_, drive_;
    float peak_ = 0.f;
    float dragStartY_ = 0.f, dragStartDrive_ = 0.f;
};

// Scrolling level history with a draggable threshold line, used for the noise gate (input level vs gate
// threshold) and the output limiter (output level vs ceiling, with the limiter's gain reduction).
class LevelHistory final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer {
public:
    enum class Kind { Gate, Limiter };
    LevelHistory(LyricoreProcessor& p, Kind k);
    ~LevelHistory() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    float yForDb(float db) const;
    float dbForY(float y) const;
    LyricoreProcessor& proc_;
    Kind kind_;
    PBind line_;
    std::vector<float> level_, gr_;
    bool dragging_ = false;
};

// Stereo vectorscope (mid up, side across) with a correlation meter.
class Vectorscope final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer {
public:
    explicit Vectorscope(LyricoreProcessor& p);
    ~Vectorscope() override { stopTimer(); }
    void paint(juce::Graphics&) override;

private:
    void timerCallback() override { repaint(); }
    LyricoreProcessor& proc_;
    std::vector<float> l_, r_;
    float corr_ = 1.f;
};

// A tab page: one or more displays on top, the page's section panels (knobs) underneath.
class VisualPage final : public juce::Component {
public:
    VisualPage(std::vector<std::unique_ptr<juce::Component>> displays, std::unique_ptr<SectionsPage> sections,
               int displayHeight = 250);
    void resized() override;
    juce::Component& display(size_t i) { return *displays_[i]; }

private:
    std::vector<std::unique_ptr<juce::Component>> displays_;
    std::unique_ptr<SectionsPage> sections_;
    int h_;
};

} // namespace lyricore::desktop
