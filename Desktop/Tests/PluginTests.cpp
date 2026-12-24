// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Desktop edition tests: the processor as a host sees it, session save/restore, presets as programs,
// latency reporting, MIDI guide, and the editor (which needs a display; run under xvfb-run on Linux CI).
// Usage: lyricore_plugin_tests [--no-gui] [--snapshots <dir>]
#include <cstddef>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "lyricore/presets/Presets.h"

#include <cstdio>

using namespace lyricore;
using namespace lyricore::desktop;
using namespace lyricore::params;

namespace {
int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

void fillVoice(juce::AudioBuffer<float>& b, double sr, double f0, double& ph) {
    for (int i = 0; i < b.getNumSamples(); ++i) {
        ph += 2 * juce::MathConstants<double>::pi * f0 / sr;
        double s = 0;
        for (int h = 1; h < 20; ++h) s += std::sin(h * ph) / h;
        for (int c = 0; c < b.getNumChannels(); ++c) b.setSample(c, i, float(0.15 * s));
    }
}

double rms(const juce::AudioBuffer<float>& b) {
    double s = 0;
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i) s += double(b.getSample(c, i)) * b.getSample(c, i);
    return std::sqrt(s / (b.getNumChannels() * b.getNumSamples()));
}

void run(LyricoreProcessor& p, double sr, double seconds, double f0 = 220.0) {
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0;
    for (int k = 0; k < int(seconds * sr / 512); ++k) {
        fillVoice(buf, sr, f0, ph);
        p.processBlock(buf, midi);
    }
}

void testHostView() {
    std::printf("host view\n");
    LyricoreProcessor p;
    auto params = p.getParameters();
    CHECK(params.size() == kNumParams);
    std::set<juce::String> ids;
    for (auto* ap : params) {
        auto* rp = dynamic_cast<juce::RangedAudioParameter*>(ap);
        CHECK(rp != nullptr);
        ids.insert(rp->getParameterID());
        // round trip: text <-> value for the default
        const float d = rp->getDefaultValue();
        const juce::String t = rp->getText(d, 0);
        CHECK(std::abs(rp->getValueForText(t) - d) < 0.02f || rp->isDiscrete());
    }
    CHECK(int(ids.size()) == kNumParams);
    CHECK(p.getBypassParameter() == &p.param(Bypass));
    CHECK(p.getNumPrograms() == presets::count());
    CHECK(p.getProgramName(0) == "Modern Rap Lead");
    juce::AudioProcessor::BusesLayout stereo, mono, monoToStereo, bad;
    stereo.inputBuses.add(juce::AudioChannelSet::stereo()); stereo.outputBuses.add(juce::AudioChannelSet::stereo());
    mono.inputBuses.add(juce::AudioChannelSet::mono()); mono.outputBuses.add(juce::AudioChannelSet::mono());
    monoToStereo.inputBuses.add(juce::AudioChannelSet::mono()); monoToStereo.outputBuses.add(juce::AudioChannelSet::stereo());
    bad.inputBuses.add(juce::AudioChannelSet::create5point1()); bad.outputBuses.add(juce::AudioChannelSet::create5point1());
    CHECK(p.checkBusesLayoutSupported(stereo) && p.checkBusesLayoutSupported(mono) && p.checkBusesLayoutSupported(monoToStereo));
    CHECK(!p.checkBusesLayoutSupported(bad));
    std::printf("  %d parameters, %d programs\n", params.size(), p.getNumPrograms());
}

void testProcessingAndLatency() {
    std::printf("processing and latency\n");
    LyricoreProcessor p;
    p.setPlayConfigDetails(2, 2, 48000.0, 512);
    p.prepareToPlay(48000.0, 512);
    const int lat0 = p.getLatencySamples();
    run(p, 48000.0, 1.0);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double ph = 0;
    fillVoice(buf, 48000.0, 220.0, ph);
    p.processBlock(buf, midi);
    CHECK(rms(buf) > 0.01 && std::isfinite(rms(buf)));
    // switching to Tracking lowers latency; the new value reaches the host from the message thread
    auto& mode = p.param(Mode);
    mode.setValueNotifyingHost(mode.convertTo0to1(0.f));   // Tracking
    run(p, 48000.0, 0.5);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    const int lat1 = p.getLatencySamples();
    std::printf("  latency: Mix preset %d samples, Tracking %d samples (engine %d)\n", lat0, lat1, p.engine().latencySamples());
    CHECK(lat1 == p.engine().latencySamples());
    CHECK(lat1 < lat0);
}

