#include "Midi.h"

#include <algorithm>

namespace snes::midi {

namespace {

struct Reader {
    const std::vector<uint8_t>& d;
    size_t pos;
    size_t end;
    bool ok = true;
    uint8_t u8() {
        if (pos >= end) { ok = false; return 0; }
        return d[pos++];
    }
    uint32_t be(int n) {
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) v = (v << 8) | u8();
        return v;
    }
    uint32_t vlq() {
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            uint8_t b = u8();
            v = (v << 7) | (b & 0x7F);
            if (!(b & 0x80)) return v;
        }
        ok = false;
        return v;
    }
};

}  // namespace

bool Parse(const std::vector<uint8_t>& data, File& out, std::string& error) {
    out = File{};
    if (data.size() < 14 || std::string(data.begin(), data.begin() + 4) != "MThd") {
        error = "Not a MIDI file (missing MThd header).";
        return false;
    }
    Reader hr{data, 4, data.size()};
    uint32_t hlen = hr.be(4);
    out.format = (int)hr.be(2);
    out.trackCount = (int)hr.be(2);
    int division = (int)hr.be(2);
    if (division & 0x8000) {
        error = "SMPTE-timed MIDI files are not supported; re-export with musical (PPQ) timing.";
        return false;
    }
    if (division <= 0) { error = "Invalid MIDI time division."; return false; }
    out.division = division;
    if (out.format > 1) { error = "MIDI format 2 is not supported; save as format 0 or 1."; return false; }

    size_t pos = 8 + hlen;
    int order = 0;
    for (int t = 0; t < out.trackCount && pos + 8 <= data.size(); ++t) {
        std::string id(data.begin() + pos, data.begin() + pos + 4);
        Reader lr{data, pos + 4, data.size()};
        uint32_t len = lr.be(4);
        size_t start = pos + 8, end = std::min(data.size(), start + (size_t)len);
        pos = start + len;
        if (id != "MTrk") { --t; continue; }  // skip unknown chunks
        out.trackNames.emplace_back();

        Reader r{data, start, end};
        uint32_t tick = 0;
        uint8_t running = 0;
        while (r.ok && r.pos < r.end) {
            tick += r.vlq();
            uint8_t b = r.u8();
            if (!r.ok) break;
            Event e;
            e.tick = tick;
            e.track = t;
            e.order = order++;
            if (b == 0xFF) {
                e.status = 0xFF;
                e.metaType = r.u8();
                uint32_t l = r.vlq();
                std::string payload;
                for (uint32_t i = 0; i < l && r.ok; ++i) payload.push_back((char)r.u8());
                if (e.metaType == 0x51 && payload.size() == 3)
                    e.tempo = ((uint8_t)payload[0] << 16) | ((uint8_t)payload[1] << 8) | (uint8_t)payload[2];
                else
                    e.text = payload;
                if (e.metaType == 0x03 && out.trackNames[t].empty()) out.trackNames[t] = payload;
                out.lastTick = std::max(out.lastTick, tick);
                if (e.metaType == 0x2F) break;  // end of track
                out.events.push_back(e);
                continue;
            }
            if (b == 0xF0 || b == 0xF7) {  // sysex: skip
                uint32_t l = r.vlq();
                r.pos += l;
                continue;
            }
            uint8_t status;
            uint8_t d1;
            if (b & 0x80) {
                status = b;
                running = b;
                d1 = r.u8();
            } else {
                if (!running) { error = "Corrupt MIDI data (running status without a status byte)."; return false; }
                status = running;
                d1 = b;
            }
            uint8_t kind = status & 0xF0;
            uint8_t d2 = (kind == 0xC0 || kind == 0xD0) ? 0 : r.u8();
            e.status = status;
            e.channel = status & 0x0F;
            e.data1 = d1 & 0x7F;
            e.data2 = d2 & 0x7F;
            if (kind == 0xE0) e.bend = ((e.data2 << 7) | e.data1) - 8192;
            if (kind == 0x90 && e.data2 == 0) e.status = (uint8_t)(0x80 | e.channel);  // note-on vel 0 = off
            out.lastTick = std::max(out.lastTick, tick);
            out.events.push_back(e);
        }
        if (!r.ok) {
            error = "MIDI track " + std::to_string(t + 1) + " is truncated or corrupt.";
            return false;
        }
    }
    std::stable_sort(out.events.begin(), out.events.end(), [](const Event& a, const Event& b) {
        if (a.tick != b.tick) return a.tick < b.tick;
        // Note-offs before note-ons at the same tick so repeated notes retrigger cleanly.
        bool aOff = a.Kind() == 0x80, bOff = b.Kind() == 0x80;
        if (aOff != bOff) return aOff;
        return a.order < b.order;
    });
    return true;
}

TempoMap::TempoMap(const File& f) : division_(f.division) {
    segs_.push_back({0, 0.0, 500000});
    for (const Event& e : f.events) {
        if (e.status != 0xFF || e.metaType != 0x51 || e.tempo == 0) continue;
        Seg& last = segs_.back();
        double sec = last.seconds + (double)(e.tick - last.tick) * last.usPerQuarter / 1e6 / division_;
        if (e.tick == last.tick)
            last.usPerQuarter = e.tempo;
        else
            segs_.push_back({e.tick, sec, e.tempo});
    }
}

double TempoMap::Seconds(uint32_t tick) const {
    auto it = std::upper_bound(segs_.begin(), segs_.end(), tick,
                               [](uint32_t t, const Seg& s) { return t < s.tick; });
    const Seg& s = *(it - 1);
    return s.seconds + (double)(tick - s.tick) * s.usPerQuarter / 1e6 / division_;
}

const char* GmFamilyName(int program) {
    static const char* names[16] = {"Piano",  "Chromatic Perc.", "Organ", "Guitar",   "Bass",     "Strings",
                                    "Ensemble", "Brass",         "Reed",  "Pipe",     "Synth Lead", "Synth Pad",
                                    "Synth FX", "Ethnic",        "Percussive", "Sound FX"};
    return names[(program / 8) & 15];
}

std::string NoteName(int note) {
    static const char* n[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return std::string(n[((note % 12) + 12) % 12]) + std::to_string(note / 12 - 1);
}

}  // namespace snes::midi
