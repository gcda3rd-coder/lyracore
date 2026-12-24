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

// Log-frequency spectrum of the newest samples of a tap, smoothed for display (fast rise, slow fall).
class SpectrumAnalyser {
public:
    explicit SpectrumAnalyser(int fftOrder = 12);
    // Updates and returns the smoothed magnitude (dBFS) at `points` log-spaced frequencies 20 Hz .. 20 kHz.
    const std::vector<float>& update(const AnalyserTap& tap, double sampleRate, int points, float dtSeconds);

private:
    int n_;
    dsp::Fft fft_;
    std::vector<float> window_, re_, im_, l_, r_, smoothed_;
};

// The visual EQ: 20 Hz - 20 kHz, +/-24 dB. Nodes: low cut, bands 1-4, high cut (6 handles), dynamic EQ 1-2
// (dashed, show their live gain) and the de-esser's two bands (shaded, show their live reduction).
class EqGraph final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer {
public:
    explicit EqGraph(LyricoreProcessor& p);
    ~EqGraph() override { stopTimer(); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    // geometry (public for tests)
    float xForFreq(float f) const;
    float freqForX(float x) const;
    float yForDb(float db) const;
    float dbForY(float y) const;
    float curveDbAt(float freq) const;   // total static EQ response (low/high cut + 4 bands) at freq

    struct Node {
        juce::String name;
        PBind freq, gain, q, type, enable;   // gain / q / type may be unset
        juce::Colour colour;
        int kind = 0;   // 0 band, 1 low cut, 2 high cut, 3 dynamic EQ, 4 de-esser
    };
    std::vector<Node>& nodes() noexcept { return nodes_; }

private:
    void timerCallback() override;
    int hit(juce::Point<float>) const;
    juce::Point<float> nodePos(const Node&) const;
    double sr() const;
    LyricoreProcessor& proc_;
    std::vector<Node> nodes_;
    SpectrumAnalyser specIn_, specOut_;
    std::vector<float> in_, out_;
    int drag_ = -1, hover_ = -1;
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
    float inNow_ = -120.f;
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
