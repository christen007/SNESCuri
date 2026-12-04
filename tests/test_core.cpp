// Core unit tests (no framework): exit code 0 = all passed.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <string>

#include "core/Audio.h"
#include "core/Json.h"
#include "core/Midi.h"
#include "core/Music.h"
#include "core/Rom.h"
#include "core/Snes.h"

using namespace snes;

static int g_fail = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fail++; } \
    } while (0)

static Image Quantized(const Image& in) {
    Image o = in;
    for (auto& p : o.px)
        if (p.a >= 128) { RGBA q = FromBGR555(ToBGR555(p.r, p.g, p.b)); p = q; }
    return o;
}

static void TestColor() {
    CHECK(ToBGR555(255, 0, 0) == 0x001F);
    CHECK(ToBGR555(0, 255, 0) == 0x03E0);
    CHECK(ToBGR555(0, 0, 255) == 0x7C00);
    RGBA w = FromBGR555(0x7FFF);
    CHECK(w.r == 255 && w.g == 255 && w.b == 255);
}

static void TestEncode() {
    Tile t{};
    for (int x = 0; x < 8; ++x) t[x] = 15;  // first row all color 15
    t[8] = 1;                               // row 1, leftmost pixel color 1
    u8 b[32];
    EncodeTile4bpp(t, b);
    CHECK(b[0] == 0xFF && b[1] == 0xFF && b[16] == 0xFF && b[17] == 0xFF);
    CHECK(b[2] == 0x80 && b[3] == 0x00 && b[18] == 0x00);
}

static Image MakePattern(int W, int H) {
    Image img(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            // 4 distinct tile types laid out in a checker, plus mirrored copies.
            int tx = x / 8, ty = y / 8, lx = x % 8, ly = y % 8;
            int kind = (tx + ty) % 4;
            if (kind == 1) lx = 7 - lx;  // h-flipped version of kind 0
            if (kind == 1) kind = 0;
            RGBA c{0, 0, 0, 255};
            if (kind == 0) c = (lx < ly) ? RGBA{200, 40, 40, 255} : RGBA{30, 30, 160, 255};
            if (kind == 2) c = ((lx ^ ly) & 1) ? RGBA{250, 250, 250, 255} : RGBA{10, 120, 10, 255};
            if (kind == 3) c = RGBA{(u8)(ty * 7), 90, 200, 255};
            img.at(x, y) = c;
        }
    return img;
}

static void TestBackground() {
    Image img = MakePattern(256, 224);
    auto bg = ConvertBackground(img);
    CHECK(bg.ok);
    CHECK(bg.mapTilesW == 32 && bg.mapTilesH == 32 && bg.bgScSize == 0);
    // blank + kind0 + kind2 + up to 28 variants of kind3 (color depends on row)
    CHECK(bg.tiles.size() <= 1 + 1 + 1 + 28);
    Image back = RenderBackground(bg, 0);
    Image q = Quantized(img);
    int diff = 0;
    for (size_t i = 0; i < q.px.size(); ++i)
        if (q.px[i].r != back.px[i].r || q.px[i].g != back.px[i].g || q.px[i].b != back.px[i].b) diff++;
    CHECK(diff == 0);

    // Large map uses 64x64 screens.
    Image big = MakePattern(512, 400);
    auto bg2 = ConvertBackground(big);
    CHECK(bg2.ok && bg2.mapTilesW == 64 && bg2.mapTilesH == 64 && bg2.bgScSize == 3);
    Image back2 = RenderBackground(bg2, 0);
    Image q2 = Quantized(big);
    diff = 0;
    for (int y = 0; y < 400; ++y)
        for (int x = 0; x < 512; ++x)
            if (q2.at(x, y).r != back2.at(x, y).r || q2.at(x, y).b != back2.at(x, y).b) diff++;
    CHECK(diff == 0);

    // Too big.
    CHECK(!ConvertBackground(Image(520, 64)).ok);
}

