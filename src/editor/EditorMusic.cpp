// Music panel: MIDI import, channel -> instrument mapping, custom WAV samples,
// audio RAM budget, and preview playback through the S-DSP model.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "EditorApp.h"
#include "Platform.h"
#include "Theme.h"
#include "core/Audio.h"
#include "core/Midi.h"
#include "imgui_internal.h"

namespace fs = std::filesystem;
using snes::LogLine;

namespace {
std::string Lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}
std::string Clock(double sec) {
    int s = (int)sec;
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d:%02d", s / 60, s % 60);
    return buf;
}
}  // namespace

std::string EditorApp::InstrumentLabel(const std::string& id, int channel) const {
    if (id == "auto") {
        if (channel == 9) return "Auto (GM drum kit)";
        const auto& ci = assets_.music.info.channels[channel];
        const snes::audio::Instrument* bi = snes::audio::FindBuiltin(snes::audio::GmInstrumentFor(ci.program));
        return std::string("Auto (") + (bi ? bi->name : "?") + ")";
    }
    if (id.rfind("wav:", 0) == 0) return "WAV: " + fs::u8path(id.substr(4)).stem().u8string();
    if (const snes::audio::Instrument* bi = snes::audio::FindBuiltin(id)) return bi->name;
    return id;
}

void EditorApp::RebuildMusic() {
    if (!hasProject_) return;
    StopPreview();
    previewPcm_.clear();
    size_t before = assets_.log.size();
    snes::CompileMusic(project_, assets_);
    for (size_t i = before; i < assets_.log.size(); ++i) Log(assets_.log[i].level, assets_.log[i].text);
    std::error_code ec;
    midiTime_ = project_.music.midiSource.empty()
                    ? fs::file_time_type{}
                    : fs::last_write_time(fs::u8path(project_.Resolve(project_.music.midiSource)), ec);
    sampleTimes_.clear();
    for (auto& smp : project_.music.samples)
        sampleTimes_[smp.source] = fs::last_write_time(fs::u8path(project_.Resolve(smp.source)), ec);
}

void EditorApp::ImportMidi(const std::string& path) {
    Defer([this, path] {
        if (!hasProject_) { Log(LogLine::Error, "Create or open a project before importing music."); return; }
        project_.music.midiSource = CopyIntoProject(path);
        selection_ = Selection::Music;
        showMusic_ = true;
        MarkDirty();
        RebuildMusic();
        UpdateTitle();
        ImGui::SetWindowFocus("Music");
    });
}

void EditorApp::BrowseMidi() {
    std::string p = platform::OpenFileDialog("Import music (MIDI)", "MIDI files", "*.mid;*.midi");
    if (!p.empty()) ImportMidi(p);
}

void EditorApp::AddSample(const std::string& path) {
    Defer([this, path] {
        if (!hasProject_) { Log(LogLine::Error, "Create or open a project before importing samples."); return; }
        std::string rel = CopyIntoProject(path);
        for (auto& s : project_.music.samples)
            if (s.source == rel) { Log(LogLine::Info, "Sample already in the project: " + rel); return; }
        snes::audio::Sample probe;
        std::string err;
        if (!snes::audio::LoadWav(project_.Resolve(rel), probe, err)) { Log(LogLine::Error, err); return; }
        snes::music::CustomSample cs;
        cs.source = rel;
        cs.loop = probe.loop;
        cs.rate = probe.rate >= 32000 ? 16000 : std::min(probe.rate, 16000);
        project_.music.samples.push_back(cs);
        Log(LogLine::Info, "Added instrument sample " + rel + ". Assign it to a channel in the Music panel.");
        showMusic_ = true;
        MarkDirty();
        RebuildMusic();
        UpdateTitle();
    });
}

void EditorApp::BrowseSample() {
    std::string p = platform::OpenFileDialog("Import instrument sample (WAV)", "WAV audio", "*.wav");
    if (!p.empty()) AddSample(p);
}

void EditorApp::PlayPreview(double fromSeconds) {
    if (!assets_.hasMusic) return;
    if (previewPcm_.empty()) previewPcm_ = snes::music::RenderPreview(assets_.music, 2);
    size_t frame = (size_t)std::max(0.0, fromSeconds * snes::audio::kDspRate);
    if (!platform::AudioPlay(previewPcm_, snes::audio::kDspRate, frame))
        Log(LogLine::Error, "Could not open the audio device for preview.");
}

