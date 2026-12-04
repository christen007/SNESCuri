#include "Project.h"

#include <filesystem>
#include <fstream>
#include <sstream>

#include "ImageIO.h"
#include "Json.h"

namespace fs = std::filesystem;

namespace snes {

std::string Project::Folder() const {
    if (path.empty()) return fs::current_path().string();
    return fs::path(path).parent_path().string();
}

std::string Project::Resolve(const std::string& rel) const {
    if (rel.empty()) return rel;
    fs::path p = fs::u8path(rel);
    if (p.is_absolute()) return p.u8string();
    return (fs::u8path(Folder()) / p).lexically_normal().u8string();
}

std::string Project::MakeRelative(const std::string& abs) const {
    if (path.empty()) return abs;
    std::error_code ec;
    fs::path rel = fs::relative(fs::u8path(abs), fs::u8path(Folder()), ec);
    if (ec || rel.empty()) return abs;
    return rel.generic_u8string();
}

bool Project::Save(std::string& error) const {
    json::Value root = json::Value::MakeObject();
    root["format"] = "snescuri-project";
    root["version"] = 1;
    root["name"] = name;
    root["romTitle"] = romTitle;
    root["template"] = templateId;
    json::Value bd = json::Value::MakeArray();
    for (u8 c : backdrop) bd.arr.push_back(json::Value((int)c));
    root["backdrop"] = bd;
    json::Value& lvl = root["level"];
    lvl["background"] = backgroundSource;
    json::Value& pl = root["player"];
    pl["spriteSheet"] = playerSource;
    pl["frameSize"] = frameSize;
    pl["framesPerDirection"] = framesPerDir;
    pl["mirrorRight"] = player.mirrorRight;
    pl["startX"] = player.startX;
    pl["startY"] = player.startY;
    pl["speed"] = player.speed;
    pl["animDelay"] = player.animDelay;

    std::ofstream f(fs::u8path(path), std::ios::binary);
    if (!f) { error = "Cannot write " + path; return false; }
    f << json::Write(root);
    return (bool)f;
}

bool Project::Load(const std::string& file, Project& out, std::string& error) {
    std::ifstream f(fs::u8path(file), std::ios::binary);
    if (!f) { error = "Cannot open " + file; return false; }
    std::stringstream ss;
    ss << f.rdbuf();
    json::Value root;
    if (!json::Parse(ss.str(), root, error)) { error = "Project file is not valid JSON: " + error; return false; }
    const json::Value* fmt = root.find("format");
    if (!fmt || fmt->asString() != "snescuri-project") { error = "Not a SNESCuri project file."; return false; }

    Project p;
    p.path = fs::absolute(fs::u8path(file)).u8string();
    if (auto v = root.find("name")) p.name = v->asString(p.name);
    if (auto v = root.find("romTitle")) p.romTitle = v->asString(p.romTitle);
    if (auto v = root.find("template")) p.templateId = v->asString(p.templateId);
    if (auto v = root.find("backdrop"); v && v->type == json::Value::Array && v->arr.size() == 3)
        for (int i = 0; i < 3; ++i) p.backdrop[i] = (u8)v->arr[i].asInt(0);
    if (auto lvl = root.find("level"))
        if (auto v = lvl->find("background")) p.backgroundSource = v->asString();
    if (auto pl = root.find("player")) {
        if (auto v = pl->find("spriteSheet")) p.playerSource = v->asString();
        if (auto v = pl->find("frameSize")) p.frameSize = v->asInt(16);
        if (auto v = pl->find("framesPerDirection")) p.framesPerDir = v->asInt(3);
        if (auto v = pl->find("mirrorRight")) p.player.mirrorRight = v->asBool();
        if (auto v = pl->find("startX")) p.player.startX = v->asInt(64);
        if (auto v = pl->find("startY")) p.player.startY = v->asInt(64);
        if (auto v = pl->find("speed")) p.player.speed = v->asInt(1);
        if (auto v = pl->find("animDelay")) p.player.animDelay = v->asInt(8);
    }
    out = p;
    return true;
}

// ---------------------------------------------------------------------------

void CompileAssets(const Project& p, CompiledAssets& a) {
    a = CompiledAssets{};
    auto log = [&](LogLine::Level l, const std::string& t) { a.log.push_back({l, t}); };
    const u16 backdrop = ToBGR555(p.backdrop[0], p.backdrop[1], p.backdrop[2]);

    if (!p.backgroundSource.empty()) {
        std::string err;
        if (!LoadImageFile(p.Resolve(p.backgroundSource), a.backgroundSource, err)) {
            log(LogLine::Error, "Background: " + err);
        } else {
            a.background = ConvertBackground(a.backgroundSource);
            for (auto& w : a.background.warnings) log(LogLine::Warning, "Background: " + w);
            if (!a.background.ok) {
                log(LogLine::Error, "Background: " + a.background.error);
            } else {
                a.hasBackground = true;
                a.backgroundPreview = RenderBackground(a.background, backdrop);
                log(LogLine::Info, "Background converted: " + std::to_string(a.background.imageW) + "x" +
                                       std::to_string(a.background.imageH) + ", " +
                                       std::to_string(a.background.tiles.size()) + " tiles, " +
                                       std::to_string(a.background.palettes.size()) + " palettes.");
            }
        }
    }

    if (!p.playerSource.empty()) {
        std::string err;
        if (!LoadImageFile(p.Resolve(p.playerSource), a.playerSource, err)) {
            log(LogLine::Error, "Player: " + err);
        } else {
            a.player = ConvertSpriteSheet(a.playerSource, p.frameSize, p.framesPerDir);
            for (auto& w : a.player.warnings) log(LogLine::Warning, "Player: " + w);
            if (!a.player.ok) {
                log(LogLine::Error, "Player: " + a.player.error);
            } else {
                a.hasPlayer = true;
                log(LogLine::Info, "Player converted: " + std::to_string(a.player.rows) + " direction row(s) x " +
                                       std::to_string(a.player.framesPerDir) + " frame(s), " +
                                       std::to_string(a.player.palette.used - 1) + " colors" +
                                       (a.player.usedColorKey ? " (top-left pixel used as transparent key)." : "."));
            }
        }
    }
}

BuildResult ExportRom(const Project& p, const CompiledAssets& a) {
    GameBuildInput in;
    in.title = p.romTitle;
    in.backdrop = ToBGR555(p.backdrop[0], p.backdrop[1], p.backdrop[2]);
    in.background = a.hasBackground ? &a.background : nullptr;
    in.player = a.hasPlayer ? &a.player : nullptr;
    in.playerSettings = p.player;
    in.playerSettings.enabled = a.hasPlayer;
    return BuildRom(in);
}

}  // namespace snes
