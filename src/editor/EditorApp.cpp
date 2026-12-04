// SNESCuri editor: dockable panels around an SNES-accurate level viewport.
#include "EditorApp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#include "Platform.h"
#include "Theme.h"
#include "core/ImageIO.h"
#include "core/Json.h"
#include "imgui_internal.h"

namespace fs = std::filesystem;
using snes::LogLine;

namespace {

const char* kImageFilter = "Images (PNG, BMP, TGA, JPG)";
const char* kImagePatterns = "*.png;*.bmp;*.tga;*.jpg;*.jpeg";
const char* kDirNames[4] = {"Down", "Left", "Right", "Up"};

enum Icon { IconNone, IconNew, IconOpen, IconSave, IconImage, IconSprite, IconPlay, IconExport, IconMusic };

bool InputString(const char* label, std::string& s, size_t maxLen) {
    char buf[256];
    std::snprintf(buf, sizeof buf, "%s", s.c_str());
    if (ImGui::InputText(label, buf, std::min(maxLen + 1, sizeof buf))) {
        s = buf;
        return true;
    }
    return false;
}

std::string Lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool IsImageFile(const fs::path& p) {
    std::string e = Lower(p.extension().u8string());
    return e == ".png" || e == ".bmp" || e == ".tga" || e == ".jpg" || e == ".jpeg";
}

std::string NowStamp() {
    std::time_t t = std::time(nullptr);
    std::tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    char buf[16];
    std::strftime(buf, sizeof buf, "%H:%M:%S", &tmv);
    return buf;
}

std::string SafeFileName(const std::string& s) {
    std::string o;
    for (char c : s) o += (std::isalnum((unsigned char)c) || c == '-' || c == '_') ? c : '_';
    return o.empty() ? "game" : o;
}

void DrawIcon(ImDrawList* dl, int icon, ImVec2 p, float s, ImU32 col) {
    const float t = std::max(1.0f, s * 0.09f);
    auto P = [&](float x, float y) { return ImVec2(p.x + x * s, p.y + y * s); };
    switch (icon) {
        case IconNew:
            dl->AddRect(P(0.22f, 0.1f), P(0.78f, 0.9f), col, 1.0f, 0, t);
            dl->AddLine(P(0.5f, 0.32f), P(0.5f, 0.68f), col, t);
            dl->AddLine(P(0.32f, 0.5f), P(0.68f, 0.5f), col, t);
            break;
        case IconOpen:
            dl->AddRect(P(0.08f, 0.28f), P(0.92f, 0.85f), col, 1.0f, 0, t);
            dl->AddLine(P(0.08f, 0.28f), P(0.38f, 0.28f), col, t);
            dl->AddRectFilled(P(0.08f, 0.18f), P(0.4f, 0.28f), col);
            break;
        case IconSave:
            dl->AddRect(P(0.12f, 0.12f), P(0.88f, 0.88f), col, 1.5f, 0, t);
            dl->AddRectFilled(P(0.3f, 0.12f), P(0.7f, 0.38f), col);
            dl->AddRect(P(0.28f, 0.56f), P(0.72f, 0.88f), col, 0, 0, t);
            break;
        case IconImage:
            dl->AddRect(P(0.08f, 0.15f), P(0.92f, 0.85f), col, 1.0f, 0, t);
            dl->AddTriangleFilled(P(0.15f, 0.8f), P(0.42f, 0.42f), P(0.65f, 0.8f), col);
            dl->AddTriangleFilled(P(0.5f, 0.8f), P(0.68f, 0.55f), P(0.86f, 0.8f), col);
            dl->AddCircleFilled(P(0.7f, 0.33f), s * 0.08f, col);
            break;
        case IconSprite:
            dl->AddCircleFilled(P(0.5f, 0.28f), s * 0.16f, col);
            dl->AddRectFilled(P(0.3f, 0.48f), P(0.7f, 0.78f), col, 2.0f);
            dl->AddRectFilled(P(0.33f, 0.78f), P(0.45f, 0.94f), col);
            dl->AddRectFilled(P(0.55f, 0.78f), P(0.67f, 0.94f), col);
            break;
        case IconPlay:
            dl->AddTriangleFilled(P(0.25f, 0.12f), P(0.25f, 0.88f), P(0.88f, 0.5f), col);
            break;
        case IconExport:
            dl->AddRect(P(0.1f, 0.3f), P(0.9f, 0.9f), col, 2.0f, 0, t);  // cartridge
            dl->AddRectFilled(P(0.25f, 0.1f), P(0.75f, 0.3f), col);
            dl->AddLine(P(0.25f, 0.55f), P(0.75f, 0.55f), col, t);
            dl->AddLine(P(0.25f, 0.7f), P(0.75f, 0.7f), col, t);
            break;
        case IconMusic:
            dl->AddCircleFilled(P(0.3f, 0.78f), s * 0.13f, col);
            dl->AddCircleFilled(P(0.75f, 0.68f), s * 0.13f, col);
            dl->AddLine(P(0.42f, 0.78f), P(0.42f, 0.18f), col, t);
            dl->AddLine(P(0.87f, 0.68f), P(0.87f, 0.1f), col, t);
            dl->AddLine(P(0.42f, 0.18f), P(0.87f, 0.1f), col, t * 1.8f);
            break;
        default:
            break;
    }
}

void NearestSampling(ImDrawList* dl, bool on) {
    ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    ImDrawCallback cb = on ? pio.DrawCallback_SetSamplerNearest : pio.DrawCallback_ResetRenderState;
    if (cb) dl->AddCallback(cb, nullptr);
}

ImU32 ToU32(snes::RGBA c) { return IM_COL32(c.r, c.g, c.b, 255); }

}  // namespace

// =============================================================================
// Lifecycle

void EditorApp::Init(float dpiScale) {
    dpi_ = dpiScale;
    LoadSettings();
    iniPath_ = platform::AppDataDir() + "/layout.ini";
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = iniPath_.c_str();

    // Fonts: Segoe UI ships with every Windows install; fall back to the built-in font.
    const char* regular = "C:\\Windows\\Fonts\\segoeui.ttf";
    const char* bold = "C:\\Windows\\Fonts\\segoeuib.ttf";
    std::error_code ec;
    if (fs::exists(regular, ec)) io.Fonts->AddFontFromFileTTF(regular, 16.0f);
    if (fs::exists(bold, ec)) fontBold_ = io.Fonts->AddFontFromFileTTF(bold, 16.0f);

    ApplyTheme(settings_.theme);
    openWelcome_ = settings_.showWelcome || settings_.recent.empty();
    if (!settings_.showWelcome && !settings_.recent.empty() && fs::exists(fs::u8path(settings_.recent.front()), ec))
        OpenProject(settings_.recent.front());
    Log(LogLine::Info, "SNESCuri editor started. Template: Top-down. Output: 256 KB LoROM .sfc");
    UpdateTitle();
}

void EditorApp::Shutdown() {
    platform::AudioStop();
    SaveSettings();
    FreeTextures();
    for (auto& kv : thumbs_) FreeTexture(kv.second);
    thumbs_.clear();
}

void EditorApp::Frame() {
    ProcessDeferred();
    HandleShortcuts();
    CheckHotReload();
    animTime_ += ImGui::GetIO().DeltaTime;

    DrawMenuBar();
    DrawToolbar();
    DrawStatusBar();

    ImGuiID dock = ImGui::GetID("SNESCuriDockSpace");
    if (layoutReset_ || ImGui::DockBuilderGetNode(dock) == nullptr) {
        BuildDefaultLayout(dock);
        layoutReset_ = false;
    }
    ImGui::DockSpaceOverViewport(dock, ImGui::GetMainViewport());

    if (showViewport_) DrawViewport();
    if (showOutliner_) DrawOutliner();
    if (showDetails_) DrawDetails();
    if (showContent_) DrawContentBrowser();
    if (showVram_) DrawVram();
    if (showLog_) DrawOutputLog();
    if (showAnimator_) DrawSpriteAnimator();
    if (showMusic_) DrawMusicPanel();
    DrawPopups();
}

void EditorApp::ProcessDeferred() {
    auto work = std::move(deferred_);
    deferred_.clear();
    for (auto& fn : work) fn();
}

void EditorApp::BuildDefaultLayout(ImGuiID id) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::DockBuilderRemoveNode(id);
    ImGui::DockBuilderAddNode(id, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(id, vp->WorkSize);
    ImGuiID center = id;
    ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.25f, nullptr, &center);
    ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.30f, nullptr, &center);
    ImGuiID rightBottom = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.66f, nullptr, &right);
    ImGui::DockBuilderDockWindow("Viewport", center);
    ImGui::DockBuilderDockWindow("Outliner", right);
    ImGui::DockBuilderDockWindow("VRAM", rightBottom);
    ImGui::DockBuilderDockWindow("Details", rightBottom);
    ImGui::DockBuilderDockWindow("Output Log", bottom);
    ImGui::DockBuilderDockWindow("Sprite Animator", bottom);
    ImGui::DockBuilderDockWindow("Music", bottom);
    ImGui::DockBuilderDockWindow("Content Browser", bottom);
    ImGui::DockBuilderFinish(id);
}

// =============================================================================
// Settings, log, title