void EditorApp::StopPreview() { platform::AudioStop(); }

void EditorApp::DrawMusicPanel() {
    using namespace ImGui;
    if (!Begin("Music", &showMusic_)) { End(); return; }
    if (!hasProject_) {
        TextDisabled("No project open.");
        End();
        return;
    }
    auto& ms = project_.music;
    auto changed = [this] {
        MarkDirty();
        UpdateTitle();
        Defer([this] { RebuildMusic(); });
    };

    // ---- source ----
    if (Button("Import MIDI...")) BrowseMidi();
    SameLine();
    if (Button("Import WAV Instrument...")) BrowseSample();
    SameLine();
    TextDisabled("%s", ms.midiSource.empty() ? "No song yet: import a .mid file (or drag one onto the window)."
                                              : ms.midiSource.c_str());
    if (!ms.midiSource.empty()) {
        SameLine();
        if (SmallButton("Remove song")) {
            ms.midiSource.clear();
            changed();
        }
    }
    if (!assets_.hasMusic) {
        Spacing();
        TextWrapped("SNESCuri turns a General MIDI file into SNES music: each MIDI channel gets an instrument "
                    "(automatic from the GM program, a built-in SNES sound, or your own WAV), notes are spread over "
                    "the SNES's 8 voices, and the whole song plus samples must fit in 64 KB of audio RAM. "
                    "Add a marker named \"loopStart\" (or CC111) to set where the song loops.");
        End();
        return;
    }
    const auto& mb = assets_.music;
    const auto& info = mb.info;

    // ---- transport ----
    SeparatorText("Preview (S-DSP model)");
    bool playing = platform::AudioIsPlaying();
    double total = previewPcm_.empty() ? info.seconds * 2 : previewPcm_.size() / 2.0 / snes::audio::kDspRate;
    double pos = playing ? platform::AudioPositionSeconds() : 0.0;
    if (Button(playing ? "Restart" : "Play")) PlayPreview(0);
    SameLine();
    BeginDisabled(!playing);
    if (Button("Stop")) StopPreview();
    EndDisabled();
    SameLine();
    {
        ImVec2 p = GetCursorScreenPos();
        float w = std::max(80.0f, GetContentRegionAvail().x - GetFontSize() * 14);
        float h = GetFrameHeight();
        InvisibleButton("##seek", ImVec2(w, h));
        ImDrawList* dl = GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), GetColorU32(ImGuiCol_FrameBg), 4);
        float frac = total > 0 ? (float)std::min(1.0, pos / total) : 0;
        dl->AddRectFilled(p, ImVec2(p.x + w * frac, p.y + h), theme::Colors().accent, 4);
        if (total > 0 && info.loopStartSeconds >= 0) {
            float lx = p.x + w * (float)((info.seconds) / total);
            dl->AddLine(ImVec2(lx, p.y), ImVec2(lx, p.y + h), theme::Colors().accentLight, 2);
        }
        std::string label = Clock(pos) + " / " + Clock(total) + "   (2 loops)";
        ImVec2 ts = CalcTextSize(label.c_str());
        dl->AddText(ImVec2(p.x + (w - ts.x) / 2, p.y + (h - ts.y) / 2), GetColorU32(ImGuiCol_Text), label.c_str());
        if (IsItemClicked() && total > 0) PlayPreview(total * (GetIO().MousePos.x - p.x) / w);
        SetItemTooltip("Click to jump. The line marks where the song loops back.");
    }
    SameLine();
    if (Button("Export WAV...")) {
        std::string out = platform::SaveFileDialog("Export music preview", "WAV audio", "*.wav", "wav",
                                                   (fs::u8path(project_.Folder()) / "build" / "music_preview.wav").u8string());
        if (!out.empty()) {
            if (previewPcm_.empty()) previewPcm_ = snes::music::RenderPreview(mb, 2);
            std::string err;
            if (snes::audio::WriteWav(out, previewPcm_, 2, snes::audio::kDspRate, err)) Log(LogLine::Info, "Wrote " + out);
            else Log(LogLine::Error, err);
        }
    }

    // ---- budget ----
    SeparatorText("Song");
    char buf[96];
    std::snprintf(buf, sizeof buf, "%.1f / 63.5 KB audio RAM  (samples %.1f KB, song %.1f KB)", mb.aramUsed() / 1024.0,
                  mb.sampleBytes / 1024.0, mb.events.size() / 1024.0);
    ProgressBar(mb.aramUsed() / (63.5f * 1024.0f), ImVec2(-1, 0), buf);
    Text("%s long, loops from %s  |  %d notes  |  up to %d at once (SNES limit 8)", Clock(info.seconds).c_str(),
         Clock(info.loopStartSeconds).c_str(), info.notes, std::min(8, info.maxPolyphony));
    int vol = ms.masterVolume;
    SetNextItemWidth(GetFontSize() * 12);
    if (SliderInt("Master volume", &vol, 0, 127)) ms.masterVolume = vol;
    if (IsItemDeactivatedAfterEdit()) changed();
    for (auto& w : mb.warnings) TextColored(ImColor(theme::Colors().warn), "%s", w.c_str());

    // ---- channels ----
    SeparatorText("Channels");
    std::vector<std::string> choices = {"auto"};
    for (auto& bi : snes::audio::BuiltinInstruments()) choices.push_back(bi.id);
    for (auto& cs : ms.samples) choices.push_back("wav:" + cs.source);
    ImGuiTableFlags tf = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit |
                         ImGuiTableFlags_ScrollY;
    float rowH = GetFrameHeightWithSpacing();
    int usedCount = 0;
    for (auto& ci : info.channels) usedCount += ci.used;
    if (BeginTable("channels", 7, tf, ImVec2(0, rowH * (usedCount + 1.4f)))) {
        TableSetupColumn("Ch");
        TableSetupColumn("MIDI program");
        TableSetupColumn("Notes");
        TableSetupColumn("SNES instrument", ImGuiTableColumnFlags_WidthStretch);
        TableSetupColumn("Volume");
        TableSetupColumn("Transpose");
        TableSetupColumn("Mute");
        TableHeadersRow();
        for (int ch = 0; ch < 16; ++ch) {
            const auto& ci = info.channels[ch];
            const snes::music::ChannelSetting* cur = ms.FindChannel(ch);
            bool muted = cur && cur->mute;
            if (!ci.used && !muted) continue;
            PushID(ch);
            TableNextRow();
            TableNextColumn();
            Text("%d", ch + 1);
            TableNextColumn();
            if (ch == 9) TextUnformatted("Drums");
            else Text("%d %s", ci.program + 1, snes::midi::GmFamilyName(ci.program));
            TableNextColumn();
            Text("%d", ci.notes);
            if (ci.notes) SetItemTooltip("Range %s - %s", snes::midi::NoteName(ci.lowest).c_str(),
                                         snes::midi::NoteName(ci.highest).c_str());
            TableNextColumn();
            std::string curId = cur ? cur->instrument : "auto";
            SetNextItemWidth(-FLT_MIN);
            if (BeginCombo("##ins", InstrumentLabel(curId, ch).c_str())) {
                for (auto& id : choices) {
                    if (Selectable(InstrumentLabel(id, ch).c_str(), id == curId)) {
                        ms.Channel(ch).instrument = id;
                        changed();
                    }
                }
                EndCombo();
            }
            TableNextColumn();
            int v = cur ? cur->volume : 100;
            SetNextItemWidth(GetFontSize() * 7);
            if (SliderInt("##vol", &v, 0, 150, "%d%%")) ms.Channel(ch).volume = v;
            if (IsItemDeactivatedAfterEdit()) changed();
            TableNextColumn();
            int tr = cur ? cur->transpose : 0;
            SetNextItemWidth(GetFontSize() * 5.5f);
            if (InputInt("##tr", &tr, 12, 12)) {
                ms.Channel(ch).transpose = std::clamp(tr, -36, 36);
                changed();
            }
            TableNextColumn();
            bool m = muted;
            if (Checkbox("##mute", &m)) {
                ms.Channel(ch).mute = m;
                changed();
            }
            PopID();
        }
        EndTable();
    }

    // ---- custom samples ----
    SeparatorText("Your instrument samples (WAV)");
    if (ms.samples.empty()) {
        TextDisabled("None. Import short WAV recordings (one note, a few seconds at most) to use as instruments.");
    } else if (BeginTable("samples", 7, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit)) {
        TableSetupColumn("File", ImGuiTableColumnFlags_WidthStretch);
        TableSetupColumn("Root note");
        TableSetupColumn("Use file's root");
        TableSetupColumn("Loop");
        TableSetupColumn("Sample rate");
        TableSetupColumn("Size");
        TableSetupColumn("");
        TableHeadersRow();
        int removeIdx = -1;
        for (int i = 0; i < (int)ms.samples.size(); ++i) {
            auto& cs = ms.samples[i];
            PushID(i);
            TableNextRow();
            TableNextColumn();
            TextUnformatted(fs::u8path(cs.source).filename().u8string().c_str());
            TableNextColumn();
            int rn = cs.rootNote;
            SetNextItemWidth(GetFontSize() * 6);
            if (InputInt("##root", &rn, 1, 12)) {
                cs.rootNote = std::clamp(rn, 0, 127);
                changed();
            }
            SameLine();
            TextDisabled("%s", snes::midi::NoteName(cs.rootNote).c_str());
            TableNextColumn();
            if (Checkbox("##fileroot", &cs.useFileRoot)) changed();
            SetItemTooltip("Use the root note stored in the WAV (smpl chunk) when it has one.");
            TableNextColumn();
            if (Checkbox("##loop", &cs.loop)) changed();
            SetItemTooltip("Loop the whole sample (or the WAV's own loop points when it has them).");
            TableNextColumn();
            static const int rates[] = {8000, 11025, 16000, 22050, 32000};
            int ri = 2;
            for (int k = 0; k < 5; ++k)
                if (rates[k] == cs.rate) ri = k;
            const char* names[] = {"8 kHz", "11 kHz", "16 kHz", "22 kHz", "32 kHz"};
            SetNextItemWidth(GetFontSize() * 5.5f);
            if (Combo("##rate", &ri, names, 5)) {
                cs.rate = rates[ri];
                changed();
            }
            SetItemTooltip("Lower rates use less audio RAM and sound duller.");
            TableNextColumn();
            int bytes = 0;
            for (auto& slot : mb.instruments)
                if (slot.id == "wav:" + cs.source) bytes = (int)slot.brr.data.size();
            if (bytes) Text("%.1f KB", bytes / 1024.0);
            else TextDisabled("unused");
            TableNextColumn();
            if (SmallButton("Remove")) removeIdx = i;
            PopID();
        }
        EndTable();
        if (removeIdx >= 0) {
            std::string id = "wav:" + ms.samples[removeIdx].source;
            for (auto& c : ms.channels)
                if (c.instrument == id) c.instrument = "auto";
            ms.samples.erase(ms.samples.begin() + removeIdx);
            changed();
        }
    }
    End();
}

void EditorApp::DetailsMusic() {
    using namespace ImGui;
    SeparatorText("Music");
    auto& ms = project_.music;
    TextDisabled("Song");
    SameLine();
    TextWrapped("%s", ms.midiSource.empty() ? "(none)" : ms.midiSource.c_str());
    if (Button("Import MIDI...")) BrowseMidi();
    SameLine();
    if (Button("Open Music panel")) {
        showMusic_ = true;
        SetWindowFocus("Music");
    }
    if (assets_.hasMusic) {
        const auto& mb = assets_.music;
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.1f / 63.5 KB audio RAM", mb.aramUsed() / 1024.0);
        ProgressBar(mb.aramUsed() / (63.5f * 1024.0f), ImVec2(-1, 0), buf);
        Text("%.1f s, %d notes, %d instruments", mb.info.seconds, mb.info.notes, (int)mb.instruments.size());
        if (Button(platform::AudioIsPlaying() ? "Stop preview" : "Play preview")) {
            if (platform::AudioIsPlaying()) StopPreview();
            else PlayPreview(0);
        }
    } else {
        TextWrapped("Plays as the level's background music. The ROM uploads the song to the SNES audio CPU "
                    "when the game starts.");
    }
}
