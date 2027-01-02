// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Tests of the MPC edition's wrapper (Akai_MPC/Lyricore/src/LyricoreMPC.cpp), compiled natively with the
// SDK framework. The SDK's host_sim covers the generic host checks; these cover Lyricore's own rules.
//   Akai_MPC/tests/run_tests.sh
#include <cstddef>
#include "../Lyricore/src/LyricoreMPC.cpp"

#include <cstdio>
#include <random>

static int g_checks = 0, g_failed = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failed; std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace {

void render(LyricoreMPC& p, int blocks, int n = 128) {
    static std::vector<float> L(4096), R(4096);
    float* io[2] = { L.data(), R.data() };
    static double ph = 0.0;
    for (int b = 0; b < blocks; ++b) {
        for (int i = 0; i < n; ++i) { ph += 2.0 * M_PI * 220.0 / 44100.0; L[size_t(i)] = R[size_t(i)] = 0.2f * float(std::sin(ph)); }
        p.internalProcess(io, io, n);
    }
}

std::unique_ptr<LyricoreMPC> make() {
    auto p = std::make_unique<LyricoreMPC>();
    p->internalSetSampleRate(44100.0);
    p->internalSetBlockSize(512);
    p->internalResume();
    return p;
}

void testMapping() {
    std::printf("value mapping is identical to the shared table\n");
    LyricoreMPC p;
    CHECK(p.numParams() == lp::kNumParams + 1);
    CHECK(std::string(p.param(0).id) == "meter.view");
    CHECK(std::string(p.param(1).id) == "lyricore.preset");
    for (int s = 0; s < lp::kNumParams; ++s) {
        const int m = LyricoreMPC::mpcOf(s);
        CHECK(LyricoreMPC::sharedOf(m) == s);
        CHECK(std::string(p.param(m).id) == lp::kParams[s].id);
        CHECK(std::string(p.param(m).name) == lp::kParams[s].name);
        for (int k = 0; k <= 20; ++k) {
            const float n = float(k) / 20.f;
            const float a = p.param(m).toPlain(n), b = lp::fromNormalised(lp::kParams[s], n);
            const float tol = 1e-4f * (1.f + std::fabs(b));
            if (std::fabs(a - b) > tol) { std::printf("  %s at %.2f: mpc %g shared %g\n", lp::kParams[s].id, double(n), double(a), double(b)); CHECK(false); break; }
        }
    }
}

void testDefaultsAndKnobFx() {
    std::printf("defaults come from the Clean Start preset; Knob FX indices point at the intended controls\n");
    LyricoreMPC p;
    lp::ParameterState ref;
    lpre::apply(ref, std::max(0, lpre::find("Clean Start")));
    mpcTuneSound(ref);   // the MPC starts on Modern, not Best
    CHECK(p.get(LyricoreMPC::mpcOf(lp::PitchSound)) == float(kMpcTuneSound));
    int bad = 0;
    for (int s = 0; s < lp::kNumParams; ++s)
        if (std::fabs(p.get(LyricoreMPC::mpcOf(s)) - ref.get(lp::ParamId(s))) > 1e-3f * (1.f + std::fabs(ref.get(lp::ParamId(s))))) ++bad;
    CHECK(bad == 0);
    CHECK(std::string(p.param(6).name) == "Vocal Amt");
    CHECK(std::string(p.param(28).name) == "Retune Spd");
    CHECK(std::string(p.param(150).name) == "Reverb Mix");
    CHECK(std::string(p.param(139).name) == "Delay Mix");
    CHECK(std::string(p.param(5).name) == "Output Gain");
}

void testPresetChoice() {
    std::printf("choosing a preset loads it like the desktop (key and scale kept) and the screen follows\n");
    auto p = make();
    p->set(LyricoreMPC::mpcOf(lp::PitchKey), 7.f);    // G
    p->set(LyricoreMPC::mpcOf(lp::PitchScale), 1.f);
    const int target = lpre::count() - 1;
    p->set(LyricoreMPC::kPreset, float(target));
    render(*p, 40);                                  // the mirror runs about 15 times a second
    lp::ParameterState ref;
    lpre::apply(ref, target);
    mpcTuneSound(ref);
    int bad = 0;
    for (int s = 0; s < lp::kNumParams; ++s) {
        if (lpre::preservedOnLoad(lp::ParamId(s))) continue;
        if (std::fabs(p->engine().params().get(lp::ParamId(s)) - ref.get(lp::ParamId(s))) > 1e-4f * (1.f + std::fabs(ref.get(lp::ParamId(s))))) ++bad;
        const float shown = p->get(LyricoreMPC::mpcOf(s)), eng = p->engine().params().get(lp::ParamId(s));
        if (std::fabs(shown - eng) > 1e-3f * (1.f + std::fabs(eng))) ++bad;
    }
    CHECK(bad == 0);
    CHECK(p->engine().params().getInt(lp::PitchKey) == 7);
    CHECK(p->engine().params().getInt(lp::PitchScale) == 1);
}

void testCharacterFromScreen() {
    std::printf("a character chosen on the MPC writes its pitch settings, and the screen shows them\n");
    auto p = make();
    render(*p, 4);
    p->set(LyricoreMPC::mpcOf(lp::PitchCharacter), 0.f);
    render(*p, 4);
    const int hard = 1;   // a different character
    p->set(LyricoreMPC::mpcOf(lp::PitchCharacter), float(hard));
    render(*p, 40);
    const auto& ch = lyricore::modules::characterProfile(hard);
    CHECK(std::fabs(p->engine().params().get(lp::PitchSpeed) - ch.speed) < 1e-3f);
    CHECK(std::fabs(p->get(LyricoreMPC::mpcOf(lp::PitchSpeed)) - ch.speed) < 1e-2f * (1.f + ch.speed));
}

void testProjectRoundTrip() {
    std::printf("project save/load restores everything; a restored character never overwrites restored pitch settings\n");
    auto a = make();
    render(*a, 4);
    a->set(LyricoreMPC::mpcOf(lp::PitchCharacter), 3.f);
    render(*a, 10);
    a->set(LyricoreMPC::mpcOf(lp::PitchSpeed), 123.f);   // hand-edited after choosing the character
    a->set(LyricoreMPC::mpcOf(lp::RevMix), 37.f);
    a->set(LyricoreMPC::mpcOf(lp::ChainOrder), 4.f);
    std::array<int, le::kNumOrderable> order {};
    for (int i = 0; i < le::kNumOrderable; ++i) order[size_t(i)] = le::kNumOrderable - 1 - i;
    CHECK(a->engine().setCustomOrder(order));
    a->engine().morph().storeSlot(2, 135.f, 0.6f);
    render(*a, 40);
    const std::vector<uint8_t> chunk = a->internalSaveState();

    auto b = make();
    render(*b, 4);   // b starts on a different character, so loading must switch it quietly
    CHECK(b->internalLoadState(chunk.data(), chunk.size()));
    render(*b, 40);
    int bad = 0;
    for (int s = 0; s < lp::kNumParams; ++s) {
        const float x = a->engine().params().get(lp::ParamId(s)), y = b->engine().params().get(lp::ParamId(s));
        if (std::fabs(x - y) > 1e-5f * (1.f + std::fabs(x))) { std::printf("  %s: %g vs %g\n", lp::kParams[s].id, double(x), double(y)); ++bad; }
    }
    CHECK(bad == 0);
    CHECK(std::fabs(b->engine().params().get(lp::PitchSpeed) - 123.f) < 1e-3f);
    CHECK(b->engine().customOrder() == order);
    float ang = 0.f, dep = 0.f;
    CHECK(b->engine().morph().loadSlot(2, ang, dep) && std::fabs(ang - 135.f) < 1e-4f && std::fabs(dep - 0.6f) < 1e-6f);
    const std::vector<uint8_t> again = b->internalSaveState();
    CHECK(again == chunk);   // saving straight after loading gives the same project bytes
}

void testLoadAfterRandomise() {
    std::printf("load after random edits (as the SDK host simulator does), then save: same bytes\n");
    auto p = make();
    render(*p, 20);
    std::mt19937 rng(1234);
    for (int k = 0; k < 200; ++k) p->setNormalised(int(rng() % unsigned(p->numParams())), float(rng() % 1000) / 999.f);
    const std::vector<uint8_t> a = p->internalSaveState();   // saved straight after host writes, before any block
    for (int k = 0; k < p->numParams(); ++k) p->setNormalised(k, float(rng() % 1000) / 999.f);
    render(*p, 40);
    CHECK(p->internalLoadState(a.data(), a.size()));
    render(*p, 40);   // the host keeps playing between the load and the next save
    const std::vector<uint8_t> b = p->internalSaveState();
    CHECK(a == b);
    if (a != b && a.size() == b.size()) {
        size_t i = 0; while (i < a.size() && a[i] == b[i]) ++i;
        std::printf("  first difference at byte %zu of %zu:\n  [%.80s]\n  [%.80s]\n", i, a.size(), reinterpret_cast<const char*>(a.data() + (i > 30 ? i - 30 : 0)), reinterpret_cast<const char*>(b.data() + (i > 30 ? i - 30 : 0)));
    }
}

void testOlderProjectWithoutExtra() {
    std::printf("a chunk without Lyricore's extra state (e.g. an MPC preset file) still loads its parameters\n");
    auto a = make();
    a->set(LyricoreMPC::mpcOf(lp::RevDecay), 3.3f);
    render(*a, 40);
    std::vector<uint8_t> chunk = a->internalSaveState();
    // strip the extra state: the last u32 before it is its length
    size_t pos = 12;
    uint32_t n = 0; std::memcpy(&n, chunk.data() + 8, 4);
    for (uint32_t k = 0; k < n; ++k) pos += 1 + chunk[pos] + 8;
    chunk.resize(pos);
    const uint32_t zero = 0;
    chunk.insert(chunk.end(), reinterpret_cast<const uint8_t*>(&zero), reinterpret_cast<const uint8_t*>(&zero) + 4);
    auto b = make();
    CHECK(b->internalLoadState(chunk.data(), chunk.size()));
    render(*b, 10);
    CHECK(std::fabs(b->engine().params().get(lp::RevDecay) - 3.3f) < 1e-3f);
}

void testLatency() {
    std::printf("latency is reported at prepare and follows Mode, from the UI thread\n");
    auto p = make();
    CHECK(p->reportedLatency() == p->engine().latencySamples());
    const int mix = p->reportedLatency();
    p->set(LyricoreMPC::mpcOf(lp::Mode), 0.f);   // Tracking
    render(*p, 200);                              // the global change completes on the audio thread
    std::string txt;
    (void)p->formatValue(LyricoreMPC::mpcOf(lp::Mode), 0.f, txt);   // a UI-thread call reports it
    CHECK(p->reportedLatency() == p->engine().latencySamples());
    std::printf("  latency: Mix %d samples (%.1f ms), Tracking %d samples (%.1f ms)\n", mix, mix / 44.1, p->reportedLatency(), p->reportedLatency() / 44.1);
    CHECK(p->reportedLatency() < mix);
}

void testRandomStress() {
    std::printf("random parameter changes and block sizes 1..512: output stays finite\n");
    auto p = make();
    std::mt19937 rng(7);
    std::vector<float> L(512), R(512);
    float* io[2] = { L.data(), R.data() };
    bool finite = true;
    for (int b = 0; b < 600; ++b) {
        if (b % 3 == 0) { const int i = int(rng() % unsigned(p->numParams())); p->setNormalised(i, float(rng() % 1000) / 999.f); }
        const int n = 1 + int(rng() % 512);
        for (int i = 0; i < n; ++i) L[size_t(i)] = R[size_t(i)] = 0.3f * std::sin(0.05f * float(b * 512 + i));
        p->internalProcess(io, io, n);
        for (int i = 0; i < n; ++i) finite = finite && std::isfinite(L[size_t(i)]) && std::isfinite(R[size_t(i)]);
    }
    CHECK(finite);
}

} // namespace

int main() {
    testMapping();
    testDefaultsAndKnobFx();
    testPresetChoice();
    testCharacterFromScreen();
    testProjectRoundTrip();
    testLoadAfterRandomise();
    testOlderProjectWithoutExtra();
    testLatency();
    testRandomStress();
    std::printf("\n%d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
