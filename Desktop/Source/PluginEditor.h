// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#pragma once

#include "PluginProcessor.h"
#include "ui/Controls.h"
#include "ui/Meters.h"
#include "ui/MorphWheel.h"
#include "ui/Theme.h"
#include "ui/Visuals.h"

namespace lyricore::desktop {

// Preset browser: menu by category, previous / next, "(edited)" once a setting is changed.
class PresetBar final : public juce::Component, private juce::Timer {
public:
    explicit PresetBar(LyricoreProcessor& p);
    ~PresetBar() override { stopTimer(); }
    void resized() override;
    void paint(juce::Graphics&) override;
    void showMenu();
    void saveAs();

private:
    void timerCallback() override { repaint(); }
    LyricoreProcessor& proc_;
    juce::TextButton prev_ { "<" }, next_ { ">" }, name_;
};

class MainPage final : public juce::Component {
public:
    explicit MainPage(LyricoreProcessor& p);
    void resized() override;
    void paint(juce::Graphics&) override;
    MorphWheel& wheel() noexcept { return wheel_; }

private:
    LyricoreProcessor& proc_;
    MorphWheel wheel_;
    PitchReadout pitch_;
    std::vector<std::unique_ptr<ParamControl>> pitchControls_, toneControls_, morphControls_;
    juce::TextButton saveSlot_ { "Save position..." };
};

class LyricoreEditor final : public juce::AudioProcessorEditor {
public:
    explicit LyricoreEditor(LyricoreProcessor&);
    ~LyricoreEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

    juce::TabbedComponent& tabs() noexcept { return tabs_; }   // for tests
    MainPage& mainPage() noexcept { return *main_; }

private:
    LyricoreProcessor& proc_;
    theme::LookAndFeel lnf_;
    juce::TooltipWindow tooltips_ { this, 600 };
    PresetBar presetBar_;
    std::unique_ptr<ParamControl> mode_, bypass_, gainMatch_, oversample_;
    juce::Label latency_;
    juce::TabbedComponent tabs_ { juce::TabbedButtonBar::TabsAtTop };
    MainPage* main_ = nullptr;
    MeterPanel meters_;
    juce::HyperlinkButton support_ { juce::String::fromUTF8("\xe2\x98\x95 Support Lyricore"), juce::URL("https://buymeacoffee.com/gcda3rd") };
    struct LatencyTimer final : juce::Timer {
        std::function<void()> fn;
        void timerCallback() override { fn(); }
    } latencyTimer_;
};

} // namespace lyricore::desktop
