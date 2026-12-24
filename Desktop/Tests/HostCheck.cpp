// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
//
// Loads the BUILT plugin file through JUCE's VST3 host, the same way a DAW does, and exercises it:
// scan, instantiate, sample rates and block sizes (including odd and tiny ones), processing, latency,
// automation, state round trip, programs, editor open/close, re-prepare and several instances at once.
// Usage: lyricore_host_check <path to Lyricore.vst3> [--no-gui]
#include <cstddef>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdio>

namespace {
int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("  FAIL line %d: %s\n", __LINE__, #c); } } while (0)

bool processSome(juce::AudioPluginInstance& p, double sr, int block, int blocks, juce::Random& rng) {
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi;
    bool ok = true;
    double ph = 0;
    for (int k = 0; k < blocks; ++k) {
        for (int i = 0; i < block; ++i) {
            ph += 2 * juce::MathConstants<double>::pi * 220.0 / sr;
            const float s = float(0.2 * std::sin(ph) + 0.02 * (rng.nextFloat() - 0.5f));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }
        p.processBlock(buf, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < block; ++i) ok = ok && std::isfinite(buf.getSample(c, i)) && std::abs(buf.getSample(c, i)) < 4.f;
    }
    return ok;
}
} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 2) { std::printf("usage: lyricore_host_check <Lyricore.vst3> [--no-gui]\n"); return 2; }
    const juce::String path = juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]).getFullPathName();
    const bool gui = !(argc > 2 && juce::String(argv[2]) == "--no-gui");

    juce::AudioPluginFormatManager fm;
    fm.addFormat(std::make_unique<juce::VST3PluginFormat>());
    juce::OwnedArray<juce::PluginDescription> found;
    fm.getFormat(0)->findAllTypesForFile(found, path);
    std::printf("scan: %d plugin(s) in %s\n", found.size(), path.toRawUTF8());
    CHECK(found.size() == 1);
    if (found.isEmpty()) return 1;
    const auto desc = *found[0];
    std::printf("  %s by %s, %s, inputs %d outputs %d, accepts MIDI %d\n", desc.name.toRawUTF8(),
                desc.manufacturerName.toRawUTF8(), desc.category.toRawUTF8(), desc.numInputChannels,
                desc.numOutputChannels, int(desc.isInstrument));
    CHECK(desc.name == "Lyricore");
    CHECK(!desc.isInstrument);

    juce::Random rng(1);
    for (const int srInt : { 44100, 48000, 96000 }) {
        const double sr = double(srInt);
        juce::String err;
        auto p = fm.createPluginInstance(desc, sr, 512, err);
        CHECK(p != nullptr);
        if (!p) { std::printf("  create failed: %s\n", err.toRawUTF8()); continue; }
        p->setPlayConfigDetails(2, 2, sr, 512);
        if (srInt == 48000) {
            std::printf("instance: %d parameters, %d programs, editor %d\n", p->getParameters().size(),
                        p->getNumPrograms(), int(p->hasEditor()));
            int own = 0;   // Lyricore's parameters; the host adds its own Bypass / Program parameters
            for (auto* prm : p->getParameters()) {
                const auto n = prm->getName(64);
                own += !(n.equalsIgnoreCase("Bypass") || n.containsIgnoreCase("program"));
            }
            std::printf("  %d Lyricore parameters (+%d added by the host)\n", own, p->getParameters().size() - own);
            CHECK(own == 185);   // 176 + EQ bands 5 and 6 + Floor Guard
            CHECK(p->getNumPrograms() == 55);
            CHECK(p->hasEditor());
        }
        for (int block : { 1, 7, 64, 511, 512, 2048, 4096 }) {
            p->prepareToPlay(sr, block);
            const bool ok = processSome(*p, sr, block, std::max(4, int(sr * 0.25) / block), rng);
            CHECK(ok);
            p->releaseResources();
        }
        p->prepareToPlay(sr, 512);
        CHECK(processSome(*p, sr, 512, 50, rng));
        std::printf("  %.0f Hz: all block sizes processed, latency %d samples\n", sr, p->getLatencySamples());
        CHECK(p->getLatencySamples() > 0);
        if (srInt == 48000) {
            // automation of every parameter, random values, while processing
            juce::Array<juce::AudioProcessorParameter*> params;
            for (auto* prm : p->getParameters()) {
                const auto n = prm->getName(64);
                if (!(n.equalsIgnoreCase("Bypass") || n.containsIgnoreCase("program"))) params.add(prm);
            }
            for (int round = 0; round < 3; ++round) {
                for (auto* prm : params) prm->setValueNotifyingHost(rng.nextFloat());
                CHECK(processSome(*p, sr, 512, 20, rng));
            }
            // state round trip through the host API
            p->setCurrentProgram(9);
            processSome(*p, sr, 512, 10, rng);
            juce::MemoryBlock state;
            p->getStateInformation(state);
            std::vector<float> before;
            for (auto* prm : params) before.push_back(prm->getValue());
            for (auto* prm : params) prm->setValueNotifyingHost(rng.nextFloat());
            p->setStateInformation(state.getData(), int(state.getSize()));
            processSome(*p, sr, 512, 10, rng);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
            int mismatches = 0;
            for (int i = 0; i < params.size(); ++i)
                if (std::abs(params[i]->getValue() - before[size_t(i)]) > 1e-4f) {
                    if (mismatches < 5) std::printf("    differs: %s\n", params[i]->getName(64).toRawUTF8());
                    ++mismatches;
                }
            std::printf("  state round trip: %d of %d parameters differ (state %zu bytes)\n", mismatches, params.size(), state.getSize());
            CHECK(mismatches == 0);
            CHECK(p->getProgramName(9).isNotEmpty());
            if (gui) {
                std::unique_ptr<juce::AudioProcessorEditor> ed(p->createEditorAndMakeActive());
                CHECK(ed != nullptr);
                if (ed) {
                    ed->setVisible(true);
                    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
                    std::printf("  editor opened at %dx%d and closed\n", ed->getWidth(), ed->getHeight());
                    p->editorBeingDeleted(ed.get());
                    ed.reset();
                }
            }
        }
        p->releaseResources();
    }
    // several instances at once (no shared state between them)
    {
        juce::String err;
        auto a = fm.createPluginInstance(desc, 48000.0, 256, err), b = fm.createPluginInstance(desc, 48000.0, 256, err);
        CHECK(a && b);
        if (a && b) {
            a->setPlayConfigDetails(2, 2, 48000.0, 256); b->setPlayConfigDetails(2, 2, 48000.0, 256);
            a->prepareToPlay(48000.0, 256); b->prepareToPlay(48000.0, 256);
            a->getParameters()[0]->setValueNotifyingHost(1.f);
            CHECK(std::abs(b->getParameters()[0]->getValue() - a->getParameters()[0]->getValue()) > 1e-3f
                  || a->getParameters()[0]->getDefaultValue() > 0.999f);
            CHECK(processSome(*a, 48000.0, 256, 20, rng) && processSome(*b, 48000.0, 256, 20, rng));
            std::printf("two instances: independent and processing\n");
        }
    }
    std::printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
