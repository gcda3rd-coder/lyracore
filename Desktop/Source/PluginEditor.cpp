// SPDX-License-Identifier: AGPL-3.0-or-later
// Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
#include <cstddef>
#include "PluginEditor.h"

#include "lyricore/presets/Presets.h"

#include <map>

namespace lyricore::desktop {

using namespace params;

// ------------------------------------------------------------------ preset bar
PresetBar::PresetBar(LyricoreProcessor& p) : proc_(p) {
    for (auto* b : { &prev_, &next_, &name_ }) addAndMakeVisible(*b);
    prev_.setTooltip("Previous preset");
    next_.setTooltip("Next preset");
    name_.setTooltip("Choose a preset, or save your own settings (My presets)");
    prev_.onClick = [this] { proc_.loadPreset((proc_.currentPreset() + presets::count() - 1) % presets::count()); };
    next_.onClick = [this] { proc_.loadPreset((proc_.currentPreset() + 1) % presets::count()); };
    name_.onClick = [this] { showMenu(); };
    startTimerHz(5);
}

void PresetBar::showMenu() {
    juce::PopupMenu menu;
    std::vector<std::string> order;
    std::map<std::string, juce::PopupMenu> byCat;
    for (int i = 0; i < presets::count(); ++i) {
        const auto& pr = presets::get(i);
        if (!byCat.count(pr.category)) order.push_back(pr.category);
        byCat[pr.category].addItem(i + 1, pr.name, true, i == proc_.currentPreset());
    }
    for (const auto& c : order) menu.addSubMenu(c, byCat[c]);
    // your own presets
    const auto mine = LyricoreProcessor::userPresets();
    juce::PopupMenu my;
    for (int i = 0; i < mine.size(); ++i)
        my.addItem(10000 + i, mine[i].getFileNameWithoutExtension(), true, mine[i].getFileNameWithoutExtension() == proc_.userPresetName());
    if (mine.isEmpty()) my.addItem(-1, "(none yet: save one below)", false);
    menu.addSeparator();
    menu.addSubMenu("My presets", my);
    menu.addItem(9001, "Save current settings as a preset...");
    const auto cur = proc_.userPresetName();
    if (cur.isNotEmpty()) {
        menu.addItem(9002, "Save changes to \"" + cur + "\"", proc_.userPresetEdited());
        menu.addItem(9003, "Rename \"" + cur + "\"...");
        menu.addItem(9004, "Delete \"" + cur + "\"");
    }
    menu.addItem(9005, "Show my presets folder");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&name_), [this, mine](int r) {
        const auto cur = proc_.userPresetName();
        const auto curFile = LyricoreProcessor::userPresetFolder().getChildFile(cur + ".lyricore");
        if (r >= 10000 && r - 10000 < mine.size()) proc_.loadUserPreset(mine[r - 10000]);
        else if (r == 9001) saveAs();
        else if (r == 9002) proc_.saveUserPreset(cur);
        else if (r == 9003) {
            auto* w = new juce::AlertWindow("Rename preset", "New name for \"" + cur + "\":", juce::MessageBoxIconType::NoIcon, this);
            w->addTextEditor("name", cur);
            w->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
            w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
            w->enterModalState(true, juce::ModalCallbackFunction::create([this, w, curFile](int res) {
                if (res == 1 && !proc_.renameUserPreset(curFile, w->getTextEditorContents("name")))
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Lyricore", "Couldn't rename it (is that name taken?).");
                repaint();
            }), true);
        }
        else if (r == 9004) {
            juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Delete preset",
                "Delete \"" + cur + "\"? It goes to the Recycle Bin / Trash.", "Delete", "Cancel", this,
                juce::ModalCallbackFunction::create([this, curFile](int res) { if (res == 1) proc_.deleteUserPreset(curFile); repaint(); }));
        }
        else if (r == 9005) {
            LyricoreProcessor::userPresetFolder().createDirectory();
            LyricoreProcessor::userPresetFolder().startAsProcess();
        }
        else if (r > 0 && r <= presets::count()) proc_.loadPreset(r - 1);
        repaint();
    });
}

void PresetBar::saveAs() {
    auto* w = new juce::AlertWindow("Save preset", "Name your preset (it's kept in Documents/Lyricore/Presets):",
                                    juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor("name", proc_.userPresetName().isNotEmpty() ? proc_.userPresetName() : juce::String("My vocal"));
    w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    w->enterModalState(true, juce::ModalCallbackFunction::create([this, w](int res) {
        if (res != 1) return;
        const auto n = w->getTextEditorContents("name").trim();
        auto save = [this, n] {
            if (!proc_.saveUserPreset(n))
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Lyricore", "Couldn't save the preset.");
            repaint();
        };
        if (LyricoreProcessor::userPresetFolder().getChildFile(juce::File::createLegalFileName(n) + ".lyricore").exists())
            juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Replace preset", "\"" + n + "\" already exists. Replace it?",
                                               "Replace", "Cancel", this, juce::ModalCallbackFunction::create([save](int r) { if (r == 1) save(); }));
        else
            save();
    }), true);
}

