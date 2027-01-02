// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Lyricore for MPC: the Lyricore vocal chain as an MPC effect plugin (MPC Plugin SDK, mpc::Plugin).
//
// Signal flow: stereo in -> the shared Lyricore engine (the same code as the desktop plugin: input stage,
// clean-up, de-reverb, pitch correction, formant, EQ, dynamic EQ, de-esser, de-harsher, compressors,
// saturation, body shaper, rider, parallel, delay, reverb, ducking, stereo, limiter, Sound Morph Wheel)
// -> stereo out. Shared sources are copied into src/ by Akai_MPC/sync_shared.py.
//
// Parameters (177; ids and order are permanent once released):
//   0      Meter View  the shared table's parameter 0: display only, so the MPC's nudge of parameter 0 is harmless
//   1      Preset      one of the 55 factory presets. Choosing one loads it the same way the desktop does
//                      (key, scale, input gain and clean-up are kept)
//   2..176 every other shared parameter, in the shared table's order (MPC index = shared index + 1)
// "MIDI Guide" is listed but does nothing here: MPC effects receive no MIDI. Pitch correction uses key and scale.
//
// Threads:
//   * The host writes parameters from its UI thread; they go straight into the engine's lock-free
//     ParameterState. process() only renders.
//   * The engine can change values itself (a vocal character writes its pitch settings; a preset sets many).
//     About 15 times a second process() copies the engine's values into the values the MPC displays and
//     saves (plain atomic stores, real-time safe), so the screen always shows what is playing.
//   * Projects: the framework saves every parameter by id. Extra state repeats the engine's values and adds
//     the custom chain order and morph slots. Loading applies the extra state last and "quietly" (as the
//     desktop does), so a restored vocal character never overwrites restored pitch settings.
//   * Latency changes with Mode and the modules in use. It is measured on the audio thread and reported to
//     the host from the UI thread (parameter and display calls), never from process().

#include <cstddef>
#include "mpc_plugin.h"

#include "lyricore/engine/Engine.h"
#include "lyricore/params/ParamDefs.h"
#include "lyricore/presets/Presets.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace lp = lyricore::params;
namespace le = lyricore::engine;
namespace lpre = lyricore::presets;

namespace {

// Same mapping as the shared table: the SDK's skew is n = p^k, which is what Scale::Skew uses.
float skewExponent(const lp::ParamDef& d) {
    const float c = (d.skewCentre - d.minValue) / (d.maxValue - d.minValue);
    if (c <= 0.f || c >= 1.f) return 1.f;
    return std::log(0.5f) / std::log(c);
}

// On the MPC, Tune Sound starts at Modern: Best (WORLD re-synthesis) is there to choose, but its CPU on the MPC's
// ARM processor hasn't been measured on a device yet (the desktop default is Best).
constexpr int kMpcTuneSound = 0;
// A preset that would start on Best starts on Modern here instead (a preset asking for Classic keeps it).
inline void mpcTuneSound(lp::ParameterState& st) noexcept {
    if (st.getInt(lp::PitchSound) == 3) st.setQuiet(lp::PitchSound, float(kMpcTuneSound));
}

mpc::Param fromDef(const lp::ParamDef& d) {
    using lp::Scale;
    if (std::string(d.id) == "pitch.sound") {
        std::vector<std::string> c;
        for (int k = 0; k < d.numChoices; ++k) c.emplace_back(d.choices[k]);
        return mpc::choiceParam(d.id, d.name, std::move(c), kMpcTuneSound);
    }
    switch (d.scale) {
        case Scale::Bool: return mpc::boolParam(d.id, d.name, d.defaultValue >= 0.5f);
        case Scale::Choice: {
            std::vector<std::string> c;
            for (int k = 0; k < d.numChoices; ++k) c.emplace_back(d.choices[k]);
            return mpc::choiceParam(d.id, d.name, std::move(c), int(d.defaultValue + 0.5f));
        }
        case Scale::Integer: return mpc::intParam(d.id, d.name, int(d.minValue), int(d.maxValue), int(d.defaultValue));
        case Scale::Log: return mpc::logParam(d.id, d.name, d.minValue, d.maxValue, d.defaultValue);
        case Scale::Skew: return mpc::floatParam(d.id, d.name, d.minValue, d.maxValue, d.defaultValue, "", 2, skewExponent(d));
        case Scale::Linear:
        default: return mpc::floatParam(d.id, d.name, d.minValue, d.maxValue, d.defaultValue);
    }
}

} // namespace