void EditorApp::LoadSettings() {
    std::ifstream f(fs::u8path(platform::AppDataDir() + "/settings.json"), std::ios::binary);
    if (!f) return;
    std::stringstream ss;
    ss << f.rdbuf();
    json::Value v;
    std::string err;
    if (!json::Parse(ss.str(), v, err)) return;
    if (auto e = v.find("emulatorPath")) settings_.emulatorPath = e->asString();
    if (auto e = v.find("theme")) settings_.theme = std::clamp(e->asInt(0), 0, 1);
    if (auto e = v.find("showWelcome")) settings_.showWelcome = e->asBool(true);
    if (auto e = v.find("recent"); e && e->type == json::Value::Array)
        for (auto& r : e->arr)
            if (r.type == json::Value::String) settings_.recent.push_back(r.s);
}

void EditorApp::SaveSettings() {
    json::Value v = json::Value::MakeObject();
    v["emulatorPath"] = settings_.emulatorPath;
    v["theme"] = settings_.theme;
    v["showWelcome"] = settings_.showWelcome;
    json::Value r = json::Value::MakeArray();
    for (auto& s : settings_.recent) r.arr.push_back(json::Value(s));
    v["recent"] = r;
    std::ofstream f(fs::u8path(platform::AppDataDir() + "/settings.json"), std::ios::binary);
    f << json::Write(v);
}

void EditorApp::AddRecent(const std::string& path) {
    auto& r = settings_.recent;
    r.erase(std::remove(r.begin(), r.end(), path), r.end());
    r.insert(r.begin(), path);
    if (r.size() > 8) r.resize(8);
    SaveSettings();
}

void EditorApp::Log(LogLine::Level level, const std::string& text) {
    log_.push_back({level, NowStamp(), text});
    if (log_.size() > 2000) log_.erase(log_.begin(), log_.begin() + 500);
    logScrollToBottom_ = true;
}

void EditorApp::UpdateTitle() {
    std::string t = "SNESCuri";
    if (hasProject_) t += " \xE2\x80\x94 " + project_.name + (dirty_ ? "*" : "");
    platform::SetWindowTitle(t);
}

void EditorApp::ApplyTheme(int which) {
    settings_.theme = which;
    theme::Apply(which == 0 ? theme::Kind::SnesDark : theme::Kind::SnesConsole, dpi_);
    platform::SetDarkTitleBar(which == 0);
}

// =============================================================================
// Textures

EditorApp::Texture EditorApp::MakeTexture(const snes::Image& img) {
    Texture t;
    if (img.empty()) return t;
    t.id = platform::CreateTexture(img);
    t.w = img.w;
    t.h = img.h;
    return t;
}

void EditorApp::FreeTexture(Texture& t) {
    if (t.id) platform::DestroyTexture(t.id);
    t = Texture{};
}

void EditorApp::FreeTextures() {
    FreeTexture(bgTex_);
    FreeTexture(spriteSheetTex_);
    FreeTexture(bgTilesTex_);
    FreeTexture(objTilesTex_);
}

void EditorApp::UpdateTextures() {
    FreeTextures();
    if (assets_.hasBackground) {
        const auto& bg = assets_.background;
        bgTex_ = MakeTexture(assets_.backgroundPreview);

        // BG tile sheet, 16 tiles per row, each drawn with the palette it is first used with.
        std::vector<int> tilePal(bg.tiles.size(), 0);
        std::vector<bool> seen(bg.tiles.size(), false);
        for (snes::u16 e : bg.tilemap) {
            int t = e & 0x3FF;
            if (t < (int)seen.size() && !seen[t]) { seen[t] = true; tilePal[t] = (e >> 10) & 7; }
        }
        int n = (int)bg.tiles.size(), rows = (n + 15) / 16;
        snes::Image sheet(128, rows * 8);
        for (int i = 0; i < n; ++i)
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x) {
                    snes::u8 ci = bg.tiles[i][y * 8 + x];
                    snes::RGBA c = ci ? snes::FromBGR555(bg.palettes[tilePal[i]].colors[ci]) : snes::RGBA{0, 0, 0, 0};
                    sheet.at((i % 16) * 8 + x, (i / 16) * 8 + y) = c;
                }
        bgTilesTex_ = MakeTexture(sheet);
    }
    if (assets_.hasPlayer) {
        const auto& s = assets_.player;
        snes::Image sheet(s.frameSize * s.framesPerDir, s.frameSize * s.rows);
        for (int f = 0; f < (int)s.frameTile.size(); ++f) {
            snes::Image fr = snes::RenderSpriteFrame(s, f);
            int ox = (f % s.framesPerDir) * s.frameSize, oy = (f / s.framesPerDir) * s.frameSize;
            for (int y = 0; y < s.frameSize; ++y)
                for (int x = 0; x < s.frameSize; ++x) sheet.at(ox + x, oy + y) = fr.at(x, y);
        }
        spriteSheetTex_ = MakeTexture(sheet);

        snes::Image page(128, 128);
        for (int i = 0; i < 256; ++i)
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x) {
                    snes::u8 ci = s.objTiles[i][y * 8 + x];
                    page.at((i % 16) * 8 + x, (i / 16) * 8 + y) =
                        ci ? snes::FromBGR555(s.palette.colors[ci]) : snes::RGBA{0, 0, 0, 0};
                }
        objTilesTex_ = MakeTexture(page);
    }
}

const EditorApp::Texture& EditorApp::Thumbnail(const std::string& path) {
    std::error_code ec;
    auto t = fs::last_write_time(fs::u8path(path), ec);
    auto it = thumbs_.find(path);
    if (it != thumbs_.end() && thumbTimes_[path] == t) return it->second;
    if (it != thumbs_.end()) FreeTexture(it->second);
    snes::Image img;
    std::string err;
    Texture tex;
    if (snes::LoadImageFile(path, img, err) && img.w <= 4096 && img.h <= 4096) tex = MakeTexture(img);
    thumbTimes_[path] = t;
    return thumbs_[path] = tex;
}

// =============================================================================
// Project actions

void EditorApp::NewProjectDialog() {
    std::string path = platform::SaveFileDialog("Create SNESCuri project", "SNESCuri project", "*.snesproj",
                                                "snesproj", "MyGame.snesproj");
    if (path.empty()) return;
    Defer([this, path] {
        snes::Project p;
        p.path = path;
        std::string stem = fs::u8path(path).stem().u8string();
        p.name = stem;
        p.romTitle = stem;
        for (char& c : p.romTitle) c = (char)std::toupper((unsigned char)c);
        if (p.romTitle.size() > 21) p.romTitle.resize(21);
        std::error_code ec;
        fs::create_directories(fs::u8path(p.Folder()) / "assets", ec);
        std::string err;
        if (!p.Save(err)) { Log(LogLine::Error, err); return; }
        project_ = p;
        hasProject_ = true;
        dirty_ = false;
        selection_ = Selection::Project;
        AddRecent(path);
        Rebuild();
        Log(LogLine::Info, "Created project " + path);
        Log(LogLine::Info, "Next: import a background (Ctrl+B) and a player sprite sheet (Ctrl+P), then press F5.");
        UpdateTitle();
    });
}

void EditorApp::OpenProjectDialog() {
    std::string path = platform::OpenFileDialog("Open SNESCuri project", "SNESCuri project", "*.snesproj");
    if (!path.empty()) OpenProject(path);
}

void EditorApp::OpenProject(const std::string& path) {
    Defer([this, path] {
        snes::Project p;
        std::string err;
        if (!snes::Project::Load(path, p, err)) { Log(LogLine::Error, err); return; }
        project_ = p;
        hasProject_ = true;
        dirty_ = false;
        selection_ = Selection::Project;
        fitRequested_ = true;
        AddRecent(p.path);
        Log(LogLine::Info, "Opened " + p.path);
        Rebuild();
        UpdateTitle();
    });
}

bool EditorApp::SaveProject() {
    if (!hasProject_) return false;
    std::string err;
    if (!project_.Save(err)) { Log(LogLine::Error, err); return false; }
    dirty_ = false;
    Log(LogLine::Info, "Saved " + project_.path);
    UpdateTitle();
    return true;
}

bool EditorApp::SaveProjectAs() {
    if (!hasProject_) return false;
    std::string path = platform::SaveFileDialog("Save project as", "SNESCuri project", "*.snesproj", "snesproj",
                                                project_.path);
    if (path.empty()) return false;
    // Keep asset references valid from the new location.
    std::string bg = project_.Resolve(project_.backgroundSource), pl = project_.Resolve(project_.playerSource);
    project_.path = path;
    if (!bg.empty()) project_.backgroundSource = project_.MakeRelative(bg);
    if (!pl.empty()) project_.playerSource = project_.MakeRelative(pl);
    AddRecent(path);
    return SaveProject();
}

std::string EditorApp::CopyIntoProject(const std::string& src) {
    std::error_code ec;
    fs::path assets = fs::u8path(project_.Folder()) / "assets";
    fs::path s = fs::u8path(src);
    fs::path rel = fs::relative(s, fs::u8path(project_.Folder()), ec);
    if (!ec && !rel.empty() && rel.native()[0] != '.') return rel.generic_u8string();  // already inside project
    fs::create_directories(assets, ec);
    fs::path dst = assets / s.filename();
    if (fs::exists(dst, ec) && !fs::equivalent(dst, s, ec)) {
        for (int i = 2; i < 1000; ++i) {
            fs::path alt = assets / (s.stem().u8string() + "_" + std::to_string(i) + s.extension().u8string());
            if (!fs::exists(alt, ec)) { dst = alt; break; }
        }
    }
    fs::copy_file(s, dst, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        Log(LogLine::Warning, "Could not copy into the project folder (" + ec.message() + "); using the original file.");
        return src;
    }
    Log(LogLine::Info, "Copied " + s.filename().u8string() + " into assets/");
    return fs::relative(dst, fs::u8path(project_.Folder()), ec).generic_u8string();
}

