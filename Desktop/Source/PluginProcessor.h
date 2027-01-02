// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Desktop edition (VST3 / AU / Standalone). Holds no DSP: it runs the shared engine, exposes its
// parameters to the host, reports latency, routes MIDI notes to the pitch engine's MIDI guide, saves
// and restores sessions, and offers the factory presets as host programs.
#pragma once
#include <functional>

#include <cstddef>
#include <juce_audio_processors/juce_audio_processors.h>

#include "AnalyserTap.h"
#include "LyricoreParameter.h"
#include "lyricore/engine/Engine.h"

#include <memory>
#include <vector>

namespace lyricore::desktop {

class LyricoreProcessor final : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::Timer {
public:
    LyricoreProcessor();
    ~LyricoreProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    using juce::AudioProcessor::processBlock;          // keep the double-precision overloads visible
    using juce::AudioProcessor::processBlockBypassed;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    // The plugin's own Bypass (latency-aligned crossfade) is the host's bypass switch.
    juce::AudioProcessorParameter* getBypassParameter() const override { return params_[size_t(params::Bypass)]; }
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Lyricore"; }
    bool acceptsMidi() const override { return true; }    // MIDI guide for pitch correction
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 12.0; }   // longest reverb/delay tail

    // factory presets as host programs
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentPreset_; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // for the editor (message thread)
    engine::Engine& engine() noexcept { return *engine_; }
    // Set by a host that has a note editor (Roomtune Studio Suite): the Pitch page's "Note editor" button calls it.
    std::function<void()> openNoteEditor;
    // Roomtune: the song's key (Key and Scale follow it while Follow Key is on), and whether the track is being
    // recorded or monitored live (Lyricore then runs in Tracking mode's low latency, the Best engine paused). Message thread.
    void setHostKey(int root, bool minor);
    void setHostLive(bool live) { engine_->setHostLive(live); }
    // Signal taps for the visual displays: before and after the vocal chain.
    const AnalyserTap& tapIn() const noexcept { return tapIn_; }
    const AnalyserTap& tapOut() const noexcept { return tapOut_; }
    LyricoreParameter& param(params::ParamId id) noexcept { return *params_[size_t(id)]; }
    void loadPreset(int index);                     // also tells the host about every changed value
    int currentPreset() const noexcept { return currentPreset_; }
    bool presetEdited() const;

    // Your own presets: every setting (and the morph positions) saved as a file in Documents/Lyricore/Presets, listed
    // under "My presets". Works the same in any host. Message thread only.
    static juce::File userPresetFolder();
    static juce::Array<juce::File> userPresets();          // sorted by name
    bool saveUserPreset(const juce::String& name);         // replaces one with the same name
    bool loadUserPreset(const juce::File&);
    bool deleteUserPreset(const juce::File&);
    bool renameUserPreset(const juce::File&, const juce::String& newName);
    const juce::String& userPresetName() const noexcept { return userName_; }   // "" = a factory preset is loaded
    bool userPresetEdited() const;
    void syncParametersToHost();                    // pushes engine-written values to host + UI

    // Display settings for the visual EQ (zoom, analyser speed and tilt, peak hold). Saved with the session; they
    // only change how things are drawn, never the sound. Message thread only.
    struct ViewPrefs { int eqRangeDb = 12; int speed = 1; float tilt = 0.f; bool peakHold = true; bool showSpectrum = true; };
    ViewPrefs& viewPrefs() noexcept { return view_; }

    // state as XML (used by save/restore and tests)
    std::unique_ptr<juce::XmlElement> stateToXml() const;
    void stateFromXml(const juce::XmlElement& xml);

private:
    void handleAsyncUpdate() override;   // latency changes reported on the message thread
    void timerCallback() override;

    std::unique_ptr<engine::Engine> engine_;
    AnalyserTap tapIn_, tapOut_;
    std::vector<LyricoreParameter*> params_;   // owned by AudioProcessor
    std::atomic<int> engineLatency_ { 0 };
    int currentPreset_ = 0;
    juce::String userName_;                    // the user preset loaded, if any
    std::vector<float> userValues_;            // its settings, to tell when they've been changed
    ViewPrefs view_;
    juce::AudioBuffer<float> bypassDelay_;     // keeps bypass sample-aligned with the reported latency
    int bypassWrite_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LyricoreProcessor)
};

} // namespace lyricore::desktop