class LyricoreMPC : public mpc::Plugin {
public:
    static constexpr int kPreset = 1;
    static int sharedOf(int mpcIndex) { return mpcIndex == 0 ? 0 : (mpcIndex == kPreset ? -1 : mpcIndex - 1); }
    static int mpcOf(int shared) { return shared == 0 ? 0 : shared + 1; }

    LyricoreMPC() : mpc::Plugin(makeInfo()), engine_(std::make_unique<le::Engine>()) {
        addParam(fromDef(lp::kParams[0]));
        std::vector<std::string> names;
        for (int i = 0; i < lpre::count(); ++i) names.emplace_back(lpre::get(i).name);
        addParam(mpc::choiceParam("lyricore.preset", "Preset", std::move(names), 0));
        for (int i = 1; i < lp::kNumParams; ++i) addParam(fromDef(lp::kParams[i]));

        lpre::apply(engine_->params(), std::max(0, lpre::find("Clean Start")));   // "Clean Start", as on the desktop
        mpcTuneSound(engine_->params());
        mirrorAll();
    }

    void prepare(double sampleRate, int maxBlockSize) override {
        engine_->prepare(sampleRate, std::max(32, maxBlockSize));
        mirrorPeriod_ = std::max(64, int(sampleRate / 15.0));
        reportLatency();
    }

    void reset() override { engine_->reset(); }   // audio thread, before the next block (also after a state load)

    void parameterChanged(int index, float plain) override {
        reportLatencyIfChanged();
        if (index == kPreset) {
            const int p = int(std::lround(plain));
            if (p >= 0 && p < lpre::count()) {
                lpre::apply(engine_->params(), p);
                mpcTuneSound(engine_->params());
                mirrorAll();   // the screen (and a save made before the next block) shows the preset at once
            }
            return;
        }
        const int s = sharedOf(index);
        if (s < 0) return;
        auto& st = engine_->params();
        st.set(lp::ParamId(s), plain);
        // Steps (switches, lists, whole numbers) are snapped at once, so the screen and a save made before the
        // next block hold the step the engine uses, not the raw value the host wrote.
        if (lp::kParams[s].isDiscrete())
            values_[size_t(index)]->store(lp::toNormalised(lp::kParams[s], st.get(lp::ParamId(s))), std::memory_order_relaxed);
    }

    void process(mpc::ProcessContext& ctx) override {
        const int n = ctx.numFrames;
        if (n <= 0 || ctx.numOutputs < 1) return;
        const int ch = std::min(2, ctx.numOutputs);
        // In place on the MPC; copy when the host gives separate buffers (outputs were cleared).
        for (int c = 0; c < ch; ++c) {
            const float* in = (ctx.inputs != nullptr && c < ctx.numInputs) ? ctx.inputs[c]
                            : (ctx.inputs != nullptr && ctx.numInputs > 0 ? ctx.inputs[0] : nullptr);
            if (in != nullptr && in != ctx.outputs[c]) std::memcpy(ctx.outputs[c], in, sizeof(float) * size_t(n));
        }
        if (ctx.transport.tempoValid && ctx.transport.bpm > 0.0) engine_->setTempo(ctx.transport.bpm);
        engine_->process(ctx.outputs, ch, n);

        latency_.store(engine_->latencySamples(), std::memory_order_relaxed);
        sinceMirror_ += n;
        // A character chosen since the last block has just written its pitch settings: show them at once, so a
        // project saved straight away holds the same values on the screen and in Lyricore's extra state.
        const int character = engine_->params().getInt(lp::PitchCharacter);
        if (character != mirroredCharacter_) { mirroredCharacter_ = character; sinceMirror_ = 0; mirrorAll(); }
        else if (sinceMirror_ >= mirrorPeriod_) { sinceMirror_ = 0; mirrorAll(); }
    }

    bool formatValue(int index, float plain, std::string& out) override {
        reportLatencyIfChanged();
        if (index == kPreset) return false;   // the preset name
        const int s = sharedOf(index);
        if (s < 0) return false;
        char buf[32];
        lp::formatValue(lp::kParams[s], plain, buf, sizeof buf);
        out = buf;
        return true;
    }

