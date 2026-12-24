// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include "Meters.h"

namespace lyricore::desktop {

namespace {
constexpr float kFloorDb = -60.f;
float toY(float db) { return juce::jlimit(0.f, 1.f, (db - kFloorDb) / -kFloorDb); }
} // namespace

MeterPanel::MeterPanel(engine::Engine& e) : engine_(e) {
    startTimerHz(30);
    setTooltip("Click a level meter to clear its clip light.");
}

void MeterPanel::drawLevel(juce::Graphics& g, juce::Rectangle<float> r, const dsp::MeterReading& m, const juce::String& label) {
    g.setColour(theme::muted);
    g.setFont(juce::FontOptions(11.f));
    g.drawText(label, r.removeFromBottom(16.f), juce::Justification::centred);
    auto clip = r.removeFromTop(8.f).reduced(2.f, 0.f);
    g.setColour(m.clipped ? theme::hot : theme::panelEdge);
    g.fillRoundedRectangle(clip, 2.f);
    r.removeFromTop(3.f);
    g.setColour(theme::panelEdge);
    g.fillRoundedRectangle(r, 3.f);
    const float rms = toY(m.rmsDb), peak = toY(m.peakDb), hold = toY(m.holdDb);
    auto rr = r.withTop(r.getBottom() - r.getHeight() * rms);
    g.setColour(theme::good.withAlpha(0.9f));
    g.fillRoundedRectangle(rr, 3.f);
    auto pr = r.withTop(r.getBottom() - r.getHeight() * peak);
    g.setColour(theme::good.withAlpha(0.35f));
    g.fillRoundedRectangle(pr, 3.f);
    g.setColour(m.holdDb > -0.5f ? theme::hot : theme::text);
    const float hy = r.getBottom() - r.getHeight() * hold;
    g.fillRect(r.getX(), hy - 1.f, r.getWidth(), 2.f);
    g.setColour(theme::text);
    g.setFont(juce::FontOptions(10.5f));
    g.drawText(m.peakDb <= kFloorDb ? juce::String("-inf") : juce::String(m.holdDb, 1), r.withHeight(14.f).translated(0, -14.f - 8.f),
               juce::Justification::centred);
}

void MeterPanel::drawGr(juce::Graphics& g, juce::Rectangle<float> r, float grDb, const juce::String& label) {
    g.setColour(theme::muted);
    g.setFont(juce::FontOptions(11.f));
    g.drawText(label, r.removeFromBottom(16.f), juce::Justification::centred);
    r.removeFromTop(11.f);
    g.setColour(theme::panelEdge);
    g.fillRoundedRectangle(r, 3.f);
    const float frac = juce::jlimit(0.f, 1.f, -grDb / 20.f);   // 0..20 dB, drawn from the top
    g.setColour(theme::warn);
    g.fillRoundedRectangle(r.withHeight(r.getHeight() * frac), 3.f);
    g.setColour(theme::text);
    g.setFont(juce::FontOptions(10.5f));
    g.drawText(juce::String(grDb, 1), r.withHeight(14.f).translated(0, -14.f), juce::Justification::centred);
}

void MeterPanel::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(8.f);
    g.setColour(theme::panel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 8.f);
    auto& m = engine_.meters();
    auto top = r.removeFromTop(r.getHeight() * 0.62f);
    const float w = top.getWidth() / 2.f;
    drawLevel(g, top.removeFromLeft(w).reduced(6.f, 14.f), m.input.read(), "IN");
    drawLevel(g, top.reduced(6.f, 14.f), m.output.read(), "OUT");
    auto grRow = r.removeFromTop(r.getHeight() * 0.72f);
    const float gw = grRow.getWidth() / 4.f;
    drawGr(g, grRow.removeFromLeft(gw).reduced(3.f, 4.f), m.fet.read(), "FET");
    drawGr(g, grRow.removeFromLeft(gw).reduced(3.f, 4.f), m.opto.read(), "OPTO");
    drawGr(g, grRow.removeFromLeft(gw).reduced(3.f, 4.f), m.deEsser.read(), "DE-S");
    drawGr(g, grRow.reduced(3.f, 4.f), m.limiter.read(), "LIM");
    g.setColour(theme::muted);
    g.setFont(juce::FontOptions(11.5f));
    g.drawText("Auto In " + juce::String(engine_.autoInputDb(), 1) + " dB", r.removeFromTop(r.getHeight() / 2.f), juce::Justification::centred);
    g.drawText("Rider " + juce::String(engine_.riderGainDb(), 1) + " dB   Floor " + juce::String(engine_.floorGuardDb(), 1) + " dB",
               r, juce::Justification::centred);
}

void MeterPanel::mouseDown(const juce::MouseEvent&) {
    engine_.meters().input.resetClip();
    engine_.meters().output.resetClip();
}

void PitchReadout::paint(juce::Graphics& g) {
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    auto r = getLocalBounds().toFloat();
    g.setColour(theme::panel);
    g.fillRoundedRectangle(r, 8.f);
    const float hz = engine_.pitchDetectedHz(), note = engine_.pitchTargetNote(), cents = engine_.pitchCorrectionCents();
    r.reduce(10.f, 6.f);
    g.setFont(juce::FontOptions(26.f, juce::Font::bold));
    g.setColour(hz > 0.f ? theme::text : theme::muted);
    juce::String noteText = "--";
    if (hz > 0.f && note > 0.f) {
        const int n = int(std::lround(note));
        noteText = juce::String(names[((n % 12) + 12) % 12]) + juce::String(n / 12 - 1);
    }
    g.drawText(noteText, r.removeFromLeft(80.f), juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(12.f));
    g.setColour(theme::muted);
    g.drawText(hz > 0.f ? juce::String(hz, 1) + " Hz" : juce::String("no pitch"), r.removeFromTop(16.f), juce::Justification::centredLeft);
    // correction needle: -50..+50 cents
    auto bar = r.removeFromTop(14.f).reduced(0.f, 3.f);
    g.setColour(theme::panelEdge);
    g.fillRoundedRectangle(bar, 3.f);
    g.setColour(theme::muted);
    g.fillRect(bar.getCentreX() - 0.5f, bar.getY() - 2.f, 1.f, bar.getHeight() + 4.f);
    if (hz > 0.f) {
        const float x = bar.getCentreX() + juce::jlimit(-1.f, 1.f, cents / 50.f) * bar.getWidth() / 2.f;
        g.setColour(theme::accent2);
        g.fillRoundedRectangle(juce::Rectangle<float>(std::min(x, bar.getCentreX()), bar.getY(),
                                                      std::abs(x - bar.getCentreX()) + 1.f, bar.getHeight()), 3.f);
    }
    g.setColour(theme::muted);
    g.drawText(hz > 0.f ? "correction " + juce::String(juce::roundToInt(cents)) + " ct" : juce::String("correction off or no voice"),
               r, juce::Justification::centredLeft);
}

} // namespace lyricore::desktop
