#pragma once
#include <ctime>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "core/Project.h"
#include "imgui.h"

class EditorApp {
public:
    void Init(float dpiScale);
    void Shutdown();
    void Frame();

    void OnFilesDropped(const std::vector<std::string>& files);
    bool RequestClose();  // false = a "save changes?" prompt is shown first
    bool ShouldQuit() const { return quit_; }
    void ForceQuit() { quit_ = true; }

private:
    enum class Selection { None, Project, Background, Player, Music };
    enum class AssetRole { Background, Player };

    struct Texture {
        ImTextureID id = (ImTextureID)0;
        int w = 0, h = 0;
    };
    struct LogEntry {
        snes::LogLine::Level level;
        std::string time;
        std::string text;
    };
    struct Settings {
        std::string emulatorPath;
        int theme = 0;
        std::vector<std::string> recent;
        bool showWelcome = true;
    };

    // ---- frame parts ----
    void ProcessDeferred();
    void HandleShortcuts();
    void DrawMenuBar();
    void DrawToolbar();
    void DrawStatusBar();
    void BuildDefaultLayout(ImGuiID dockspace);
    void DrawViewport();
    void DrawOutliner();
    void DrawDetails();
    void DrawContentBrowser();
    void DrawVram();
    void DrawOutputLog();
    void DrawSpriteAnimator();
    void DrawPopups();
    void DrawMusicPanel();

    void DetailsProject();
    void DetailsBackground();
    void DetailsPlayer();
    void DetailsMusic();

    // ---- actions ----
    void NewProjectDialog();
    void OpenProjectDialog();
    void OpenProject(const std::string& path);
    bool SaveProject();
    bool SaveProjectAs();
    void ImportImage(AssetRole role, const std::string& path);
    void BrowseImport(AssetRole role);
    void Rebuild();
    bool ExportTo(const std::string& romPath);
    void ExportDialog();
    void Play();
    void CheckHotReload();
    void RebuildMusic();
    void ImportMidi(const std::string& path);
    void BrowseMidi();
    void AddSample(const std::string& path);
    void BrowseSample();
    void PlayPreview(double fromSeconds);
    void StopPreview();
    std::string InstrumentLabel(const std::string& id, int channel) const;
    void MarkDirty() { dirty_ = true; }
    void Defer(std::function<void()> fn) { deferred_.push_back(std::move(fn)); }

    // ---- helpers ----
    void Log(snes::LogLine::Level level, const std::string& text);
    void UpdateTextures();
    void FreeTextures();
    void UpdateTitle();
    void LoadSettings();
    void SaveSettings();
    void AddRecent(const std::string& path);
    Texture MakeTexture(const snes::Image& img);
    void FreeTexture(Texture& t);
    std::string CopyIntoProject(const std::string& path);
    std::string DefaultRomPath() const;
    void ApplyTheme(int which);
    bool ToolbarButton(const char* id, const char* label, const char* tip, int icon);
    void HelpMarker(const char* text);
    void CameraForStart(int& cx, int& cy) const;
    std::vector<std::string> ScanAssetFolder() const;
    const Texture& Thumbnail(const std::string& path);

    // ---- state ----
    float dpi_ = 1.0f;
    bool quit_ = false;
    bool hasProject_ = false;
    bool dirty_ = false;
    snes::Project project_;
    snes::CompiledAssets assets_;
    Selection selection_ = Selection::None;
    Settings settings_;
    std::string iniPath_;
    std::vector<std::function<void()>> deferred_;
    std::vector<LogEntry> log_;
    bool logScrollToBottom_ = false;
    ImFont* fontBold_ = nullptr;

    // textures
    Texture bgTex_, spriteSheetTex_, bgTilesTex_, objTilesTex_;
    std::map<std::string, Texture> thumbs_;
    std::map<std::string, std::filesystem::file_time_type> thumbTimes_;

    // viewport
    float zoom_ = 2.0f;
    ImVec2 pan_ = ImVec2(24, 24);
    bool showGrid_ = false;
    bool showCamera_ = true;
    bool showPlayer_ = true;
    bool draggingPlayer_ = false;
    ImVec2 dragOffset_;
    bool fitRequested_ = true;

    // animation preview
    double animTime_ = 0;
    int previewDir_ = 0;

    // hot reload
    double nextReloadCheck_ = 0;
    std::filesystem::file_time_type bgTime_{}, playerTime_{}, midiTime_{};
    std::map<std::string, std::filesystem::file_time_type> sampleTimes_;

    // music preview
    std::vector<int16_t> previewPcm_;

    // popups
    bool openUnsaved_ = false;
    std::function<void()> afterUnsaved_;
    bool openPrefs_ = false;
    bool openAbout_ = false;
    bool openLimits_ = false;
    bool openDropChoice_ = false;
    bool openWelcome_ = false;
    std::string droppedFile_;
    bool layoutReset_ = false;

    // panel visibility
    bool showViewport_ = true, showOutliner_ = true, showDetails_ = true, showContent_ = true, showVram_ = true,
         showLog_ = true, showAnimator_ = true, showMusic_ = true;
};