void PresetBar::resized() {
    auto r = getLocalBounds();
    prev_.setBounds(r.removeFromLeft(30));
    next_.setBounds(r.removeFromRight(30));
    name_.setBounds(r.reduced(4, 0));
}

void PresetBar::paint(juce::Graphics&) {
    const auto& pr = presets::get(proc_.currentPreset());
    const juce::String t = proc_.userPresetName().isNotEmpty()
        ? "My presets  /  " + proc_.userPresetName() + (proc_.userPresetEdited() ? "  (edited)" : "")
        : juce::String(pr.category) + "  /  " + pr.name + (proc_.presetEdited() ? "  (edited)" : "");
    if (name_.getButtonText() != t) name_.setButtonText(t);
}

// ------------------------------------------------------------------ main page
namespace {
std::unique_ptr<ParamControl> control(LyricoreProcessor& p, const char* id) {
    const int i = indexOf(id);
    jassert(i >= 0);
    return std::make_unique<ParamControl>(p.param(ParamId(i)));
}
LyricoreParameter& paramById(LyricoreProcessor& p, const char* id) { return p.param(ParamId(indexOf(id))); }
} // namespace

MainPage::MainPage(LyricoreProcessor& p)
    : proc_(p), wheel_(paramById(p, "morph.angle"), paramById(p, "morph.depth"), paramById(p, "morph.enable")),
      pitch_(p.engine()) {
    addAndMakeVisible(wheel_);
    addAndMakeVisible(pitch_);
    for (auto id : { "pitch.enable", "pitch.character", "pitch.key", "pitch.scale", "pitch.sound", "pitch.speed", "pitch.humanize" })
        pitchControls_.push_back(control(p, id));
    for (auto id : { "global.inputGain", "fet.amount", "opto.amount", "sat.drive", "body.air", "rev.mix", "dly.mix",
                     "st.width", "global.outputGain" })
        toneControls_.push_back(control(p, id));
    for (auto id : { "morph.enable", "morph.depth", "morph.intensity", "morph.glide", "morph.slot" })
        morphControls_.push_back(control(p, id));
    for (auto* v : { &pitchControls_, &toneControls_, &morphControls_ })
        for (auto& c : *v) addAndMakeVisible(*c);
    addAndMakeVisible(saveSlot_);
    saveSlot_.setTooltip("Save the wheel position to one of 8 slots (recall it with Morph Slot)");
    saveSlot_.onClick = [this] {
        juce::PopupMenu m;
        for (int s = 0; s < 8; ++s) m.addItem(s + 1, "Slot " + juce::String(s + 1));
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&saveSlot_), [this](int r) {
            if (r <= 0) return;
            auto& st = proc_.engine().params();
            proc_.engine().morph().storeSlot(r - 1, st.get(MorphAngle), st.get(MorphDepth) / 100.f);
        });
    };
}

void MainPage::paint(juce::Graphics& g) {
    g.setColour(theme::muted);
    g.setFont(juce::FontOptions(12.f, juce::Font::bold));
    auto r = getLocalBounds().reduced(10);
    auto right = r.removeFromRight(std::min(420, r.getWidth() / 2));
    g.drawText("PITCH", right.removeFromTop(16), juce::Justification::centredLeft);
}

void MainPage::resized() {
    auto r = getLocalBounds().reduced(10);
    auto right = r.removeFromRight(std::min(420, r.getWidth() / 2));
    // left: the wheel, and its controls underneath in one row
    auto morphRow = r.removeFromBottom(100);
    wheel_.setBounds(r);
    morphControls_[0]->setBounds(morphRow.removeFromLeft(110).withSizeKeepingCentre(110, 26));
    for (size_t i = 1; i < 4; ++i) morphControls_[i]->setBounds(morphRow.removeFromLeft(80).withSizeKeepingCentre(78, 96));
    auto slotCol = morphRow.removeFromLeft(130).reduced(4, 6);
    morphControls_[4]->setBounds(slotCol.removeFromTop(46));
    slotCol.removeFromTop(6);
    saveSlot_.setBounds(slotCol.removeFromTop(26));
    // right: pitch, then the main tone controls
    right.removeFromTop(16);
    pitch_.setBounds(right.removeFromTop(62));
    right.removeFromTop(6);
    juce::FlexBox pf;
    pf.flexWrap = juce::FlexBox::Wrap::wrap;
    pf.alignContent = juce::FlexBox::AlignContent::flexStart;
    pf.items.add(juce::FlexItem(*pitchControls_[0]).withWidth(130).withHeight(26).withMargin(3));
    for (size_t i = 1; i < 5; ++i) pf.items.add(juce::FlexItem(*pitchControls_[i]).withWidth(124).withHeight(46).withMargin(3));
    for (size_t i = 5; i < pitchControls_.size(); ++i) pf.items.add(juce::FlexItem(*pitchControls_[i]).withWidth(78).withHeight(92).withMargin(2));
    pf.performLayout(right.removeFromTop(250));   // three rows: the switch and menus, then Tune Sound and the two knobs
    right.removeFromTop(8);
    juce::FlexBox tf;
    tf.flexWrap = juce::FlexBox::Wrap::wrap;
    tf.alignContent = juce::FlexBox::AlignContent::flexStart;
    for (auto& c : toneControls_) tf.items.add(juce::FlexItem(*c).withWidth(78).withHeight(96).withMargin(3));
    tf.performLayout(right);
}