void EditorApp::ImportImage(AssetRole role, const std::string& path) {
    Defer([this, role, path] {
        if (!hasProject_) {
            Log(LogLine::Error, "Create or open a project before importing art.");
            return;
        }
        std::string rel = CopyIntoProject(path);
        if (role == AssetRole::Background) {
            project_.backgroundSource = rel;
            selection_ = Selection::Background;
            fitRequested_ = true;
        } else {
            project_.playerSource = rel;
            selection_ = Selection::Player;
        }
        MarkDirty();
        Rebuild();
        UpdateTitle();
    });
}

void EditorApp::BrowseImport(AssetRole role) {
    std::string path = platform::OpenFileDialog(
        role == AssetRole::Background ? "Import background image" : "Import player sprite sheet", kImageFilter,
        kImagePatterns);
    if (!path.empty()) ImportImage(role, path);
}

void EditorApp::Rebuild() {
    if (!hasProject_) return;
    int oldW = assets_.hasBackground ? assets_.background.imageW : 0;
    platform::AudioStop();
    previewPcm_.clear();
    snes::CompileAssets(project_, assets_);
    for (auto& l : assets_.log) Log(l.level, l.text);
    {
        std::error_code e2;
        midiTime_ = project_.music.midiSource.empty()
                        ? fs::file_time_type{}
                        : fs::last_write_time(fs::u8path(project_.Resolve(project_.music.midiSource)), e2);
        sampleTimes_.clear();
        for (auto& smp : project_.music.samples)
            sampleTimes_[smp.source] = fs::last_write_time(fs::u8path(project_.Resolve(smp.source)), e2);
    }
    UpdateTextures();
    if (assets_.hasBackground && assets_.background.imageW != oldW) fitRequested_ = true;
    std::error_code ec;
    bgTime_ = project_.backgroundSource.empty() ? fs::file_time_type{}
                                                : fs::last_write_time(fs::u8path(project_.Resolve(project_.backgroundSource)), ec);
    playerTime_ = project_.playerSource.empty() ? fs::file_time_type{}
                                                : fs::last_write_time(fs::u8path(project_.Resolve(project_.playerSource)), ec);
}

void EditorApp::CheckHotReload() {
    if (!hasProject_) return;
    double now = ImGui::GetTime();
    if (now < nextReloadCheck_) return;
    nextReloadCheck_ = now + 1.0;
    std::error_code ec;
    bool changed = false;
    if (!project_.backgroundSource.empty()) {
        auto t = fs::last_write_time(fs::u8path(project_.Resolve(project_.backgroundSource)), ec);
        if (!ec && t != bgTime_) changed = true;
    }
    if (!project_.playerSource.empty()) {
        auto t = fs::last_write_time(fs::u8path(project_.Resolve(project_.playerSource)), ec);
        if (!ec && t != playerTime_) changed = true;
    }
    if (changed) {
        Log(LogLine::Info, "Source art changed on disk; reimporting.");
        Defer([this] { Rebuild(); });
        return;
    }
    bool musicChanged = false;
    if (!project_.music.midiSource.empty()) {
        auto t = fs::last_write_time(fs::u8path(project_.Resolve(project_.music.midiSource)), ec);
        if (!ec && t != midiTime_) musicChanged = true;
    }
    for (auto& smp : project_.music.samples) {
        auto t = fs::last_write_time(fs::u8path(project_.Resolve(smp.source)), ec);
        if (!ec && t != sampleTimes_[smp.source]) musicChanged = true;
    }
    if (musicChanged) {
        Log(LogLine::Info, "Music files changed on disk; reconverting.");
        Defer([this] { RebuildMusic(); });
    }
}

std::string EditorApp::DefaultRomPath() const {
    fs::path dir = fs::u8path(project_.Folder()) / "build";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return (dir / (SafeFileName(project_.name) + ".sfc")).u8string();
}

bool EditorApp::ExportTo(const std::string& romPath) {
    if (!hasProject_) { Log(LogLine::Error, "No project is open."); return false; }
    for (auto& l : assets_.log)
        if (l.level == LogLine::Error) {
            Log(LogLine::Error, "Fix the errors above before exporting.");
            return false;
        }
    auto r = snes::ExportRom(project_, assets_);
    if (!r.ok) { Log(LogLine::Error, "Export failed: " + r.error); return false; }
    std::string err;
    if (!snes::WriteFileBytes(romPath, r.rom, err)) { Log(LogLine::Error, err); return false; }
    for (auto& n : r.notes) Log(LogLine::Info, n);
    Log(LogLine::Info, "Exported " + romPath + " (" + std::to_string(r.rom.size() / 1024) + " KB)");
    return true;
}

void EditorApp::ExportDialog() {
    if (!hasProject_) return;
    std::string path = platform::SaveFileDialog("Export SNES ROM", "SNES ROM", "*.sfc", "sfc", DefaultRomPath());
    if (!path.empty()) ExportTo(path);
}

void EditorApp::Play() {
    if (!hasProject_) { Log(LogLine::Error, "Open a project first."); return; }
    std::string rom = DefaultRomPath();
    if (!ExportTo(rom)) return;
    std::string err;
    bool ok = settings_.emulatorPath.empty() ? platform::OpenWithDefaultApp(rom, err)
                                             : platform::RunProgram(settings_.emulatorPath, rom, err);
    if (ok)
        Log(LogLine::Info, "Launched in emulator. Use the D-pad to walk around.");
    else
        Log(LogLine::Error, err);
}

void EditorApp::OnFilesDropped(const std::vector<std::string>& files) {
    if (files.empty()) return;
    const std::string& f = files.front();
    std::string ext = Lower(fs::u8path(f).extension().u8string());
    if (ext == ".snesproj") {
        if (dirty_) {
            afterUnsaved_ = [this, f] { OpenProject(f); };
            openUnsaved_ = true;
        } else {
            OpenProject(f);
        }
        return;
    }
    if (ext == ".mid" || ext == ".midi") {
        ImportMidi(f);
        return;
    }
    if (ext == ".wav") {
        AddSample(f);
        return;
    }
    if (IsImageFile(fs::u8path(f))) {
        droppedFile_ = f;
        openDropChoice_ = true;
        return;
    }
    Log(LogLine::Warning, "Can't import " + fs::u8path(f).filename().u8string() +
                              " yet. Images, MIDI, WAV and .snesproj files are supported.");
}

bool EditorApp::RequestClose() {
    if (!dirty_) return true;
    afterUnsaved_ = [this] { quit_ = true; };
    openUnsaved_ = true;
    return false;
}

// =============================================================================
// Menu, toolbar, status bar

void EditorApp::HandleShortcuts() {
    using namespace ImGui;
    const ImGuiInputFlags g = ImGuiInputFlags_RouteGlobal;
    auto guarded = [this](std::function<void()> fn) {
        if (dirty_) { afterUnsaved_ = std::move(fn); openUnsaved_ = true; }
        else fn();
    };
    if (Shortcut(ImGuiMod_Ctrl | ImGuiKey_N, g)) guarded([this] { NewProjectDialog(); });
    if (Shortcut(ImGuiMod_Ctrl | ImGuiKey_O, g)) guarded([this] { OpenProjectDialog(); });
    if (Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, g)) SaveProject();
    if (Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S, g)) SaveProjectAs();
    if (Shortcut(ImGuiMod_Ctrl | ImGuiKey_E, g)) ExportDialog();
    if (Shortcut(ImGuiMod_Ctrl | ImGuiKey_B, g)) BrowseImport(AssetRole::Background);
    if (Shortcut(ImGuiMod_Ctrl | ImGuiKey_P, g)) BrowseImport(AssetRole::Player);
    if (Shortcut(ImGuiMod_Ctrl | ImGuiKey_M, g)) BrowseMidi();
    if (Shortcut(ImGuiKey_F5, g)) Play();
    if (Shortcut(ImGuiKey_F7, g)) Defer([this] { Rebuild(); });
}

