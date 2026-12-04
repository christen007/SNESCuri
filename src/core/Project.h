// SNESCuri project model (.snesproj, JSON) and the asset build step shared by
// the editor and the command-line exporter.
#pragma once
#include <string>
#include <vector>

#include "Midi.h"
#include "Music.h"
#include "Rom.h"
#include "Snes.h"

namespace snes {

struct Project {
    std::string path;  // absolute path of the .snesproj file ("" = unsaved)
    std::string name = "Untitled Game";
    std::string romTitle = "SNESCURI GAME";
    std::string templateId = "topdown";
    u8 backdrop[3] = {16, 16, 24};

    // Level 1
    std::string backgroundSource;  // relative to the project folder

    // Player
    std::string playerSource;
    int frameSize = 16;
    int framesPerDir = 3;
    PlayerSettings player;  // enabled is derived from playerSource

    // Music
    music::Settings music;

    std::string Folder() const;
    std::string Resolve(const std::string& rel) const;     // project-relative -> absolute
    std::string MakeRelative(const std::string& abs) const;

    bool Save(std::string& error) const;
    static bool Load(const std::string& file, Project& out, std::string& error);
};

struct LogLine {
    enum Level { Info, Warning, Error } level = Info;
    std::string text;
};

// Everything the editor shows and the exporter needs, rebuilt from source art.
struct CompiledAssets {
    bool hasBackground = false;
    Image backgroundSource;
    BackgroundResult background;
    Image backgroundPreview;  // exactly what the SNES will show

    bool hasPlayer = false;
    Image playerSource;
    SpriteSheetResult player;

    bool hasMusic = false;
    midi::File midi;
    music::Build music;

    std::vector<LogLine> log;
};

void CompileAssets(const Project& p, CompiledAssets& out);   // art + music
void CompileMusic(const Project& p, CompiledAssets& out);    // music only (faster when only music changed)
BuildResult ExportRom(const Project& p, const CompiledAssets& a);

}  // namespace snes
