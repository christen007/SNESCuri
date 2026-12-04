// Standard MIDI File (format 0 and 1) reader.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace snes::midi {

struct Event {
    uint32_t tick = 0;
    int track = 0;
    int order = 0;         // original position, keeps simultaneous events stable
    uint8_t status = 0;    // 0x80..0xEF channel messages, 0xFF meta
    uint8_t channel = 0;
    uint8_t data1 = 0, data2 = 0;
    uint8_t metaType = 0;
    uint32_t tempo = 0;    // meta 0x51: microseconds per quarter note
    std::string text;      // meta text / marker
    int bend = 0;          // pitch bend, -8192..8191

    uint8_t Kind() const { return status >= 0xF0 ? status : (uint8_t)(status & 0xF0); }
};

struct File {
    int format = 0;
    int trackCount = 0;
    int division = 480;    // ticks per quarter note
    std::vector<Event> events;  // all tracks merged, sorted by tick
    std::vector<std::string> trackNames;
    uint32_t lastTick = 0;      // latest event (end-of-track included)
};

bool Parse(const std::vector<uint8_t>& data, File& out, std::string& error);

// Tempo map: converts ticks to seconds.
class TempoMap {
public:
    explicit TempoMap(const File& f);
    double Seconds(uint32_t tick) const;

private:
    struct Seg { uint32_t tick; double seconds; uint32_t usPerQuarter; };
    std::vector<Seg> segs_;
    int division_;
};

const char* GmFamilyName(int program);  // "Piano", "Organ", ...
std::string NoteName(int note);         // 60 -> "C4"

}  // namespace snes::midi