// ------------------------------------------------------------------ editor
namespace {
// Top of the Pitch page: the note editor (move single sung notes), when the host has one.
class NoteEditorStrip final : public juce::Component {
public:
    explicit NoteEditorStrip(LyricoreProcessor& p) : proc_(p) {
        open_.setButtonText("Note editor...");
        open_.setTooltip("See the notes you sang and drag any of them into place (uses the Best engine)");
        open_.onClick = [this] { if (proc_.openNoteEditor) proc_.openNoteEditor(); };
        addAndMakeVisible(open_);
        text_.setColour(juce::Label::textColourId, theme::muted);
        text_.setFont(juce::FontOptions(12.5f));
        addAndMakeVisible(text_);
    }
    void resized() override {
        const bool host = static_cast<bool>(proc_.openNoteEditor);
        open_.setVisible(host);
        text_.setText(host ? "Move single notes by hand: drag them up or down, snap them to the key, flatten the wobble."
                           : "Tune Sound Best rebuilds the voice with only its pitch changed (about 130 ms of latency, "
                             "made up for on playback; use Tracking mode while recording). The note editor, for moving "
                             "single sung notes, is part of Roomtune Studio Suite.",
                      juce::dontSendNotification);
        auto r = getLocalBounds().reduced(10, 8);
        if (host) { open_.setBounds(r.removeFromLeft(150).withSizeKeepingCentre(150, 30)); r.removeFromLeft(12); }
        text_.setBounds(r);
    }
private:
    LyricoreProcessor& proc_;
    juce::TextButton open_;
    juce::Label text_;
};

std::unique_ptr<SectionPanel> section(LyricoreProcessor& p, Group g, const juce::String& title = {}) {
    std::vector<LyricoreParameter*> list;
    LyricoreParameter* enable = nullptr;
    for (int i = 0; i < kNumParams; ++i) {
        if (kParams[i].group != g) continue;
        auto& prm = p.param(ParamId(i));
        if (juce::String(kParams[i].id).endsWith(".enable")) enable = &prm;
        else list.push_back(&prm);
    }
    return std::make_unique<SectionPanel>(title.isEmpty() ? juce::String(groupName(g)) : title, list, enable);
}

std::unique_ptr<SectionsPage> page(LyricoreProcessor& p, std::initializer_list<Group> groups) {
    auto pg = std::make_unique<SectionsPage>();
    for (auto g : groups) pg->addSection(section(p, g));
    return pg;
}

// A page with live displays on top and its knobs underneath.
template <typename... D>
std::unique_ptr<VisualPage> visual(LyricoreProcessor& p, std::initializer_list<Group> groups, int height, std::unique_ptr<D>... displays) {
    std::vector<std::unique_ptr<juce::Component>> v;
    (v.push_back(std::move(displays)), ...);
    return std::make_unique<VisualPage>(std::move(v), page(p, groups), height);
}
} // namespace

