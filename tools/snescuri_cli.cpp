// snescuri-cli: build a .sfc from a project without opening the editor.
//   snescuri-cli build MyGame.snesproj -o MyGame.sfc [--preview bg.ppm]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

#include "core/ImageIO.h"
#include "core/Project.h"
#include "core/Music.h"

static bool WritePpm(const std::string& path, const snes::Image& img) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f << "P6\n" << img.w << " " << img.h << "\n255\n";
    for (auto& p : img.px) f.put((char)p.r).put((char)p.g).put((char)p.b);
    return (bool)f;
}

static int MusicCommand(const std::string& cmd, const std::string& projPath, const std::string& arg) {
    snes::Project p;
    std::string err;
    if (!snes::Project::Load(projPath, p, err)) { std::fprintf(stderr, "error: %s\n", err.c_str()); return 1; }
    snes::CompiledAssets a;
    snes::CompileMusic(p, a);
    for (auto& l : a.log) std::fprintf(stderr, "%s\n", l.text.c_str());
    if (!a.hasMusic) { std::fprintf(stderr, "error: no music\n"); return 1; }
    if (cmd == "music-log") {
        int ticks = arg.empty() ? 2000 : std::atoi(arg.c_str());
        for (auto& w : snes::music::DriverWrites(a.music, ticks)) std::printf("%d %02X %02X\n", w.tick, w.reg, w.value);
        return 0;
    }
    auto pcm = snes::music::RenderPreview(a.music, 2);
    if (!snes::audio::WriteWav(arg, pcm, 2, snes::audio::kDspRate, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    std::printf("wrote %s (%.1f s)\n", arg.c_str(), pcm.size() / 2.0 / snes::audio::kDspRate);
    return 0;
}

int main(int argc, char** argv) {
    if (argc >= 3 && (!std::strcmp(argv[1], "render-music") || !std::strcmp(argv[1], "music-log")))
        return MusicCommand(argv[1], argv[2], argc > 3 ? argv[3] : "");
    if (argc < 3 || std::strcmp(argv[1], "build") != 0) {
        std::printf("usage: snescuri-cli build <project.snesproj> [-o out.sfc] [--preview bg.ppm]\n"
                    "       snescuri-cli render-music <project.snesproj> out.wav\n"
                    "       snescuri-cli music-log <project.snesproj> [ticks]\n");
        return 1;
    }
    std::string projPath = argv[2], out, preview;
    for (int i = 3; i < argc; ++i) {
        if (!std::strcmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
        else if (!std::strcmp(argv[i], "--preview") && i + 1 < argc) preview = argv[++i];
    }
    snes::Project p;
    std::string err;
    if (!snes::Project::Load(projPath, p, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    if (out.empty()) out = p.Resolve(p.name + ".sfc");

    snes::CompiledAssets a;
    snes::CompileAssets(p, a);
    bool failed = false;
    for (auto& l : a.log) {
        const char* tag = l.level == snes::LogLine::Error ? "error" : l.level == snes::LogLine::Warning ? "warning" : "info";
        std::printf("%s: %s\n", tag, l.text.c_str());
        failed |= l.level == snes::LogLine::Error;
    }
    if (failed) return 1;

    auto r = snes::ExportRom(p, a);
    if (!r.ok) {
        std::fprintf(stderr, "error: %s\n", r.error.c_str());
        return 1;
    }
    for (auto& n : r.notes) std::printf("info: %s\n", n.c_str());
    if (!snes::WriteFileBytes(out, r.rom, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    std::printf("wrote %s (%zu KB)\n", out.c_str(), r.rom.size() / 1024);
    if (!preview.empty() && a.hasBackground) WritePpm(preview, a.backgroundPreview);
    return 0;
}
