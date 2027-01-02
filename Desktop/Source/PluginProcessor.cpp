// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include <cstddef>
#include "PluginProcessor.h"

#include "PluginEditor.h"
#include "lyricore/presets/Presets.h"

namespace lyricore::desktop {

using namespace params;

LyricoreProcessor::LyricoreProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      engine_(std::make_unique<engine::Engine>()) {
    // Host parameters in groups, so automation menus are organised like the plugin.
    std::vector<std::unique_ptr<juce::AudioProcessorParameterGroup>> groups;
    for (int g = 0; g < int(Group::Count); ++g)
        groups.push_back(std::make_unique<juce::AudioProcessorParameterGroup>(
            juce::String("group") + juce::String(g), groupName(Group(g)), " | "));
    params_.resize(size_t(kNumParams), nullptr);
    for (int i = 0; i < kNumParams; ++i) {
        auto p = std::make_unique<LyricoreParameter>(engine_->params(), ParamId(i));
        params_[size_t(i)] = p.get();
        groups[size_t(kParams[i].group)]->addChild(std::move(p));
    }
    for (auto& g : groups) addParameterGroup(std::move(g));
    // a new instance starts from the neutral "Clean Start" preset (gentle filtering, de-essing and compression)
    const int clean = presets::find("Clean Start");
    currentPreset_ = clean >= 0 ? clean : 0;
    presets::apply(engine_->params(), currentPreset_);
    startTimerHz(15);
}

LyricoreProcessor::~LyricoreProcessor() { stopTimer(); cancelPendingUpdate(); }

bool LyricoreProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return in == out || (in == juce::AudioChannelSet::mono() && out == juce::AudioChannelSet::stereo());
}

void LyricoreProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    engine_->prepare(sampleRate, std::max(1, samplesPerBlock));
    engineLatency_.store(engine_->latencySamples());
    setLatencySamples(engine_->latencySamples());
    bypassDelay_.setSize(2, 1 << 17);   // > the largest possible latency (2.7 s at 192 kHz is far above it)
    bypassDelay_.clear();
    bypassWrite_ = 0;
}

void LyricoreProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    for (const auto m : midi) {
        const auto msg = m.getMessage();
        if (msg.isNoteOn()) engine_->midiNoteOn(msg.getNoteNumber());
        else if (msg.isNoteOff()) engine_->midiNoteOff(msg.getNoteNumber());
        else if (msg.isAllNotesOff() || msg.isAllSoundOff()) engine_->midiAllOff();
    }
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm()) engine_->setTempo(*bpm);

    const int inCh = getTotalNumInputChannels(), outCh = getTotalNumOutputChannels();
    if (inCh == 1 && outCh == 2) buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());   // mono in, stereo out
    const int ch = std::min(2, buffer.getNumChannels());
    const int ns = buffer.getNumSamples();
    tapIn_.push(buffer.getReadPointer(0), ch > 1 ? buffer.getReadPointer(1) : nullptr, ns);
    engine_->process(buffer.getArrayOfWritePointers(), ch, ns);
    tapOut_.push(buffer.getReadPointer(0), ch > 1 ? buffer.getReadPointer(1) : nullptr, ns);

    const int lat = engine_->latencySamples();
    if (lat != engineLatency_.load(std::memory_order_relaxed)) {
        engineLatency_.store(lat, std::memory_order_relaxed);
        triggerAsyncUpdate();
    }
}

void LyricoreProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    // Host bypass: the dry signal, delayed by the reported latency so tracks stay aligned.
    const int n = buffer.getNumSamples(), lat = getLatencySamples(), size = bypassDelay_.getNumSamples();
    for (int c = 0; c < std::min(2, buffer.getNumChannels()); ++c) {
        float* x = buffer.getWritePointer(c);
        float* d = bypassDelay_.getWritePointer(c);
        int w = bypassWrite_;
        for (int i = 0; i < n; ++i) {
            d[w] = x[i];
            x[i] = d[(w - lat + size) % size];
            w = (w + 1) % size;
        }
    }
    bypassWrite_ = (bypassWrite_ + n) % size;
}

void LyricoreProcessor::handleAsyncUpdate() { setLatencySamples(engineLatency_.load()); }

void LyricoreProcessor::timerCallback() { syncParametersToHost(); }

void LyricoreProcessor::syncParametersToHost() {
    for (auto* p : params_) p->syncFromState();
}

juce::AudioProcessorEditor* LyricoreProcessor::createEditor() { return new LyricoreEditor(*this); }

