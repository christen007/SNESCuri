#include "ImageIO.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>

#ifdef SNESCURI_WITH_STB
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_ONLY_JPEG
#include "stb_image.h"
#endif

namespace snes {

namespace {
std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}
bool EndsWith(const std::string& s, const std::string& suf) {
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}
}  // namespace

bool LoadImageFile(const std::string& path, Image& out, std::string& error) {
    std::ifstream f(std::filesystem::u8path(path), std::ios::binary);
    if (!f) { error = "Cannot open " + path; return false; }
    std::vector<u8> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());

    if (EndsWith(Lower(path), ".rgba")) {
        if (data.size() < 12 || std::memcmp(data.data(), "RGBA", 4) != 0) {
            error = "Not a raw RGBA file: " + path;
            return false;
        }
        uint32_t w, h;
        std::memcpy(&w, &data[4], 4);
        std::memcpy(&h, &data[8], 4);
        if (w == 0 || h == 0 || w > 4096 || h > 4096 || data.size() < 12 + (size_t)w * h * 4) {
            error = "Raw RGBA file is truncated: " + path;
            return false;
        }
        out = Image((int)w, (int)h);
        std::memcpy(out.px.data(), &data[12], (size_t)w * h * 4);
        return true;
    }
#ifdef SNESCURI_WITH_STB
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load_from_memory(data.data(), (int)data.size(), &w, &h, &n, 4);
    if (!px) {
        error = std::string("Cannot decode image: ") + stbi_failure_reason();
        return false;
    }
    out = Image(w, h);
    std::memcpy(out.px.data(), px, (size_t)w * h * 4);
    stbi_image_free(px);
    return true;
#else
    error = "This build only reads .rgba images.";
    return false;
#endif
}

bool WriteFileBytes(const std::string& path, const std::vector<u8>& data, std::string& error) {
    std::ofstream f(std::filesystem::u8path(path), std::ios::binary);
    if (!f) { error = "Cannot write " + path; return false; }
    f.write((const char*)data.data(), (std::streamsize)data.size());
    if (!f) { error = "Write failed: " + path; return false; }
    return true;
}

}  // namespace snes