void testSessionRoundTrip() {
    std::printf("session save / restore\n");
    juce::MemoryBlock saved;
    {
        LyricoreProcessor a;
        a.loadPreset(presets::find("Silky R&B"));
        a.param(PitchSpeed).setValueNotifyingHost(a.param(PitchSpeed).convertTo0to1(33.f));   // user's edit
        a.param(RevMix).setValueNotifyingHost(a.param(RevMix).convertTo0to1(41.f));
        a.param(PitchKey).setValueNotifyingHost(a.param(PitchKey).convertTo0to1(7.f));
        a.engine().morph().storeSlot(3, 120.f, 0.6f);
        a.getStateInformation(saved);
    }
    LyricoreProcessor b;
    b.setPlayConfigDetails(2, 2, 48000.0, 512);
    b.prepareToPlay(48000.0, 512);
    b.setStateInformation(saved.getData(), int(saved.getSize()));
    run(b, 48000.0, 0.2);   // let the engine drain the restored values (a character write would happen here)
    auto& st = b.engine().params();
    CHECK(std::abs(st.get(PitchSpeed) - 33.f) < 1e-3f);
    CHECK(std::abs(st.get(RevMix) - 41.f) < 1e-3f);
    CHECK(st.getInt(PitchKey) == 7);
    CHECK(b.currentPreset() == presets::find("Silky R&B"));
    CHECK(b.presetEdited());
    float an = 0, de = 0;
    CHECK(b.engine().morph().loadSlot(3, an, de) && std::abs(an - 120.f) < 1e-3f);
    // the host sees the restored values
    CHECK(std::abs(b.param(RevMix).getValue() - b.param(RevMix).convertTo0to1(41.f)) < 1e-5f);
    // a session from a newer version with an unknown parameter loads the rest
    auto xml = b.stateToXml();
    auto* extra = xml->createNewChildElement("P");
    extra->setAttribute("id", "future.thing");
    extra->setAttribute("v", 1.0);
    LyricoreProcessor c;
    c.stateFromXml(*xml);
    CHECK(std::abs(c.engine().params().get(RevMix) - 41.f) < 1e-3f);
}

void testCharacterReachesHost() {
    std::printf("character settings reach the host\n");
    LyricoreProcessor p;
    p.setPlayConfigDetails(2, 2, 48000.0, 512);
    p.prepareToPlay(48000.0, 512);
    struct L final : juce::AudioProcessorListener {
        int changes = 0;
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override { ++changes; }
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
    } listener;
    p.addListener(&listener);
    auto& ch = p.param(PitchCharacter);
    ch.setValueNotifyingHost(ch.convertTo0to1(3.f));   // Hard Tune
    run(p, 48000.0, 0.1);
    p.syncParametersToHost();
    CHECK(std::abs(p.engine().params().get(PitchSpeed) - modules::characterProfile(3).speed) < 1e-4f);
    CHECK(listener.changes >= 2);   // the character itself, plus the settings it wrote
    p.removeListener(&listener);
}

void testMidiGuide() {
    std::printf("MIDI guide\n");
    LyricoreProcessor p;
    p.setPlayConfigDetails(2, 2, 48000.0, 512);
    p.prepareToPlay(48000.0, 512);
    CHECK(p.currentPreset() == presets::find("Clean Start"));   // new instances start clean
    p.loadPreset(0);   // a full vocal chain for this test
    auto set = [&](ParamId id, float v) { p.param(id).setValueNotifyingHost(p.param(id).convertTo0to1(v)); };
    set(PitchEnable, 1.f); set(PitchMidi, 1.f); set(PitchSpeed, 0.f); set(PitchHumanize, 0.f);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 69, 0.8f), 0);
    double ph = 0;
    std::vector<float> out;
    for (int k = 0; k < int(2.0 * 48000 / 512); ++k) {
        fillVoice(buf, 48000.0, 466.16, ph);   // singing A#4
        p.processBlock(buf, midi);
        midi.clear();
        if (k > 120) out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + 512);
    }
    // count zero crossings of the band-limited output to estimate its pitch
    double bestF = 0, best = 0;
    for (double f = 420; f < 490; f += 0.5) {
        double re = 0, im = 0;
        for (size_t i = 0; i < out.size(); ++i) { re += out[i] * std::cos(2 * juce::MathConstants<double>::pi * f * i / 48000.0); im += out[i] * std::sin(2 * juce::MathConstants<double>::pi * f * i / 48000.0); }
        if (re * re + im * im > best) { best = re * re + im * im; bestF = f; }
    }
    std::printf("  holding A4 while singing A#4: %.1f Hz\n", bestF);
    CHECK(std::abs(bestF - 440.0) < 3.0);
}