void EditorApp::DrawMenuBar() {
    using namespace ImGui;
    if (!BeginMainMenuBar()) return;
    auto guarded = [this](std::function<void()> fn) {
        if (dirty_) { afterUnsaved_ = std::move(fn); openUnsaved_ = true; }
        else fn();
    };
    if (BeginMenu("File")) {
        if (MenuItem("New Project...", "Ctrl+N")) guarded([this] { NewProjectDialog(); });
        if (MenuItem("Open Project...", "Ctrl+O")) guarded([this] { OpenProjectDialog(); });
        if (BeginMenu("Open Recent", !settings_.recent.empty())) {
            for (auto& r : settings_.recent)
                if (MenuItem(r.c_str())) guarded([this, r] { OpenProject(r); });
            EndMenu();
        }
        Separator();
        if (MenuItem("Save", "Ctrl+S", false, hasProject_)) SaveProject();
        if (MenuItem("Save As...", "Ctrl+Shift+S", false, hasProject_)) SaveProjectAs();
        Separator();
        if (MenuItem("Import Background...", "Ctrl+B", false, hasProject_)) BrowseImport(AssetRole::Background);
        if (MenuItem("Import Player Sprite Sheet...", "Ctrl+P", false, hasProject_)) BrowseImport(AssetRole::Player);
        if (MenuItem("Import Music (MIDI)...", "Ctrl+M", false, hasProject_)) BrowseMidi();
        if (MenuItem("Import Instrument Sample (WAV)...", nullptr, false, hasProject_)) BrowseSample();
        Separator();
        if (MenuItem("Export ROM (.sfc)...", "Ctrl+E", false, hasProject_)) ExportDialog();
        Separator();
        if (MenuItem("Exit", "Alt+F4")) {
            if (RequestClose()) quit_ = true;
        }
        EndMenu();
    }
    if (BeginMenu("Edit")) {
        if (MenuItem("Project Settings", nullptr, false, hasProject_)) selection_ = Selection::Project;
        if (MenuItem("Preferences...")) openPrefs_ = true;
        EndMenu();
    }
    if (BeginMenu("Build")) {
        if (MenuItem("Play in Emulator", "F5", false, hasProject_)) Play();
        if (MenuItem("Export ROM (.sfc)...", "Ctrl+E", false, hasProject_)) ExportDialog();
        if (MenuItem("Reimport All Assets", "F7", false, hasProject_)) Defer([this] { Rebuild(); });
        Separator();
        if (MenuItem("Open Build Folder", nullptr, false, hasProject_)) platform::RevealInExplorer(DefaultRomPath());
        EndMenu();
    }
    if (BeginMenu("View")) {
        MenuItem("Viewport", nullptr, &showViewport_);
        MenuItem("Outliner", nullptr, &showOutliner_);
        MenuItem("Details", nullptr, &showDetails_);
        MenuItem("Content Browser", nullptr, &showContent_);
        MenuItem("Sprite Animator", nullptr, &showAnimator_);
        MenuItem("Music", nullptr, &showMusic_);
        MenuItem("VRAM", nullptr, &showVram_);
        MenuItem("Output Log", nullptr, &showLog_);
        Separator();
        if (MenuItem("Reset Layout")) {
            layoutReset_ = true;
            showViewport_ = showOutliner_ = showDetails_ = showContent_ = showVram_ = showLog_ = showAnimator_ =
                showMusic_ = true;
        }
        Separator();
        if (MenuItem("Theme: SNES Dark", nullptr, settings_.theme == 0)) { ApplyTheme(0); SaveSettings(); }
        if (MenuItem("Theme: SNES Console (light)", nullptr, settings_.theme == 1)) { ApplyTheme(1); SaveSettings(); }
        EndMenu();
    }
    if (BeginMenu("Help")) {
        if (MenuItem("SNES Art Limits Cheat Sheet")) openLimits_ = true;
        if (MenuItem("Welcome Screen")) openWelcome_ = true;
        if (MenuItem("About SNESCuri")) openAbout_ = true;
        EndMenu();
    }
    EndMainMenuBar();
}

bool EditorApp::ToolbarButton(const char* id, const char* label, const char* tip, int icon) {
    using namespace ImGui;
    const ImGuiStyle& st = GetStyle();
    float ic = GetFontSize() * 1.05f;
    ImVec2 ts = CalcTextSize(label, nullptr, true);
    bool hasText = ts.x > 0;
    ImVec2 size(st.FramePadding.x * 2 + ic + (hasText ? st.ItemInnerSpacing.x + ts.x : 0),
                std::max(ts.y, ic) + st.FramePadding.y * 2);
    ImVec2 p = GetCursorScreenPos();
    bool pressed = InvisibleButton(id, size);
    bool hov = IsItemHovered(), act = IsItemActive();
    bool primary = (icon == IconPlay);
    const auto& pal = theme::Colors();
    ImU32 bg = primary ? (act ? GetColorU32(ImGuiCol_ButtonActive) : hov ? pal.accentLight : pal.accent)
                       : (act ? GetColorU32(ImGuiCol_ButtonActive) : hov ? GetColorU32(ImGuiCol_ButtonHovered)
                                                                        : GetColorU32(ImGuiCol_Button));
    ImDrawList* dl = GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), bg, st.FrameRounding);
    ImU32 fg = primary ? IM_COL32_WHITE : GetColorU32(ImGuiCol_Text);
    DrawIcon(dl, icon, ImVec2(p.x + st.FramePadding.x, p.y + (size.y - ic) * 0.5f), ic, fg);
    if (hasText)
        dl->AddText(ImVec2(p.x + st.FramePadding.x + ic + st.ItemInnerSpacing.x, p.y + (size.y - ts.y) * 0.5f), fg,
                    label);
    if (tip) SetItemTooltip("%s", tip);
    return pressed;
}

void EditorApp::DrawToolbar() {
    using namespace ImGui;
    ImGuiViewport* vp = GetMainViewport();
    float h = GetFrameHeight() + GetStyle().WindowPadding.y * 2 + 4;
    ImGuiWindowFlags f = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings;
    if (BeginViewportSideBar("##Toolbar", vp, ImGuiDir_Up, h, f)) {
        SetCursorPosY(GetCursorPosY() + 2);
        if (ToolbarButton("tb_new", "New", "New project (Ctrl+N)", IconNew)) {
            if (dirty_) { afterUnsaved_ = [this] { NewProjectDialog(); }; openUnsaved_ = true; }
            else NewProjectDialog();
        }
        SameLine();
        if (ToolbarButton("tb_open", "Open", "Open project (Ctrl+O)", IconOpen)) {
            if (dirty_) { afterUnsaved_ = [this] { OpenProjectDialog(); }; openUnsaved_ = true; }
            else OpenProjectDialog();
        }
        SameLine();
        BeginDisabled(!hasProject_);
        if (ToolbarButton("tb_save", "Save", "Save project (Ctrl+S)", IconSave)) SaveProject();
        SameLine();
        SeparatorEx(ImGuiSeparatorFlags_Vertical);
        SameLine();
        if (ToolbarButton("tb_bg", "Background", "Import a background image (Ctrl+B)", IconImage))
            BrowseImport(AssetRole::Background);
        SameLine();
        if (ToolbarButton("tb_spr", "Player Sprite", "Import a player sprite sheet (Ctrl+P)", IconSprite))
            BrowseImport(AssetRole::Player);
        SameLine();
        if (ToolbarButton("tb_music", "Music", "Import a MIDI song (Ctrl+M)", IconMusic)) BrowseMidi();
        SameLine();
        SeparatorEx(ImGuiSeparatorFlags_Vertical);
        SameLine();
        if (ToolbarButton("tb_play", "Play", "Export and run in your emulator (F5)", IconPlay)) Play();
        SameLine();
        if (ToolbarButton("tb_export", "Export .sfc", "Export the ROM file (Ctrl+E)", IconExport)) ExportDialog();
        EndDisabled();

        // Template badge on the right.
        const char* badge = "Template: Top-down";
        float bw = CalcTextSize(badge).x + GetStyle().FramePadding.x * 2;
        SameLine();
        SetCursorPosX(GetCursorPosX() + std::max(0.0f, GetContentRegionAvail().x - bw));
        TextDisabled("%s", badge);
    }
    End();
}

void EditorApp::DrawStatusBar() {
    using namespace ImGui;
    ImGuiViewport* vp = GetMainViewport();
    ImGuiWindowFlags f = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;
    if (BeginViewportSideBar("##StatusBar", vp, ImGuiDir_Down, GetFrameHeight(), f)) {
        if (BeginMenuBar()) {
            if (!hasProject_) {
                TextDisabled("No project open");
            } else {
                int tiles = assets_.hasBackground ? (int)assets_.background.tiles.size() : 0;
                int pals = assets_.hasBackground ? (int)assets_.background.palettes.size() : 0;
                Text("%s", project_.name.c_str());
                SeparatorEx(ImGuiSeparatorFlags_Vertical);
                Text("BG tiles %d/1024", tiles);
                SeparatorEx(ImGuiSeparatorFlags_Vertical);
                Text("BG palettes %d/8", pals);
                SeparatorEx(ImGuiSeparatorFlags_Vertical);
                Text("Sprite colors %d/15", assets_.hasPlayer ? assets_.player.palette.used - 1 : 0);
                SeparatorEx(ImGuiSeparatorFlags_Vertical);
                if (assets_.hasMusic) Text("Audio RAM %.1f/63.5 KB", assets_.music.aramUsed() / 1024.0);
                else TextDisabled("No music");
                SeparatorEx(ImGuiSeparatorFlags_Vertical);
                Text("ROM 256 KB LoROM");
                if (dirty_) {
                    SeparatorEx(ImGuiSeparatorFlags_Vertical);
                    TextColored(ImColor(theme::Colors().warn), "Unsaved changes");
                }
            }
            EndMenuBar();
        }
    }
    End();
}

// =============================================================================
// Viewport

void EditorApp::CameraForStart(int& cx, int& cy) const {
    int mapW = assets_.hasBackground ? assets_.background.imageW : 256;
    int mapH = assets_.hasBackground ? assets_.background.imageH : 224;
    int fs = assets_.hasPlayer ? assets_.player.frameSize : project_.frameSize;
    cx = std::clamp(project_.player.startX + fs / 2 - 128, 0, std::max(0, mapW - 256));
    cy = std::clamp(project_.player.startY + fs / 2 - 112, 0, std::max(0, mapH - 224));
}