static void TestColorReduction() {
    // One tile with 64 unique colors -> must reduce to 15.
    Image img(8, 8);
    for (int i = 0; i < 64; ++i) img.px[i] = RGBA{(u8)(i * 4), (u8)(255 - i * 4), (u8)(i * 2), 255};
    auto bg = ConvertBackground(img);
    CHECK(bg.ok);
    CHECK(bg.reducedTiles == 1);
    CHECK(bg.palettes.size() == 1 && bg.palettes[0].used <= 16);

    // 9 tiles, each with 15 colors no tile shares -> 8 palettes + remap.
    Image many(72, 8);
    for (int t = 0; t < 9; ++t)
        for (int i = 0; i < 64; ++i) {
            int k = i % 15;
            many.at(t * 8 + i % 8, i / 8) = RGBA{(u8)(t * 28), (u8)(k * 16), (u8)(255 - k * 16), 255};
        }
    auto bg2 = ConvertBackground(many);
    CHECK(bg2.ok);
    CHECK(bg2.palettes.size() == 8);
    CHECK(bg2.remappedTiles == 1);
}

static void TestSprites() {
    // 3 frames x 4 rows of 16x16, transparent background.
    Image sheet(48, 64);
    for (int f = 0; f < 12; ++f) {
        int fx = (f % 3) * 16, fy = (f / 3) * 16;
        for (int y = 2; y < 14; ++y)
            for (int x = 4; x < 12; ++x) sheet.at(fx + x, fy + y) = RGBA{(u8)(f * 20), 100, 50, 255};
    }
    auto s = ConvertSpriteSheet(sheet, 16, 3);
    CHECK(s.ok);
    CHECK(s.rows == 4 && s.frameTile.size() == 12);
    CHECK(s.frameTile[0] == 0 && s.frameTile[1] == 2 && s.frameTile[8] == 32 && s.frameTile[11] == 38);
    Image f5 = RenderSpriteFrame(s, 5);
    CHECK(f5.at(0, 0).a == 0 && f5.at(5, 5).a == 255 && f5.at(5, 5).r == FromBGR555(ToBGR555(100, 0, 0)).r);

    auto s32 = ConvertSpriteSheet(Image(128, 128), 32, 4);
    CHECK(s32.ok && s32.frameTile[4] == 64);

    CHECK(!ConvertSpriteSheet(Image(16, 16), 16, 3).ok);  // too narrow
}

static void TestRom() {
    Image img = MakePattern(320, 240);
    auto bg = ConvertBackground(img);
    Image sheet(48, 64);
    for (auto& p : sheet.px) p = RGBA{255, 0, 255, 255};  // magenta key
    sheet.at(8, 8) = RGBA{255, 255, 255, 255};
    auto spr = ConvertSpriteSheet(sheet, 16, 3);
    CHECK(spr.ok && spr.usedColorKey && spr.palette.used == 2);

    GameBuildInput in;
    in.title = "Test Game";
    in.background = &bg;
    in.player = &spr;
    in.playerSettings.enabled = true;
    in.playerSettings.startX = 1000;  // clamped
    auto r = BuildRom(in);
    CHECK(r.ok);
    if (!r.ok) { std::printf("  %s\n", r.error.c_str()); return; }
    CHECK(r.rom.size() == 256 * 1024);
    CHECK(std::memcmp(&r.rom[0x7FC0], "TEST GAME", 9) == 0);
    unsigned sum = 0;
    for (u8 b : r.rom) sum += b;
    unsigned ck = r.rom[0x7FDE] | (r.rom[0x7FDF] << 8), cc = r.rom[0x7FDC] | (r.rom[0x7FDD] << 8);
    CHECK((sum & 0xFFFF) == ck);
    CHECK((ck ^ cc) == 0xFFFF);
    CHECK(std::memcmp(&r.rom[rom::kHeaderOffset], "SCDT", 4) == 0);
    int startX = r.rom[rom::kHeaderOffset + 20] | (r.rom[rom::kHeaderOffset + 21] << 8);
    CHECK(startX == 320 - 16);
    // Reset vector points into the engine.
    int reset = r.rom[0x7FFC] | (r.rom[0x7FFD] << 8);
    CHECK(reset == 0x8000);
}

static void TestJson() {
    json::Value v = json::Value::MakeObject();
    v["name"] = "Quest \"1\"";
    v["n"] = 42;
    v["arr"] = json::Value::MakeArray();
    v["arr"].arr.push_back(json::Value(true));
    std::string text = json::Write(v);
    json::Value back;
    std::string err;
    CHECK(json::Parse(text, back, err));
    CHECK(back.find("name")->asString() == "Quest \"1\"");
    CHECK(back.find("n")->asInt() == 42);
    CHECK(back.find("arr")->arr[0].asBool());
    CHECK(!json::Parse("{\"a\": }", back, err));
}