int LyricoreProcessor::getNumPrograms() { return presets::count(); }

void LyricoreProcessor::setCurrentProgram(int index) {
    if (index >= 0 && index < presets::count()) loadPreset(index);
}

const juce::String LyricoreProcessor::getProgramName(int index) {
    return index >= 0 && index < presets::count() ? juce::String(presets::get(index).name) : juce::String();
}

void LyricoreProcessor::loadPreset(int index) {
    presets::apply(engine_->params(), index);
    currentPreset_ = index;
    userName_.clear();
    syncParametersToHost();
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

bool LyricoreProcessor::presetEdited() const { return !presets::matches(engine_->params(), currentPreset_); }

juce::File LyricoreProcessor::userPresetFolder() {
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Lyricore").getChildFile("Presets");
}

juce::Array<juce::File> LyricoreProcessor::userPresets() {
    auto files = userPresetFolder().findChildFiles(juce::File::findFiles, false, "*.lyricore");
    std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b) {
        return a.getFileNameWithoutExtension().compareNatural(b.getFileNameWithoutExtension()) < 0; });
    return files;
}

namespace {
std::vector<float> valuesOf(const params::ParameterState& st) {
    std::vector<float> v;
    for (int i = 0; i < kNumParams; ++i) v.push_back(st.get(ParamId(i)));
    return v;
}
juce::String legalName(const juce::String& n) { return juce::File::createLegalFileName(n.trim()).substring(0, 64); }
} // namespace

bool LyricoreProcessor::saveUserPreset(const juce::String& name) {
    const auto n = legalName(name);
    if (n.isEmpty()) return false;
    auto xml = stateToXml();
    xml->setAttribute("userPreset", n);
    if (auto* v = xml->getChildByName("View")) xml->removeChildElement(v, true);   // how it's drawn isn't part of a preset
    auto dir = userPresetFolder();
    if (!dir.createDirectory()) return false;
    if (!xml->writeTo(dir.getChildFile(n + ".lyricore"))) return false;
    userName_ = n;
    userValues_ = valuesOf(engine_->params());
    return true;
}

bool LyricoreProcessor::loadUserPreset(const juce::File& f) {
    auto xml = juce::XmlDocument::parse(f);
    if (!xml || !xml->hasTagName("Lyricore")) return false;
    const auto keepView = view_;
    stateFromXml(*xml);
    view_ = keepView;
    userName_ = f.getFileNameWithoutExtension();
    userValues_ = valuesOf(engine_->params());
    syncParametersToHost();
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
    return true;
}

bool LyricoreProcessor::deleteUserPreset(const juce::File& f) {
    if (!f.isAChildOf(userPresetFolder()) || !f.moveToTrash()) return false;
    if (f.getFileNameWithoutExtension() == userName_) userName_.clear();
    return true;
}

bool LyricoreProcessor::renameUserPreset(const juce::File& f, const juce::String& newName) {
    const auto n = legalName(newName);
    if (n.isEmpty() || !f.isAChildOf(userPresetFolder())) return false;
    auto dest = f.getSiblingFile(n + ".lyricore");
    if (dest.exists() || !f.moveFileTo(dest)) return false;
    if (f.getFileNameWithoutExtension() == userName_) userName_ = n;
    return true;
}

bool LyricoreProcessor::userPresetEdited() const {
    return userName_.isNotEmpty() && valuesOf(engine_->params()) != userValues_;
}

std::unique_ptr<juce::XmlElement> LyricoreProcessor::stateToXml() const {
    auto xml = std::make_unique<juce::XmlElement>("Lyricore");
    xml->setAttribute("format", 1);
    xml->setAttribute("preset", presets::get(currentPreset_).name);
    if (userName_.isNotEmpty()) xml->setAttribute("user", userName_);
    auto& st = engine_->params();
    for (int i = 0; i < kNumParams; ++i) {
        auto* e = xml->createNewChildElement("P");
        e->setAttribute("id", kParams[i].id);
        e->setAttribute("v", double(st.get(ParamId(i))));
    }
    auto* order = xml->createNewChildElement("CustomOrder");
    juce::StringArray o;
    for (int v : engine_->customOrder()) o.add(juce::String(v));
    order->setAttribute("slots", o.joinIntoString(","));
    auto* view = xml->createNewChildElement("View");
    view->setAttribute("eqRange", view_.eqRangeDb);
    view->setAttribute("speed", view_.speed);
    view->setAttribute("tilt", double(view_.tilt));
    view->setAttribute("peak", view_.peakHold);
    view->setAttribute("spectrum", view_.showSpectrum);
    auto* slots = xml->createNewChildElement("MorphSlots");
    for (int s = 0; s < 8; ++s) {
        float a = 0, d = 0;
        if (engine_->morph().loadSlot(s, a, d)) {
            auto* e = slots->createNewChildElement("Slot");
            e->setAttribute("index", s);
            e->setAttribute("angle", double(a));
            e->setAttribute("depth", double(d));
        }
    }
    return xml;
}