LyricoreEditor::LyricoreEditor(LyricoreProcessor& p)
    : AudioProcessorEditor(p), proc_(p), presetBar_(p), meters_(p.engine()) {
    setLookAndFeel(&lnf_);
    addAndMakeVisible(presetBar_);
    mode_ = control(p, "global.mode");
    oversample_ = control(p, "global.oversample");
    bypass_ = control(p, "global.bypass");
    gainMatch_ = control(p, "global.gainMatch");
    for (auto* c : { mode_.get(), oversample_.get(), bypass_.get(), gainMatch_.get() }) addAndMakeVisible(*c);
    latency_.setColour(juce::Label::textColourId, theme::muted);
    latency_.setFont(juce::FontOptions(12.f));
    latency_.setJustificationType(juce::Justification::centredRight);
    latency_.setTooltip("Delay the plugin adds; your DAW compensates for it on playback. Use Tracking mode while recording.");
    addAndMakeVisible(latency_);
    latencyTimer_.fn = [this] {
        const int s = proc_.engine().latencySamples();
        const double sr = proc_.getSampleRate() > 0 ? proc_.getSampleRate() : 48000.0;
        latency_.setText("Latency " + juce::String(1000.0 * s / sr, 1) + " ms", juce::dontSendNotification);
    };
    latencyTimer_.startTimerHz(4);
    latencyTimer_.fn();

    auto bg = theme::background;
    auto mainPage = std::make_unique<MainPage>(p);
    main_ = mainPage.get();
    tabs_.addTab("Main", bg, mainPage.release(), true);
    tabs_.addTab("Pitch", bg, visual(p, { Group::Pitch, Group::Formant }, 50, std::make_unique<NoteEditorStrip>(p)).release(), true);
    tabs_.addTab("Clean-up", bg, visual(p, { Group::Cleanup, Group::DeReverb, Group::DeHarsh, Group::Rider }, 170,
                                        std::make_unique<LevelHistory>(p, LevelHistory::Kind::Gate)).release(), true);
    tabs_.addTab("EQ & De-ess", bg, visual(p, { Group::EQ, Group::DynEQ, Group::DeEsser }, 300, std::make_unique<EqGraph>(p)).release(), true);
    tabs_.addTab("Dynamics", bg, visual(p, { Group::FET, Group::Opto, Group::Compression, Group::Parallel }, 220,
                                        std::make_unique<CompGraph>(p, CompGraph::Kind::Fet),
                                        std::make_unique<CompGraph>(p, CompGraph::Kind::Opto)).release(), true);
    tabs_.addTab("Colour", bg, visual(p, { Group::Saturation, Group::Body }, 220, std::make_unique<SatCurve>(p)).release(), true);
    tabs_.addTab("Space", bg, visual(p, { Group::Delay, Group::Reverb, Group::Ducking, Group::Stereo }, 220,
                                     std::make_unique<Vectorscope>(p)).release(), true);
    tabs_.addTab("Output", bg, visual(p, { Group::Output, Group::Global, Group::Morph }, 190,
                                      std::make_unique<LevelHistory>(p, LevelHistory::Kind::Limiter)).release(), true);
    tabs_.setTabBarDepth(32);
    addAndMakeVisible(tabs_);
    addAndMakeVisible(meters_);
    support_.setFont(juce::FontOptions(12.5f), false);
    support_.setColour(juce::HyperlinkButton::textColourId, theme::muted);
    support_.setTooltip("Lyricore is free. If it helps your music, you can support it at buymeacoffee.com/gcda3rd");
    addAndMakeVisible(support_);

    setResizable(true, true);
    setResizeLimits(980, 640, 2200, 1500);
    setSize(1180, 760);
}

LyricoreEditor::~LyricoreEditor() {
    latencyTimer_.stopTimer();
    setLookAndFeel(nullptr);
}

void LyricoreEditor::paint(juce::Graphics& g) {
    g.fillAll(theme::background);
    auto head = getLocalBounds().removeFromTop(52);
    g.setColour(theme::panel);
    g.fillRect(head);
    g.setColour(theme::text);
    g.setFont(juce::FontOptions(22.f, juce::Font::bold));
    g.drawText("LYRICORE", head.removeFromLeft(170).withTrimmedLeft(16), juce::Justification::centredLeft);
    g.setColour(theme::accent);
    g.setFont(juce::FontOptions(11.f));
    g.drawText("VOCAL SUITE", juce::Rectangle<int>(18, 34, 150, 14), juce::Justification::centredLeft);
}

void LyricoreEditor::resized() {
    auto r = getLocalBounds();
    auto head = r.removeFromTop(52).reduced(8, 10);
    head.removeFromLeft(162);
    presetBar_.setBounds(head.removeFromLeft(std::min(420, head.getWidth() / 2)));
    head.removeFromLeft(10);
    latency_.setBounds(head.removeFromRight(120));
    gainMatch_->setBounds(head.removeFromRight(120));
    bypass_->setBounds(head.removeFromRight(96));
    // Labelled drop-downs use the full header height so their labels are not clipped.
    oversample_->setBounds(head.removeFromRight(110).withY(3).withHeight(46));
    mode_->setBounds(head.removeFromRight(110).withY(3).withHeight(46));
    r.reduce(8, 8);
    auto side = r.removeFromRight(170);
    support_.setBounds(side.removeFromBottom(28));
    side.removeFromBottom(4);
    meters_.setBounds(side);
    r.removeFromRight(8);
    tabs_.setBounds(r);
}

} // namespace lyricore::desktop