static std::vector<uint8_t> TinyMidi() {
    // format 0, 96 PPQ, 120 BPM: C4 for one beat then E4 with a pitch bend, loop marker at 0
    std::vector<uint8_t> trk = {0x00, 0xFF, 0x06, 0x09, 'l', 'o', 'o', 'p', 'S', 't', 'a', 'r', 't',
                                0x00, 0xC0, 73,                 // flute
                                0x00, 0x90, 60, 100, 0x60, 0x80, 60, 0,
                                0x00, 0x90, 64, 90, 0x30, 0xE0, 0x00, 0x50,  // bend up
                                0x30, 0x80, 64, 0, 0x00, 0xFF, 0x2F, 0x00};
    std::vector<uint8_t> d = {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, 96, 'M', 'T', 'r', 'k', 0, 0, 0,
                              (uint8_t)trk.size()};
    d.insert(d.end(), trk.begin(), trk.end());
    return d;
}

static void TestMidiAndMusic() {
    midi::File mf;
    std::string err;
    CHECK(midi::Parse(TinyMidi(), mf, err));
    CHECK(mf.division == 96 && mf.events.size() >= 6);
    midi::TempoMap tm(mf);
    CHECK(std::abs(tm.Seconds(96) - 0.5) < 1e-9);

    music::Settings st;
    auto b = music::Convert(mf, st, ".");
    CHECK(b.ok);
    if (!b.ok) { std::printf("  %s\n", b.error.c_str()); return; }
    CHECK(b.info.notes == 2);
    CHECK(b.instruments.size() == 1 && b.instruments[0].id == "flute");
    CHECK(std::abs(b.info.seconds - 1.0) < 0.02);
    CHECK(b.loopAddr == music::aram::kEvents);
    CHECK(b.image.size() > 0x0C04 && b.aramUsed() < 0x4000);
    // first event: note on voice 0 with C4 pitch for a 500 Hz-root, 32 kHz sample
    CHECK(b.events[0] == (music::OpNoteOn | 0));
    int p = b.events[1] | (b.events[2] << 8);
    CHECK(std::abs(p - (int)std::lround(4096.0 * audio::NoteHz(60) / 500.0)) <= 1);
    auto w = music::DriverWrites(b, 420);
    int kons = 0, pitchUpdates = 0;
    for (auto& x : w) {
        if (x.reg == 0x4C && x.value) kons++;
        if (x.tick > 110 && (x.reg & 0x0F) == 2) pitchUpdates++;
    }
    CHECK(kons >= 4);           // two notes, looping
    CHECK(pitchUpdates >= 1);   // the bend
    auto pcm = music::RenderPreview(b, 1);
    CHECK(pcm.size() > 32000);
    int peak = 0;
    for (int16_t v : pcm) peak = std::max(peak, std::abs((int)v));
    CHECK(peak > 2000);

    // Muting the only channel leaves nothing to play.
    st.Channel(0).mute = true;
    CHECK(!music::Convert(mf, st, ".").ok);
}

static void TestBrr() {
    audio::Sample s;
    s.rate = 16000;
    for (int i = 0; i < 1000; ++i) s.pcm.push_back((int16_t)(12000 * std::sin(i * 0.07) + 3000 * std::sin(i * 0.31)));
    auto brr = audio::EncodeBrr(s);
    CHECK(brr.data.size() % 9 == 0);
    CHECK((brr.data.back() & 0) == 0 && (brr.data[brr.data.size() - 9] & 1) == 1);  // end flag on last block
    auto dec = audio::DecodeBrr(brr.data);
    double err = 0, sig = 0;
    for (size_t i = 0; i < s.pcm.size(); ++i) {
        err += std::pow((double)dec[i] - s.pcm[i], 2);
        sig += std::pow((double)s.pcm[i], 2);
    }
    double snr = 10 * std::log10(sig / std::max(1.0, err));
    CHECK(snr > 30);
    if (snr <= 30) std::printf("  BRR SNR %.1f dB\n", snr);
    for (auto& in : audio::BuiltinInstruments()) {
        auto b = audio::EncodeBrr(in.sample);
        CHECK(!b.data.empty());
        if (in.sample.loop) CHECK((b.data[0] & 2) && b.loopOffset == 0);
    }
}

int main() {
    TestColor();
    TestEncode();
    TestBackground();
    TestColorReduction();
    TestSprites();
    TestRom();
    TestJson();
    TestMidiAndMusic();
    TestBrr();
    if (g_fail) { std::printf("%d check(s) failed\n", g_fail); return 1; }
    std::printf("all core tests passed\n");
    return 0;
}