    // Extra state: a small text block. "v <id> <value>" per parameter, "order a,b,c...", "slot i angle depth".
    void saveExtraState(std::vector<uint8_t>& out) override {
        std::string s = "lyricore-mpc 1\n";
        char line[96];
        auto& st = engine_->params();
        for (int i = 0; i < lp::kNumParams; ++i) {
            std::snprintf(line, sizeof line, "v %s %.9g\n", lp::kParams[i].id, double(st.get(lp::ParamId(i))));
            s += line;
        }
        s += "order";
        const auto order = engine_->customOrder();
        for (size_t i = 0; i < order.size(); ++i) { std::snprintf(line, sizeof line, "%c%d", i ? ',' : ' ', order[i]); s += line; }
        s += "\n";
        for (int k = 0; k < 8; ++k) {
            float a = 0.f, d = 0.f;
            if (engine_->morph().loadSlot(k, a, d)) { std::snprintf(line, sizeof line, "slot %d %.9g %.9g\n", k, double(a), double(d)); s += line; }
        }
        out.assign(s.begin(), s.end());
    }

    void loadExtraState(const uint8_t* data, size_t size) override {
        const std::string s(reinterpret_cast<const char*>(data), size);
        if (s.rfind("lyricore-mpc ", 0) != 0) return;
        auto& st = engine_->params();
        size_t pos = 0;
        while (pos < s.size()) {
            size_t end = s.find('\n', pos);
            if (end == std::string::npos) end = s.size();
            const std::string line = s.substr(pos, end - pos);
            pos = end + 1;
            char id[64];
            double v = 0.0;
            if (std::sscanf(line.c_str(), "v %63s %lf", id, &v) == 2) {
                const int i = lp::indexOf(id);
                if (i >= 0) st.setQuiet(lp::ParamId(i), float(v));   // quietly: restored values stay as saved
            } else if (line.rfind("order ", 0) == 0) {
                std::array<int, le::kNumOrderable> o {};
                size_t k = 0;
                const char* p = line.c_str() + 6;
                while (k < o.size() && *p) {
                    char* next = nullptr;
                    o[k++] = int(std::strtol(p, &next, 10));
                    if (next == p) break;
                    p = (*next == ',') ? next + 1 : next;
                }
                if (k == o.size()) engine_->setCustomOrder(o);   // ignored unless it is a valid permutation
            } else {
                int k = 0;
                double a = 0.0, d = 0.0;
                if (std::sscanf(line.c_str(), "slot %d %lf %lf", &k, &a, &d) == 3) engine_->morph().storeSlot(k, float(a), float(d));
            }
        }
        mirrorAll();
    }

    // For tests.
    le::Engine& engine() { return *engine_; }
    int reportedLatency() const { return info().latencySamples; }

private:
    static mpc::PluginInfo makeInfo() {
        mpc::PluginInfo i;
        i.name = "Lyricore";
        i.vendor = "Lyricore";
        i.uniqueId = MPC_FOURCC('L', 'y', 'V', 's');
        i.version = 900;   // 0.9.0
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.wantsMidi = false;
        i.tailSamples = 0;   // reverb and delay tails depend on settings
        return i;
    }

    // Copy the engine's values into the values the MPC shows and saves (atomic stores only; any thread).
    void mirrorAll() noexcept {
        const auto& st = engine_->params();
        for (int s = 0; s < lp::kNumParams; ++s) {
            const float norm = lp::toNormalised(lp::kParams[s], st.get(lp::ParamId(s)));
            std::atomic<float>* v = values_[size_t(mpcOf(s))];
            if (std::fabs(v->load(std::memory_order_relaxed) - norm) > 1e-6f) v->store(norm, std::memory_order_relaxed);
        }
    }

    void reportLatency() {
        const int lat = engine_->latencySamples();
        latency_.store(lat, std::memory_order_relaxed);
        setLatency(lat);
    }
    void reportLatencyIfChanged() {
        const int lat = latency_.load(std::memory_order_relaxed);
        if (lat != info().latencySamples) setLatency(lat);
    }

    std::unique_ptr<le::Engine> engine_;
    std::atomic<int> latency_ { 0 };
    int mirroredCharacter_ = -1;
    int mirrorPeriod_ = 2940;
    int sinceMirror_ = 0;
};

MPC_PLUGIN_ENTRY(LyricoreMPC)
