#include "Project.h"

#include <algorithm>
#include <cstdio>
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
    json::Value& mu = root["music"];
    mu["midi"] = music.midiSource;
    mu["masterVolume"] = music.masterVolume;
    json::Value chans = json::Value::MakeArray();
    for (const auto& c : music.channels) {
        json::Value v = json::Value::MakeObject();
        v["channel"] = c.channel + 1;
        v["instrument"] = c.instrument;
        v["volume"] = c.volume;
        v["transpose"] = c.transpose;
        v["mute"] = c.mute;
        chans.arr.push_back(v);
    }
    mu["channels"] = chans;
    json::Value smps = json::Value::MakeArray();
    for (const auto& c : music.samples) {
        json::Value v = json::Value::MakeObject();
        v["source"] = c.source;
        v["rootNote"] = c.rootNote;
        v["useFileRoot"] = c.useFileRoot;
        v["loop"] = c.loop;
        v["useFileLoop"] = c.useFileLoop;
        v["rate"] = c.rate;
        v["adsr1"] = (int)c.adsr1;
        v["adsr2"] = (int)c.adsr2;
        smps.arr.push_back(v);
    }
    mu["samples"] = smps;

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
    if (auto mu = root.find("music")) {
        if (auto v = mu->find("midi")) p.music.midiSource = v->asString();
        if (auto v = mu->find("masterVolume")) p.music.masterVolume = v->asInt(100);
        if (auto v = mu->find("channels"); v && v->type == json::Value::Array)
            for (auto& c : v->arr) {
                music::ChannelSetting cs;
                if (auto x = c.find("channel")) cs.channel = std::clamp(x->asInt(1) - 1, 0, 15);
                if (auto x = c.find("instrument")) cs.instrument = x->asString("auto");
                if (auto x = c.find("volume")) cs.volume = x->asInt(100);
                if (auto x = c.find("transpose")) cs.transpose = x->asInt(0);
                if (auto x = c.find("mute")) cs.mute = x->asBool(false);
                p.music.channels.push_back(cs);
            }
        if (auto v = mu->find("samples"); v && v->type == json::Value::Array)
            for (auto& c : v->arr) {
                music::CustomSample cs;
                if (auto x = c.find("source")) cs.source = x->asString();
                if (auto x = c.find("rootNote")) cs.rootNote = x->asInt(60);
                if (auto x = c.find("useFileRoot")) cs.useFileRoot = x->asBool(true);
                if (auto x = c.find("loop")) cs.loop = x->asBool(false);
                if (auto x = c.find("useFileLoop")) cs.useFileLoop = x->asBool(true);
                if (auto x = c.find("rate")) cs.rate = x->asInt(16000);
                if (auto x = c.find("adsr1")) cs.adsr1 = (u8)x->asInt(0xFF);
                if (auto x = c.find("adsr2")) cs.adsr2 = (u8)x->asInt(0xE0);
                if (!cs.source.empty()) p.music.samples.push_back(cs);
            }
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
    CompileMusic(p, a);
}

void CompileMusic(const Project& p, CompiledAssets& a) {
    a.hasMusic = false;
    a.music = music::Build{};
    if (p.music.midiSource.empty()) return;
    auto log = [&](LogLine::Level l, const std::string& t) { a.log.push_back({l, t}); };
    std::ifstream f(fs::u8path(p.Resolve(p.music.midiSource)), std::ios::binary);
    if (!f) { log(LogLine::Error, "Music: cannot open " + p.music.midiSource); return; }
    std::vector<u8> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::string err;
    if (!midi::Parse(data, a.midi, err)) { log(LogLine::Error, "Music: " + err); return; }
    a.music = music::Convert(a.midi, p.music, p.Folder());
    for (auto& w : a.music.warnings) log(LogLine::Warning, "Music: " + w);
    if (!a.music.ok) { log(LogLine::Error, "Music: " + a.music.error); return; }
    a.hasMusic = true;
    char buf[200];
    std::snprintf(buf, sizeof buf, "Music converted: %.1f s, %d notes, %d instrument(s), %.1f / 63.5 KB audio RAM.",
                  a.music.info.seconds, a.music.info.notes, (int)a.music.instruments.size(),
                  a.music.aramUsed() / 1024.0);
    log(LogLine::Info, buf);
}

BuildResult ExportRom(const Project& p, const CompiledAssets& a) {
    GameBuildInput in;
    in.title = p.romTitle;
    in.backdrop = ToBGR555(p.backdrop[0], p.backdrop[1], p.backdrop[2]);
    in.background = a.hasBackground ? &a.background : nullptr;
    in.player = a.hasPlayer ? &a.player : nullptr;
    in.playerSettings = p.player;
    in.playerSettings.enabled = a.hasPlayer;
    in.musicImage = a.hasMusic ? &a.music.image : nullptr;
    return BuildRom(in);
}

}  // namespace snes