void LyricoreProcessor::stateFromXml(const juce::XmlElement& xml) {
    if (!xml.hasTagName("Lyricore")) return;
    auto& st = engine_->params();
    st.resetToDefaults();   // settings missing from an older session keep their defaults
    for (auto* e : xml.getChildWithTagNameIterator("P")) {
        const int idx = indexOf(e->getStringAttribute("id").toRawUTF8());
        if (idx >= 0) st.setQuiet(ParamId(idx), float(e->getDoubleAttribute("v", kParams[idx].defaultValue)));
        // unknown ids (from a newer version) are ignored
    }
    if (auto* order = xml.getChildByName("CustomOrder")) {
        juce::StringArray parts;
        parts.addTokens(order->getStringAttribute("slots"), ",", "");
        if (parts.size() == engine::kNumOrderable) {
            std::array<int, engine::kNumOrderable> o {};
            for (int i = 0; i < parts.size(); ++i) o[size_t(i)] = parts[i].getIntValue();
            engine_->setCustomOrder(o);   // ignored unless it is a valid permutation
        }
    }
    if (auto* v = xml.getChildByName("View")) {
        const int r = v->getIntAttribute("eqRange", 12);
        view_.eqRangeDb = (r == 3 || r == 6 || r == 12 || r == 24) ? r : 12;
        view_.speed = juce::jlimit(0, 2, v->getIntAttribute("speed", 1));
        const float t = float(v->getDoubleAttribute("tilt", 0.0));
        view_.tilt = (t == 3.f || t == 4.5f) ? t : 0.f;
        view_.peakHold = v->getBoolAttribute("peak", true);
        view_.showSpectrum = v->getBoolAttribute("spectrum", true);
    }
    if (auto* slots = xml.getChildByName("MorphSlots"))
        for (auto* e : slots->getChildWithTagNameIterator("Slot"))
            engine_->morph().storeSlot(e->getIntAttribute("index"), float(e->getDoubleAttribute("angle")),
                                       float(e->getDoubleAttribute("depth")));
    const int p = presets::find(xml.getStringAttribute("preset").toRawUTF8());
    currentPreset_ = p >= 0 ? p : 0;
    // a session made with one of your presets: it shows its name (and "(edited)" against the saved file)
    userName_ = xml.getStringAttribute("user");
    userValues_.clear();
    if (userName_.isNotEmpty()) {
        if (auto saved = juce::XmlDocument::parse(userPresetFolder().getChildFile(userName_ + ".lyricore"))) {
            params::ParameterState tmp;
            for (auto* e : saved->getChildWithTagNameIterator("P")) {
                const int idx = indexOf(e->getStringAttribute("id").toRawUTF8());
                if (idx >= 0) tmp.setQuiet(ParamId(idx), float(e->getDoubleAttribute("v", kParams[idx].defaultValue)));
            }
            userValues_ = valuesOf(tmp);
        }
    }
}

void LyricoreProcessor::getStateInformation(juce::MemoryBlock& destData) {
    copyXmlToBinary(*stateToXml(), destData);
}

void LyricoreProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes)) {
        stateFromXml(*xml);
        syncParametersToHost();
        updateHostDisplay(ChangeDetails().withProgramChanged(true));
    }
}

void LyricoreProcessor::setHostKey(int root, bool minor) {
    if (engine_->params().get(params::PitchFollowKey) < 0.5f) return;
    auto setPlain = [this](params::ParamId id, float plain) {
        auto& prm = *params_[size_t(id)];
        const float norm = prm.convertTo0to1(plain);
        if (std::abs(prm.getValue() - norm) > 1e-6f) prm.setValueNotifyingHost(norm);
    };
    setPlain(params::PitchKey, float(((root % 12) + 12) % 12));
    setPlain(params::PitchScale, minor ? 2.f : 1.f);   // Lyricore's scales: 1 Major, 2 Minor
}

} // namespace lyricore::desktop

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new lyricore::desktop::LyricoreProcessor(); }