void EditorApp::DrawViewport() {
    using namespace ImGui;
    PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool open = Begin("Viewport", &showViewport_);
    PopStyleVar();
    if (!open) { End(); return; }

    // Viewport toolbar
    SetCursorPos(ImVec2(GetStyle().ItemSpacing.x, GetStyle().ItemSpacing.y));
    Checkbox("Tile grid", &showGrid_);
    SameLine();
    Checkbox("Start camera", &showCamera_);
    SetItemTooltip("Shows the 256x224 SNES screen as it looks when the game starts.");
    SameLine();
    Checkbox("Player", &showPlayer_);
    SameLine();
    if (Button("Fit")) fitRequested_ = true;
    SameLine();
    if (Button("1:1")) { zoom_ = 1; }
    SameLine();
    if (Button("2x")) { zoom_ = 2; }
    SameLine();
    if (Button("4x")) { zoom_ = 4; }
    SameLine();
    TextDisabled("Zoom %d%%", (int)std::lround(zoom_ * 100));

    ImVec2 c0 = GetCursorScreenPos();
    ImVec2 avail = GetContentRegionAvail();
    if (avail.x < 32 || avail.y < 32) { End(); return; }
    ImVec2 c1(c0.x + avail.x, c0.y + avail.y);
    InvisibleButton("##canvas", avail,
                    ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered = IsItemHovered();
    bool active = IsItemActive();
    ImGuiIO& io = GetIO();
    ImDrawList* dl = GetWindowDrawList();
    const auto& pal = theme::Colors();

    int mapW = assets_.hasBackground ? assets_.background.imageW : 256;
    int mapH = assets_.hasBackground ? assets_.background.imageH : 224;

    if (fitRequested_) {
        float z = std::min((avail.x - 48) / mapW, (avail.y - 48) / mapH);
        z = std::max(0.5f, std::floor(z * 2) / 2);
        zoom_ = z;
        pan_ = ImVec2(std::floor((avail.x - mapW * z) / 2), std::floor((avail.y - mapH * z) / 2));
        fitRequested_ = false;
    }
    if (hovered && io.MouseWheel != 0) {
        float old = zoom_;
        zoom_ = std::clamp(io.MouseWheel > 0 ? zoom_ * 1.25f : zoom_ / 1.25f, 0.25f, 16.0f);
        ImVec2 m(io.MousePos.x - c0.x, io.MousePos.y - c0.y);
        pan_.x = m.x - (m.x - pan_.x) * (zoom_ / old);
        pan_.y = m.y - (m.y - pan_.y) * (zoom_ / old);
    }
    if (active && (IsMouseDragging(ImGuiMouseButton_Right) || IsMouseDragging(ImGuiMouseButton_Middle))) {
        pan_.x += io.MouseDelta.x;
        pan_.y += io.MouseDelta.y;
    }
    ImVec2 o(std::floor(c0.x + pan_.x), std::floor(c0.y + pan_.y));
    auto W2S = [&](float x, float y) { return ImVec2(o.x + x * zoom_, o.y + y * zoom_); };

    dl->PushClipRect(c0, c1, true);
    dl->AddRectFilled(c0, c1, pal.viewportBg);
    // checkerboard under the map (shows transparent / backdrop areas)
    {
        float cs = 16 * zoom_;
        ImVec2 a = W2S(0, 0), b = W2S((float)mapW, (float)mapH);
        int nx = (int)std::ceil(mapW * zoom_ / cs), ny = (int)std::ceil(mapH * zoom_ / cs);
        if (nx * ny < 20000)
            for (int y = 0; y < ny; ++y)
                for (int x = 0; x < nx; ++x) {
                    ImVec2 p0(a.x + x * cs, a.y + y * cs);
                    ImVec2 p1(std::min(p0.x + cs, b.x), std::min(p0.y + cs, b.y));
                    dl->AddRectFilled(p0, p1, ((x + y) & 1) ? pal.checkerA : pal.checkerB);
                }
    }

    NearestSampling(dl, true);
    if (bgTex_.id) dl->AddImage(bgTex_.id, W2S(0, 0), W2S((float)mapW, (float)mapH));

    // Player at its start position (first "down" frame).
    int fsz = assets_.hasPlayer ? assets_.player.frameSize : project_.frameSize;
    ImVec2 pMin = W2S((float)project_.player.startX, (float)project_.player.startY);
    ImVec2 pMax = W2S((float)project_.player.startX + fsz, (float)project_.player.startY + fsz);
    if (showPlayer_ && spriteSheetTex_.id) {
        float u1 = (float)fsz / spriteSheetTex_.w, v1 = (float)fsz / spriteSheetTex_.h;
        dl->AddImage(spriteSheetTex_.id, pMin, pMax, ImVec2(0, 0), ImVec2(u1, v1));
    }
    NearestSampling(dl, false);

    if (showGrid_ && zoom_ >= 2.0f) {
        for (int x = 0; x <= mapW; x += 8)
            dl->AddLine(W2S((float)x, 0), W2S((float)x, (float)mapH), (x % 32 == 0) ? pal.grid | 0x30000000 : pal.grid);
        for (int y = 0; y <= mapH; y += 8)
            dl->AddLine(W2S(0, (float)y), W2S((float)mapW, (float)y), (y % 32 == 0) ? pal.grid | 0x30000000 : pal.grid);
    }
    dl->AddRect(W2S(0, 0), W2S((float)mapW, (float)mapH), GetColorU32(ImGuiCol_Border));

    if (showCamera_ && hasProject_) {
        int cx, cy;
        CameraForStart(cx, cy);
        ImVec2 a = W2S((float)cx, (float)cy), b = W2S((float)cx + 256, (float)cy + 224);
        dl->AddRect(a, b, pal.cameraFrame, 0, 0, 2.0f);
        dl->AddText(ImVec2(a.x + 4, a.y + 2), pal.cameraFrame, "SNES screen at start (256x224)");
    }

    // Player interaction
    bool overPlayer = showPlayer_ && assets_.hasPlayer && io.MousePos.x >= pMin.x && io.MousePos.x < pMax.x &&
                      io.MousePos.y >= pMin.y && io.MousePos.y < pMax.y;
    if (hovered && IsMouseClicked(ImGuiMouseButton_Left)) {
        if (overPlayer) {
            draggingPlayer_ = true;
            dragOffset_ = ImVec2(io.MousePos.x - pMin.x, io.MousePos.y - pMin.y);
            selection_ = Selection::Player;
        } else if (assets_.hasBackground) {
            selection_ = Selection::Background;
        }
    }
    if (draggingPlayer_) {
        if (IsMouseDown(ImGuiMouseButton_Left)) {
            int nx = (int)std::lround((io.MousePos.x - dragOffset_.x - o.x) / zoom_);
            int ny = (int)std::lround((io.MousePos.y - dragOffset_.y - o.y) / zoom_);
            nx = std::clamp(nx, 0, std::max(0, mapW - fsz));
            ny = std::clamp(ny, 0, std::max(0, mapH - fsz));
            if (nx != project_.player.startX || ny != project_.player.startY) {
                project_.player.startX = nx;
                project_.player.startY = ny;
                MarkDirty();
                UpdateTitle();
            }
            SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        } else {
            draggingPlayer_ = false;
        }
    } else if (overPlayer && hovered) {
        SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    if (assets_.hasPlayer && showPlayer_ && (selection_ == Selection::Player || overPlayer))
        dl->AddRect(ImVec2(pMin.x - 1, pMin.y - 1), ImVec2(pMax.x + 1, pMax.y + 1), pal.selection, 0, 0, 2.0f);

    // Empty state
    if (!hasProject_ || !assets_.hasBackground) {
        const char* msg = !hasProject_ ? "Create or open a project to begin  (File > New Project)"
                                       : "Drop a PNG here, or click  Background  in the toolbar to import level art";
        ImVec2 ts = CalcTextSize(msg);
        ImVec2 mid((c0.x + c1.x) / 2, (c0.y + c1.y) / 2);
        dl->AddRectFilled(ImVec2(mid.x - ts.x / 2 - 16, mid.y - ts.y / 2 - 12),
                          ImVec2(mid.x + ts.x / 2 + 16, mid.y + ts.y / 2 + 12), GetColorU32(ImGuiCol_PopupBg), 6);
        dl->AddText(ImVec2(mid.x - ts.x / 2, mid.y - ts.y / 2), GetColorU32(ImGuiCol_Text), msg);
    }

    // Hover readout: pixel, tile, palette
    if (hovered && assets_.hasBackground) {
        int wx = (int)std::floor((io.MousePos.x - o.x) / zoom_), wy = (int)std::floor((io.MousePos.y - o.y) / zoom_);
        if (wx >= 0 && wy >= 0 && wx < mapW && wy < mapH) {
            const auto& bg = assets_.background;
            int tx = wx / 8, ty = wy / 8, screensW = bg.mapTilesW / 32;
            snes::u16 e = bg.tilemap[((tx / 32) + (ty / 32) * screensW) * 1024 + (ty % 32) * 32 + (tx % 32)];
            char buf[160];
            std::snprintf(buf, sizeof buf, "x %d  y %d   |   map cell %d,%d   |   tile #%d  palette %d%s%s", wx, wy, tx, ty,
                          e & 0x3FF, (e >> 10) & 7, (e & 0x4000) ? "  h-flip" : "", (e & 0x8000) ? "  v-flip" : "");
            ImVec2 ts = CalcTextSize(buf);
            ImVec2 p(c0.x + 8, c1.y - ts.y - 10);
            dl->AddRectFilled(ImVec2(p.x - 6, p.y - 4), ImVec2(p.x + ts.x + 6, p.y + ts.y + 4),
                              GetColorU32(ImGuiCol_PopupBg, 0.92f), 4);
            dl->AddText(p, GetColorU32(ImGuiCol_Text), buf);
        }
    }
    dl->PopClipRect();
    End();
}

// =============================================================================
// Outliner & Details

void EditorApp::DrawOutliner() {
    using namespace ImGui;
    if (!Begin("Outliner", &showOutliner_)) { End(); return; }
    if (!hasProject_) {
        TextDisabled("No project open.");
        End();
        return;
    }
    ImGuiTreeNodeFlags base = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow;
    auto leaf = [&](const char* label, Selection s, bool enabled) {
        ImGuiTreeNodeFlags f = base | ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
        if (selection_ == s) f |= ImGuiTreeNodeFlags_Selected;
        BeginDisabled(!enabled);
        TreeNodeEx(label, f);
        if (IsItemClicked()) selection_ = s;
        EndDisabled();
    };
    ImGuiTreeNodeFlags rf = base | ImGuiTreeNodeFlags_DefaultOpen;
    if (selection_ == Selection::Project) rf |= ImGuiTreeNodeFlags_Selected;
    bool open = TreeNodeEx("##root", rf, "%s", project_.name.c_str());
    if (IsItemClicked()) selection_ = Selection::Project;
    if (open) {
        if (TreeNodeEx("Level 1", base | ImGuiTreeNodeFlags_DefaultOpen)) {
            std::string bgLabel = "Background  " + (project_.backgroundSource.empty() ? std::string("(none)")
                                                       : fs::u8path(project_.backgroundSource).filename().u8string());
            leaf(bgLabel.c_str(), Selection::Background, true);
            std::string plLabel = "Player  " + (project_.playerSource.empty() ? std::string("(none)")
                                                   : fs::u8path(project_.playerSource).filename().u8string());
            leaf(plLabel.c_str(), Selection::Player, true);
            TreePop();
        }
        if (TreeNodeEx("Audio", base | ImGuiTreeNodeFlags_DefaultOpen)) {
            std::string muLabel = "Music  " + (project_.music.midiSource.empty() ? std::string("(none)")
                                                   : fs::u8path(project_.music.midiSource).filename().u8string());
            leaf(muLabel.c_str(), Selection::Music, true);
            TreePop();
        }
        TreePop();
    }
    End();
}

void EditorApp::HelpMarker(const char* text) {
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void EditorApp::DrawDetails() {
    using namespace ImGui;
    if (!Begin("Details", &showDetails_)) { End(); return; }
    if (!hasProject_) {
        TextDisabled("Open or create a project to edit its settings.");
        End();
        return;
    }
    PushItemWidth(-GetFontSize() * 7.5f);
    switch (selection_) {
        case Selection::Project: DetailsProject(); break;
        case Selection::Background: DetailsBackground(); break;
        case Selection::Player: DetailsPlayer(); break;
        case Selection::Music: DetailsMusic(); break;
        default: TextDisabled("Select something in the Outliner or Viewport."); break;
    }
    PopItemWidth();
    End();
}

void EditorApp::DetailsProject() {
    using namespace ImGui;
    SeparatorText("Project");
    if (InputString("Name", project_.name, 64)) { MarkDirty(); UpdateTitle(); }
    if (InputString("ROM title", project_.romTitle, 21)) MarkDirty();
    HelpMarker("Stored in the cartridge header (21 characters, shown in uppercase by emulators).");
    float col[3] = {project_.backdrop[0] / 255.f, project_.backdrop[1] / 255.f, project_.backdrop[2] / 255.f};
    if (ColorEdit3("Backdrop", col)) {
        for (int i = 0; i < 3; ++i) project_.backdrop[i] = (snes::u8)std::lround(col[i] * 255);
        MarkDirty();
    }
    if (IsItemDeactivatedAfterEdit()) Defer([this] { Rebuild(); });
    HelpMarker("CGRAM color 0: shows through every transparent pixel of the background.");

    SeparatorText("Game template");
    const char* items[] = {"Top-down adventure", "Side-scrolling platformer (coming soon)",
                           "Shoot-'em-up (coming soon)"};
    int cur = 0;
    if (BeginCombo("Template", items[cur])) {
        for (int i = 0; i < 3; ++i) {
            BeginDisabled(i != 0);
            Selectable(items[i], i == cur);
            EndDisabled();
        }
        EndCombo();
    }
    TextWrapped("Top-down: the player walks in 8 directions with the D-pad, plays a 4-direction walk animation, "
                "and the camera follows across the level. Events, collision and NPCs come next.");
    SeparatorText("Output");
    TextDisabled("Format");
    SameLine(GetFontSize() * 7);
    Text("LoROM, 256 KB, NTSC");
    TextDisabled("Saved to");
    SameLine(GetFontSize() * 7);
    TextWrapped("%s", DefaultRomPath().c_str());
}

void EditorApp::DetailsBackground() {
    using namespace ImGui;
    SeparatorText("Background (BG1, Mode 1, 4bpp)");
    TextDisabled("Source");
    SameLine();
    TextWrapped("%s", project_.backgroundSource.empty() ? "(none)" : project_.backgroundSource.c_str());
    if (Button("Browse...")) BrowseImport(AssetRole::Background);
    SameLine();
    BeginDisabled(project_.backgroundSource.empty());
    if (Button("Reimport")) Defer([this] { Rebuild(); });
    SameLine();
    if (Button("Show in Explorer")) platform::RevealInExplorer(project_.Resolve(project_.backgroundSource));
    SameLine();
    if (Button("Remove")) {
        project_.backgroundSource.clear();
        MarkDirty();
        Defer([this] { Rebuild(); });
    }
    EndDisabled();

    if (!assets_.hasBackground) {
        Spacing();
        TextWrapped("Import a PNG up to 512x512. SNES rules: art is cut into 8x8 tiles, each tile can use 15 colors "
                    "+ transparent, and the whole layer shares 8 palettes. Repeated tiles (even mirrored ones) "
                    "are stored once.");
        return;
    }
    const auto& bg = assets_.background;
    SeparatorText("Hardware budget");
    char buf[64];
    std::snprintf(buf, sizeof buf, "%d / 1024 unique tiles", (int)bg.tiles.size());
    ProgressBar(bg.tiles.size() / 1024.0f, ImVec2(-1, 0), buf);
    std::snprintf(buf, sizeof buf, "%d / 8 palettes", (int)bg.palettes.size());
    ProgressBar(bg.palettes.size() / 8.0f, ImVec2(-1, 0), buf);
    if (BeginTable("bgstats", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        auto row = [](const char* k, const std::string& v) {
            TableNextRow();
            TableNextColumn();
            TextDisabled("%s", k);
            TableNextColumn();
            TextUnformatted(v.c_str());
        };
        row("Level size", std::to_string(bg.imageW) + " x " + std::to_string(bg.imageH) + " px");
        row("Tile map", std::to_string(bg.mapTilesW) + " x " + std::to_string(bg.mapTilesH) + " tiles");
        row("Tile data", std::to_string(bg.tiles.size() * 32) + " bytes");
        row("Map data", std::to_string(bg.tilemap.size() * 2) + " bytes");
        row("Color-reduced tiles", std::to_string(bg.reducedTiles));
        row("Palette-remapped tiles", std::to_string(bg.remappedTiles));
        EndTable();
    }
    if (!bg.warnings.empty()) {
        SeparatorText("Warnings");
        for (auto& w : bg.warnings) TextColored(ImColor(theme::Colors().warn), "%s", w.c_str());
    }
}

void EditorApp::DetailsPlayer() {
    using namespace ImGui;
    SeparatorText("Player sprite sheet");
    TextDisabled("Source");
    SameLine();
    TextWrapped("%s", project_.playerSource.empty() ? "(none)" : project_.playerSource.c_str());
    if (Button("Browse...")) BrowseImport(AssetRole::Player);
    SameLine();
    BeginDisabled(project_.playerSource.empty());
    if (Button("Reimport")) Defer([this] { Rebuild(); });
    SameLine();
    if (Button("Show in Explorer")) platform::RevealInExplorer(project_.Resolve(project_.playerSource));
    SameLine();
    if (Button("Remove")) {
        project_.playerSource.clear();
        MarkDirty();
        Defer([this] { Rebuild(); });
    }
    EndDisabled();

    SeparatorText("Sheet layout");
    int sizeIdx = project_.frameSize == 32 ? 1 : 0;
    const char* sizes[] = {"16 x 16", "32 x 32"};
    if (Combo("Frame size", &sizeIdx, sizes, 2)) {
        project_.frameSize = sizeIdx ? 32 : 16;
        MarkDirty();
        Defer([this] { Rebuild(); });
    }
    if (SliderInt("Frames / direction", &project_.framesPerDir, 1, 4)) {
        MarkDirty();
        Defer([this] { Rebuild(); });
    }
    HelpMarker("Number of columns in the sheet. Column 1 is also the standing pose.");
    if (Checkbox("Mirror Left for Right", &project_.player.mirrorRight)) MarkDirty();
    HelpMarker(project_.player.mirrorRight
                   ? "Rows in the sheet: Down, Left, Up. Right is Left flipped by the SNES (no extra VRAM)."
                   : "Rows in the sheet: Down, Left, Right, Up. Missing rows fall back to Down.");

    SeparatorText("Gameplay");
    if (SliderInt("Walk speed", &project_.player.speed, 1, 4, "%d px/frame")) MarkDirty();
    if (SliderInt("Animation delay", &project_.player.animDelay, 2, 30, "%d frames")) MarkDirty();
    HelpMarker("How many 60 Hz frames each walk frame is held for.");
    int pos[2] = {project_.player.startX, project_.player.startY};
    if (DragInt2("Start position", pos, 1.0f, 0, 512)) {
        project_.player.startX = pos[0];
        project_.player.startY = pos[1];
        MarkDirty();
    }
    HelpMarker("You can also drag the player in the Viewport.");

    if (assets_.hasPlayer) {
        const auto& s = assets_.player;
        SeparatorText("Hardware budget");
        char buf[64];
        std::snprintf(buf, sizeof buf, "%d / 15 colors", s.palette.used - 1);
        ProgressBar((s.palette.used - 1) / 15.0f, ImVec2(-1, 0), buf);
        std::snprintf(buf, sizeof buf, "%d / 256 sprite tiles", s.objTilesUsed);
        ProgressBar(s.objTilesUsed / 256.0f, ImVec2(-1, 0), buf);
        if (s.usedColorKey) TextDisabled("Transparency: top-left pixel color used as the key.");
        for (auto& w : s.warnings) TextColored(ImColor(theme::Colors().warn), "%s", w.c_str());
    }
}

// =============================================================================
// Content Browser

std::vector<std::string> EditorApp::ScanAssetFolder() const {
    std::vector<std::string> files;
    if (!hasProject_) return files;
    std::error_code ec;
    fs::path dir = fs::u8path(project_.Folder()) / "assets";
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && IsImageFile(it->path())) files.push_back(it->path().u8string());
    std::sort(files.begin(), files.end());
    return files;
}

void EditorApp::DrawContentBrowser() {
    using namespace ImGui;
    if (!Begin("Content Browser", &showContent_)) { End(); return; }
    if (!hasProject_) {
        TextDisabled("No project open.");
        End();
        return;
    }
    static std::vector<std::string> files;
    static double nextScan = 0;
    if (GetTime() >= nextScan) {
        files = ScanAssetFolder();
        nextScan = GetTime() + 1.5;
    }
    if (Button("Import Background...")) BrowseImport(AssetRole::Background);
    SameLine();
    if (Button("Import Sprite Sheet...")) BrowseImport(AssetRole::Player);
    SameLine();
    if (Button("Open Folder")) platform::RevealInExplorer((fs::u8path(project_.Folder()) / "assets").u8string());
    SameLine();
    TextDisabled("assets/   - right-click a file to assign it, or drag PNGs from Explorer onto the window");
    Separator();

    BeginChild("##grid");
    float cell = GetFontSize() * 7.0f;
    int cols = std::max(1, (int)(GetContentRegionAvail().x / (cell + GetStyle().ItemSpacing.x)));
    int i = 0;
    std::string bgAbs = project_.Resolve(project_.backgroundSource), plAbs = project_.Resolve(project_.playerSource);
    std::error_code ec;
    for (auto& f : files) {
        if (i % cols) SameLine();
        PushID(f.c_str());
        BeginGroup();
        const Texture& t = Thumbnail(f);
        ImVec2 p = GetCursorScreenPos();
        bool clicked = InvisibleButton("##thumb", ImVec2(cell, cell));
        bool hov = IsItemHovered();
        ImDrawList* dl = GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + cell, p.y + cell),
                          GetColorU32(hov ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), 6);
        if (t.id) {
            float s = std::min((cell - 12) / t.w, (cell - 12) / t.h);
            if (s >= 1) s = std::floor(s);
            ImVec2 sz(t.w * s, t.h * s), a(p.x + (cell - sz.x) / 2, p.y + (cell - sz.y) / 2);
            NearestSampling(dl, true);
            dl->AddImage(t.id, a, ImVec2(a.x + sz.x, a.y + sz.y));
            NearestSampling(dl, false);
        }
        bool isBg = fs::equivalent(fs::u8path(f), fs::u8path(bgAbs), ec);
        bool isPl = fs::equivalent(fs::u8path(f), fs::u8path(plAbs), ec);
        if (isBg || isPl) {
            const char* tag = isBg ? "BG" : "PLAYER";
            ImVec2 ts = CalcTextSize(tag);
            dl->AddRectFilled(ImVec2(p.x + 4, p.y + 4), ImVec2(p.x + ts.x + 12, p.y + ts.y + 6), theme::Colors().accent, 4);
            dl->AddText(ImVec2(p.x + 8, p.y + 5), IM_COL32_WHITE, tag);
        }
        std::string name = fs::u8path(f).filename().u8string();
        PushTextWrapPos(GetCursorPosX() + cell);
        TextUnformatted(name.c_str());
        PopTextWrapPos();
        EndGroup();
        if (clicked && IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            droppedFile_ = f;
            openDropChoice_ = true;
        }
        if (BeginPopupContextItem("##ctx")) {
            if (MenuItem("Use as Background")) ImportImage(AssetRole::Background, f);
            if (MenuItem("Use as Player Sprite Sheet")) ImportImage(AssetRole::Player, f);
            Separator();
            if (MenuItem("Show in Explorer")) platform::RevealInExplorer(f);
            EndPopup();
        }
        if (hov && t.id) SetTooltip("%s\n%d x %d px", name.c_str(), t.w, t.h);
        PopID();
        ++i;
    }
    if (files.empty()) TextDisabled("No images in assets/ yet.");
    EndChild();
    End();
}

// =============================================================================
// Sprite Animator

void EditorApp::DrawSpriteAnimator() {
    using namespace ImGui;
    if (!Begin("Sprite Animator", &showAnimator_)) { End(); return; }
    if (!assets_.hasPlayer || !spriteSheetTex_.id) {
        TextDisabled("Import a player sprite sheet to preview its walk cycles.");
        End();
        return;
    }
    const auto& s = assets_.player;
    const auto& ps = project_.player;
    int step = (int)(animTime_ * 60.0 / std::max(1, ps.animDelay)) % std::max(1, s.framesPerDir);
    float scale = std::max(2.0f, std::floor(GetFontSize() * 4.5f / s.frameSize));
    float box = s.frameSize * scale;
    ImDrawList* dl = GetWindowDrawList();
    NearestSampling(dl, true);
    for (int d = 0; d < 4; ++d) {
        int row = d;
        bool flip = false;
        if (ps.mirrorRight) {
            static const int rows3[4] = {0, 1, 1, 2};
            row = rows3[d];
            flip = d == 2;
        }
        if (row >= s.rows) row = 0;
        float u0 = (float)(step * s.frameSize) / spriteSheetTex_.w, u1 = (float)((step + 1) * s.frameSize) / spriteSheetTex_.w;
        float v0 = (float)(row * s.frameSize) / spriteSheetTex_.h, v1 = (float)((row + 1) * s.frameSize) / spriteSheetTex_.h;
        if (flip) std::swap(u0, u1);
        if (d) SameLine();
        BeginGroup();
        ImVec2 p = GetCursorScreenPos();
        dl->AddRectFilled(p, ImVec2(p.x + box + 8, p.y + box + 8), theme::Colors().checkerA, 6);
        dl->AddImage(spriteSheetTex_.id, ImVec2(p.x + 4, p.y + 4), ImVec2(p.x + 4 + box, p.y + 4 + box), ImVec2(u0, v0),
                     ImVec2(u1, v1));
        Dummy(ImVec2(box + 8, box + 8));
        Text("%s%s", kDirNames[d], flip ? " (mirrored)" : "");
        EndGroup();
    }
    NearestSampling(dl, false);
    SameLine(0, GetFontSize() * 2);
    BeginGroup();
    TextDisabled("Speed: %d frames per step (%.1f steps/s)", ps.animDelay, 60.0f / std::max(1, ps.animDelay));
    TextDisabled("Sheet: %d row(s) x %d frame(s), %dx%d px", s.rows, s.framesPerDir, s.frameSize, s.frameSize);
    Spacing();
    Image(spriteSheetTex_.id, ImVec2(spriteSheetTex_.w * 2.0f, spriteSheetTex_.h * 2.0f));
    EndGroup();
    End();
}

// =============================================================================
// VRAM viewer

void EditorApp::DrawVram() {
    using namespace ImGui;
    if (!Begin("VRAM", &showVram_)) { End(); return; }
    float sw = std::max(10.0f, std::floor((GetContentRegionAvail().x - GetFontSize() * 3) / 16));
    ImDrawList* dl = GetWindowDrawList();
    auto swatchRow = [&](const char* label, const snes::Palette16* pal) {
        TextDisabled("%s", label);
        SameLine(GetFontSize() * 2.6f);
        ImVec2 p = GetCursorScreenPos();
        for (int i = 0; i < 16; ++i) {
            ImVec2 a(p.x + i * sw, p.y), b(a.x + sw - 1, a.y + sw - 1);
            if (pal && i > 0 && i < pal->used) {
                dl->AddRectFilled(a, b, ToU32(snes::FromBGR555(pal->colors[i])));
                if (IsMouseHoveringRect(a, b)) {
                    snes::RGBA c = snes::FromBGR555(pal->colors[i]);
                    SetTooltip("Color %d\nBGR555 $%04X\nRGB %d, %d, %d", i, pal->colors[i], c.r, c.g, c.b);
                }
            } else {
                dl->AddRect(a, b, GetColorU32(ImGuiCol_Border));
                if (i == 0) dl->AddLine(a, b, GetColorU32(ImGuiCol_Border));
            }
        }
        Dummy(ImVec2(sw * 16, sw));
    };
    SeparatorText("Background palettes  (CGRAM 0-127)");
    for (int p = 0; p < 8; ++p) {
        char l[8];
        std::snprintf(l, sizeof l, "BG%d", p);
        const snes::Palette16* pal =
            assets_.hasBackground && p < (int)assets_.background.palettes.size() ? &assets_.background.palettes[p] : nullptr;
        swatchRow(l, pal);
    }
    SeparatorText("Sprite palette  (CGRAM 128-143)");
    swatchRow("OBJ0", assets_.hasPlayer ? &assets_.player.palette : nullptr);

    auto tileView = [&](const char* title, const Texture& t) {
        SeparatorText(title);
        if (!t.id) { TextDisabled("(empty)"); return; }
        float s = std::max(1.0f, std::floor(GetContentRegionAvail().x / t.w));
        s = std::min(s, 3.0f);
        ImVec2 p = GetCursorScreenPos();
        dl->AddRectFilled(p, ImVec2(p.x + t.w * s, p.y + t.h * s), theme::Colors().checkerB);
        NearestSampling(dl, true);
        dl->AddImage(t.id, p, ImVec2(p.x + t.w * s, p.y + t.h * s));
        NearestSampling(dl, false);
        Dummy(ImVec2(t.w * s, t.h * s));
    };
    tileView("BG1 tiles  (VRAM $0000)", bgTilesTex_);
    tileView("Sprite tiles  (VRAM $6000)", objTilesTex_);

    SeparatorText("VRAM usage (64 KB)");
    int used = 0;
    if (assets_.hasBackground) used += (int)(assets_.background.tiles.size() * 32 + assets_.background.tilemap.size() * 2);
    if (assets_.hasPlayer) used += assets_.player.objTilesUsed * 32;
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.1f / 64 KB", used / 1024.0f);
    ProgressBar(used / 65536.0f, ImVec2(-1, 0), buf);
    End();
}

// =============================================================================
// Output Log

void EditorApp::DrawOutputLog() {
    using namespace ImGui;
    if (!Begin("Output Log", &showLog_)) { End(); return; }
    if (Button("Clear")) log_.clear();
    SameLine();
    if (Button("Copy All")) {
        std::string all;
        for (auto& e : log_) all += e.time + "  " + e.text + "\n";
        SetClipboardText(all.c_str());
    }
    Separator();
    BeginChild("##log", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    const auto& pal = theme::Colors();
    for (auto& e : log_) {
        TextDisabled("%s", e.time.c_str());
        SameLine();
        if (e.level == LogLine::Error) TextColored(ImColor(pal.error), "Error: %s", e.text.c_str());
        else if (e.level == LogLine::Warning) TextColored(ImColor(pal.warn), "Warning: %s", e.text.c_str());
        else TextUnformatted(e.text.c_str());
    }
    if (logScrollToBottom_) {
        SetScrollHereY(1.0f);
        logScrollToBottom_ = false;
    }
    EndChild();
    End();
}

// =============================================================================
// Popups

void EditorApp::DrawPopups() {
    using namespace ImGui;
    ImVec2 center = GetMainViewport()->GetCenter();

    if (openWelcome_) { OpenPopup("Welcome to SNESCuri"); openWelcome_ = false; }
    if (openUnsaved_) { OpenPopup("Unsaved changes"); openUnsaved_ = false; }
    if (openPrefs_) { OpenPopup("Preferences"); openPrefs_ = false; }
    if (openAbout_) { OpenPopup("About SNESCuri"); openAbout_ = false; }
    if (openLimits_) { OpenPopup("SNES Art Limits"); openLimits_ = false; }
    if (openDropChoice_) { OpenPopup("Use image as..."); openDropChoice_ = false; }

    SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    SetNextWindowSize(ImVec2(GetFontSize() * 34, 0), ImGuiCond_Appearing);
    if (BeginPopupModal("Welcome to SNESCuri", nullptr, ImGuiWindowFlags_NoResize)) {
        if (fontBold_) PushFont(fontBold_, GetStyle().FontSizeBase * 1.5f);
        TextUnformatted("SNESCuri");
        if (fontBold_) PopFont();
        TextDisabled("Make Super Nintendo games: import art, place your hero, press Play.");
        Spacing();
        float bw = GetContentRegionAvail().x;
        if (Button("New Project...", ImVec2(bw, 0))) { CloseCurrentPopup(); NewProjectDialog(); }
        if (Button("Open Project...", ImVec2(bw, 0))) { CloseCurrentPopup(); OpenProjectDialog(); }
        std::error_code ec;
        std::string example = (fs::u8path(platform::ExeDir()) / "examples" / "Meadow" / "Meadow.snesproj").u8string();
        if (fs::exists(fs::u8path(example), ec) && Button("Open Example: Meadow", ImVec2(bw, 0))) {
            CloseCurrentPopup();
            OpenProject(example);
        }
        if (!settings_.recent.empty()) {
            SeparatorText("Recent");
            for (auto& r : settings_.recent) {
                if (Selectable(r.c_str())) {
                    CloseCurrentPopup();
                    OpenProject(r);
                    break;
                }
            }
        }
        Separator();
        Checkbox("Show at startup", &settings_.showWelcome);
        SameLine(GetContentRegionAvail().x - GetFontSize() * 3);
        if (Button("Close")) { SaveSettings(); CloseCurrentPopup(); }
        EndPopup();
    }

    SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        Text("Save changes to \"%s\" first?", project_.name.c_str());
        Spacing();
        if (Button("Save", ImVec2(GetFontSize() * 7, 0))) {
            CloseCurrentPopup();
            if (SaveProject() && afterUnsaved_) afterUnsaved_();
            afterUnsaved_ = nullptr;
        }
        SameLine();
        if (Button("Don't Save", ImVec2(GetFontSize() * 7, 0))) {
            CloseCurrentPopup();
            dirty_ = false;
            if (afterUnsaved_) afterUnsaved_();
            afterUnsaved_ = nullptr;
        }
        SameLine();
        if (Button("Cancel", ImVec2(GetFontSize() * 7, 0)) || IsKeyPressed(ImGuiKey_Escape)) {
            CloseCurrentPopup();
            afterUnsaved_ = nullptr;
        }
        EndPopup();
    }

    SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    SetNextWindowSize(ImVec2(GetFontSize() * 36, 0), ImGuiCond_Appearing);
    if (BeginPopupModal("Preferences", nullptr, ImGuiWindowFlags_NoResize)) {
        SeparatorText("Emulator for Play (F5)");
        TextWrapped("%s", settings_.emulatorPath.empty()
                              ? "Not set: Play opens the ROM with whatever program Windows uses for .sfc files."
                              : settings_.emulatorPath.c_str());
        if (Button("Choose emulator .exe...")) {
            std::string p = platform::OpenFileDialog("Choose your SNES emulator", "Programs", "*.exe");
            if (!p.empty()) settings_.emulatorPath = p;
        }
        SameLine();
        if (Button("Use Windows default")) settings_.emulatorPath.clear();
        TextDisabled("Tested with bsnes, Mesen and snes9x.");
        SeparatorText("Appearance");
        int t = settings_.theme;
        if (RadioButton("SNES Dark", t == 0)) ApplyTheme(0);
        SameLine();
        if (RadioButton("SNES Console (light)", t == 1)) ApplyTheme(1);
        Checkbox("Show welcome screen at startup", &settings_.showWelcome);
        Spacing();
        if (Button("Done", ImVec2(GetFontSize() * 6, 0))) {
            SaveSettings();
            CloseCurrentPopup();
        }
        EndPopup();
    }

    SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (BeginPopupModal("About SNESCuri", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        Text("SNESCuri 0.2 - Music");
        TextDisabled("A Super Nintendo game editor. Exports 256 KB LoROM .sfc files.");
        Spacing();
        TextUnformatted("Uses Dear ImGui (MIT) and stb_image (public domain).");
        Spacing();
        if (Button("Close", ImVec2(GetFontSize() * 6, 0))) CloseCurrentPopup();
        EndPopup();
    }

    SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    SetNextWindowSize(ImVec2(GetFontSize() * 38, 0), ImGuiCond_Appearing);
    if (BeginPopupModal("SNES Art Limits", nullptr, ImGuiWindowFlags_NoResize)) {
        if (BeginTable("limits", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
            auto row = [](const char* a, const char* b) {
                TableNextRow();
                TableNextColumn();
                TextUnformatted(a);
                TableNextColumn();
                TextWrapped("%s", b);
            };
            row("Screen", "256 x 224 pixels (NTSC)");
            row("Colors", "15-bit: 32 levels per channel. The editor snaps every pixel to this.");
            row("Background tiles", "8 x 8 px. Up to 1024 unique tiles per layer; mirrored copies are free.");
            row("Background palettes", "8 palettes x 15 colors (+ transparent). One palette per 8x8 tile.");
            row("Level size", "Up to 512 x 512 px for one layer in this template.");
            row("Sprites", "16x16 or 32x32 frames, 15 colors + transparent per palette.");
            row("Transparency", "PNG alpha, or the sheet's top-left pixel color when there is no alpha.");
            EndTable();
        }
        Spacing();
        if (Button("Close", ImVec2(GetFontSize() * 6, 0))) CloseCurrentPopup();
        EndPopup();
    }

    SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (BeginPopupModal("Use image as...", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        Text("%s", fs::u8path(droppedFile_).filename().u8string().c_str());
        Spacing();
        if (!hasProject_) TextColored(ImColor(theme::Colors().warn), "Create or open a project first.");
        BeginDisabled(!hasProject_);
        if (Button("Background", ImVec2(GetFontSize() * 9, 0))) {
            ImportImage(AssetRole::Background, droppedFile_);
            CloseCurrentPopup();
        }
        SameLine();
        if (Button("Player sprite sheet", ImVec2(GetFontSize() * 9, 0))) {
            ImportImage(AssetRole::Player, droppedFile_);
            CloseCurrentPopup();
        }
        EndDisabled();
        SameLine();
        if (Button("Cancel") || IsKeyPressed(ImGuiKey_Escape)) CloseCurrentPopup();
        EndPopup();
    }
}