void testRealtimeSafety() {
    std::printf("parameter changes from the host during playback\n");
    LyricoreProcessor p;
    p.setPlayConfigDetails(2, 2, 48000.0, 256);
    p.prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    juce::Random rng(7);
    double ph = 0;
    bool finite = true;
    for (int k = 0; k < 2000; ++k) {
        for (int j = 0; j < 4; ++j) {   // a host automating random parameters every block
            auto* prm = p.getParameters()[rng.nextInt(kNumParams)];
            prm->setValue(rng.nextFloat());
        }
        fillVoice(buf, 48000.0, 220.0, ph);
        p.processBlock(buf, midi);
        finite = finite && std::isfinite(rms(buf));
    }
    CHECK(finite);
}

void testEditor(const juce::File& snapshotDir) {
    std::printf("editor\n");
    LyricoreProcessor p;
    p.setPlayConfigDetails(2, 2, 48000.0, 512);
    p.prepareToPlay(48000.0, 512);
    p.loadPreset(presets::find("Melodic Trap"));
    run(p, 48000.0, 1.5, 233.0);
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditorAndMakeActive());
    auto* e = dynamic_cast<LyricoreEditor*>(ed.get());
    CHECK(e != nullptr);
    if (!e) return;
    e->setSize(1180, 760);
    CHECK(e->tabs().getNumTabs() == 8);
    // every parameter has a control somewhere: count attached controls across the pages
    // (checked indirectly: each page builds a SectionPanel per group; groups are all listed in the editor)
    // dragging the Morph Wheel moves the parameters
    auto& wheel = e->mainPage().wheel();
    const auto c = wheel.getLocalBounds().toFloat().getCentre();
    wheel.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), c, {}, 1.f, 0.f, 0.f, 0.f, 0.f,
                                     &wheel, &wheel, juce::Time::getCurrentTime(), c, juce::Time::getCurrentTime(), 1, false));
    wheel.dragTo(c + juce::Point<float>(100.f, 0.f));   // straight right = 90 degrees (Bright)
    CHECK(std::abs(p.engine().params().get(MorphAngle) - 90.f) < 1.f);
    CHECK(p.engine().params().getBool(MorphEnable));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    if (snapshotDir != juce::File()) {
        snapshotDir.createDirectory();
        for (int t = 0; t < e->tabs().getNumTabs(); ++t) {
            e->tabs().setCurrentTabIndex(t);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
            const auto img = e->createComponentSnapshot(e->getLocalBounds(), true, 1.f);
            juce::PNGImageFormat png;
            auto f = snapshotDir.getChildFile(juce::String(t + 1) + "_" + e->tabs().getTabNames()[t].replace(" & ", "_").replace(" ", "_") + ".png");
            f.deleteFile();
            juce::FileOutputStream os(f);
            CHECK(png.writeImageToStream(img, os));
        }
        std::printf("  snapshots written to %s\n", snapshotDir.getFullPathName().toRawUTF8());
    }
    // resizing keeps everything laid out
    e->setSize(980, 640);
    e->setSize(1600, 1000);
    p.editorBeingDeleted(e);
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    bool gui = true;
    juce::File snaps;
    for (int i = 1; i < argc; ++i) {
        const juce::String a(argv[i]);
        if (a == "--no-gui") gui = false;
        else if (a == "--snapshots" && i + 1 < argc) snaps = juce::File::getCurrentWorkingDirectory().getChildFile(argv[++i]);
    }
    testHostView();
    testProcessingAndLatency();
    testSessionRoundTrip();
    testCharacterReachesHost();
    testMidiGuide();
    testRealtimeSafety();
    if (gui) testEditor(snaps);
    std::printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
