#include "Music.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <map>

namespace fs = std::filesystem;

namespace snes::music {

ChannelSetting& Settings::Channel(int ch) {
    for (auto& c : channels)
        if (c.channel == ch) return c;
    channels.push_back(ChannelSetting{});
    channels.back().channel = ch;
    return channels.back();
}

const ChannelSetting* Settings::FindChannel(int ch) const {
    for (auto& c : channels)
        if (c.channel == ch) return &c;
    return nullptr;
}

namespace {

constexpr int kDrumChannel = 9;

struct ChanState {
    int program = 0;
    int volume = 100, expression = 127, pan = 64;
    int bend = 0;
    double bendRange = 2.0;
    bool sustain = false;
    int rpnMsb = 127, rpnLsb = 127;
};

struct Note {
    int ch, key, vel;
    uint32_t startMidi, endMidi;
    int start = 0, end = 0;  // driver ticks
    ChanState state;         // channel state at note start
    int slot = -1;
    double pitchScale = 1.0; // drums
    int voice = -1;
    int cutAt = -1;          // tick the voice was stolen
};

struct CtrlChange {
    int tick;
    int ch;
    ChanState state;  // channel state after the change
    bool pitch;       // bend change (else volume/pan/expression)
};

std::string Lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

struct Emitter {
    struct Group {
        std::vector<std::vector<uint8_t>> offs, mods, ons;
    };
    std::map<int, Group> groups;
};

}  // namespace

// ---------------------------------------------------------------------------

Build Convert(const midi::File& mf, const Settings& s, const std::string& projectFolder) {
    Build b;
    b.masterVolume = (uint8_t)std::clamp(s.masterVolume, 0, 127);
    midi::TempoMap tempo(mf);
    auto toTick = [&](uint32_t t) { return (int)std::lround(tempo.Seconds(t) * kTickHz); };

    // ---- instruments ----
    std::map<std::string, int> slotOf;
    std::map<std::string, audio::Sample> customSamples;
    std::map<std::string, const CustomSample*> customCfg;
    for (const CustomSample& cs : s.samples) {
        audio::Sample smp;
        std::string err;
        std::string path = (fs::u8path(projectFolder) / fs::u8path(cs.source)).u8string();
        if (!audio::LoadWav(path, smp, err)) {
            b.warnings.push_back("Sample " + cs.source + ": " + err);
            continue;
        }
        bool fileHasRoot = std::fabs(smp.rootHz - audio::NoteHz(60)) > 0.01;
        if (!cs.useFileRoot || !fileHasRoot) smp.rootHz = audio::NoteHz(cs.rootNote);
        bool fileLoop = smp.loop;
        if (!(cs.useFileLoop && fileLoop)) {
            smp.loop = cs.loop;
            smp.loopStart = 0;
        }
        smp = audio::Resample(smp, std::clamp(cs.rate, 4000, 32000));
        customSamples["wav:" + cs.source] = smp;
        customCfg["wav:" + cs.source] = &cs;
    }
    auto slotFor = [&](const std::string& id) -> int {
        auto it = slotOf.find(id);
        if (it != slotOf.end()) return it->second;
        if ((int)b.instruments.size() >= aram::kMaxInstruments) return -1;
        InstrumentSlot slot;
        slot.id = id;
        if (const audio::Instrument* bi = audio::FindBuiltin(id)) {
            slot.name = bi->name;
            slot.brr = audio::EncodeBrr(bi->sample);
            slot.adsr1 = bi->adsr1;
            slot.adsr2 = bi->adsr2;
        } else if (customSamples.count(id)) {
            slot.name = customSamples[id].name;
            slot.brr = audio::EncodeBrr(customSamples[id]);
            slot.adsr1 = customCfg[id]->adsr1;
            slot.adsr2 = customCfg[id]->adsr2;
        } else {
            return -1;
        }
        b.instruments.push_back(std::move(slot));
        int idx = (int)b.instruments.size() - 1;
        slotOf[id] = idx;
        return idx;
    };
    auto sampleOf = [&](const std::string& id) -> const audio::Sample* {
        if (const audio::Instrument* bi = audio::FindBuiltin(id)) return &bi->sample;
        auto it = customSamples.find(id);
        return it == customSamples.end() ? nullptr : &it->second;
    };
    auto volumeTrim = [&](const std::string& id) -> double {
        if (const audio::Instrument* bi = audio::FindBuiltin(id)) return bi->volume;
        return 1.0;
    };

    // ---- walk the MIDI: notes, controller changes, loop markers ----
    std::array<ChanState, 16> cs{};
    std::vector<Note> notes;
    std::vector<CtrlChange> ctrls;
    std::map<std::pair<int, int>, std::vector<int>> active;  // (ch,key) -> open notes
    std::array<std::vector<int>, 16> held;                   // released while sustain pedal down
    int64_t loopMidi = -1, loopEndMidi = -1;
    auto endNote = [&](int idx, uint32_t tick) { notes[idx].endMidi = tick; };

    for (const midi::Event& e : mf.events) {
        uint8_t k = e.Kind();
        int ch = e.channel;
        if (k == 0xFF) {
            if (e.metaType == 0x06 || e.metaType == 0x01) {
                std::string t = Lower(e.text);
                t.erase(std::remove(t.begin(), t.end(), ' '), t.end());
                if (t == "loopstart" || t == "loop_start" || t == "loop" || t == "[") loopMidi = e.tick;
                if (t == "loopend" || t == "loop_end" || t == "]") loopEndMidi = e.tick;
            }
            continue;
        }
        ChanState& st = cs[ch];
        if (k == 0x90) {
            Note n{};
            n.ch = ch;
            n.key = e.data1;
            n.vel = e.data2;
            n.startMidi = e.tick;
            n.endMidi = e.tick;
            n.state = st;
            notes.push_back(n);
            active[{ch, e.data1}].push_back((int)notes.size() - 1);
        } else if (k == 0x80) {
            auto& v = active[{ch, e.data1}];
            if (!v.empty()) {
                int idx = v.front();
                v.erase(v.begin());
                if (st.sustain) held[ch].push_back(idx);
                else endNote(idx, e.tick);
            }
        } else if (k == 0xC0) {
            st.program = e.data1;
        } else if (k == 0xE0) {
            st.bend = e.bend;
            ctrls.push_back({0, ch, st, true});
            ctrls.back().tick = (int)e.tick;  // midi tick for now
        } else if (k == 0xB0) {
            int c = e.data1, v = e.data2;
            bool volChange = false;
            if (c == 7) { st.volume = v; volChange = true; }
            else if (c == 11) { st.expression = v; volChange = true; }
            else if (c == 10) { st.pan = v; volChange = true; }
            else if (c == 64) {
                bool down = v >= 64;
                if (st.sustain && !down) {
                    for (int idx : held[ch]) endNote(idx, e.tick);
                    held[ch].clear();
                }
                st.sustain = down;
            } else if (c == 101) st.rpnMsb = v;
            else if (c == 100) st.rpnLsb = v;
            else if (c == 6 && st.rpnMsb == 0 && st.rpnLsb == 0) st.bendRange = std::clamp(v, 1, 24);
            else if (c == 111) loopMidi = e.tick;  // RPG Maker style loop marker
            else if (c == 121) { st.volume = 100; st.expression = 127; st.pan = 64; st.bend = 0; volChange = true; }
            if (volChange) {
                ctrls.push_back({0, ch, st, false});
                ctrls.back().tick = (int)e.tick;
            }
        }
    }
    // Notes still open at the end of the file.
    for (auto& kv : active)
        for (int idx : kv.second) endNote(idx, mf.lastTick);
    for (auto& h : held)
        for (int idx : h) endNote(idx, mf.lastTick);

    // ---- resolve instruments & ticks ----
    for (Note& n : notes) {
        ChannelInfo& ci = b.info.channels[n.ch];
        ci.used = true;
        ci.notes++;
        ci.lowest = std::min(ci.lowest, n.key);
        ci.highest = std::max(ci.highest, n.key);
        if (ci.notes == 1) ci.program = n.state.program;
    }
    for (int ch = 0; ch < 16; ++ch) {
        ChannelInfo& ci = b.info.channels[ch];
        if (!ci.used) continue;
        ci.instrumentId = ch == kDrumChannel ? "drums" : audio::GmInstrumentFor(ci.program);
    }

    std::vector<Note> kept;
    for (Note& n : notes) {
        const ChannelSetting* set = s.FindChannel(n.ch);
        if (set && set->mute) continue;
        n.start = toTick(n.startMidi);
        n.end = std::max(n.start + 1, toTick(n.endMidi));
        std::string id;
        bool drumKit = n.ch == kDrumChannel && (!set || set->instrument == "auto");
        if (drumKit) {
            id = audio::GmDrumFor(n.key, n.pitchScale);
            if (id.empty()) { b.info.droppedDrums++; continue; }
        } else if (set && set->instrument != "auto") {
            id = set->instrument;
        } else {
            id = audio::GmInstrumentFor(n.state.program);
        }
        n.slot = slotFor(id);
        if (n.slot < 0) {
            b.warnings.push_back("Instrument '" + id + "' is unavailable or the 64-instrument limit was reached.");
            continue;
        }
        kept.push_back(n);
    }
    notes.swap(kept);
    std::stable_sort(notes.begin(), notes.end(), [](const Note& a, const Note& c) {
        if (a.start != c.start) return a.start < c.start;
        return a.key > c.key;  // higher notes first: melody wins voices
    });
    for (auto& c : ctrls) c.tick = toTick((uint32_t)c.tick);

    // ---- voice allocation (8 voices) ----
    struct Voice { int busyUntil = -1; int note = -1; };
    std::array<Voice, 8> voices{};
    for (int i = 0; i < (int)notes.size(); ++i) {
        Note& n = notes[i];
        int pick = -1;
        // free voice, preferring one this channel used before
        for (int v = 0; v < 8; ++v)
            if (voices[v].busyUntil <= n.start) {
                if (pick < 0) pick = v;
                if (voices[v].note >= 0 && notes[voices[v].note].ch == n.ch) { pick = v; break; }
            }
        if (pick < 0) {
            // steal: oldest note of the same channel, otherwise oldest overall
            int best = -1;
            for (int v = 0; v < 8; ++v) {
                const Note& o = notes[voices[v].note];
                bool better = best < 0 || (o.ch == n.ch && notes[voices[best].note].ch != n.ch) ||
                              ((o.ch == n.ch) == (notes[voices[best].note].ch == n.ch) && o.start < notes[voices[best].note].start);
                if (better) best = v;
            }
            pick = best;
            Note& victim = notes[voices[pick].note];
            victim.cutAt = n.start;
            b.info.stolenNotes++;
        }
        n.voice = pick;
        voices[pick].note = i;
        voices[pick].busyUntil = n.end + 2;  // release tail
    }
    {
        std::vector<std::pair<int, int>> edges;
        for (auto& n : notes) {
            int end = n.cutAt >= 0 ? std::min(n.end, n.cutAt) : n.end;
            edges.push_back({n.start, 1});
            edges.push_back({end, -1});
        }
        std::sort(edges.begin(), edges.end());
        int cur = 0;
        for (auto& e : edges) b.info.maxPolyphony = std::max(b.info.maxPolyphony, cur += e.second);
    }

    // ---- per-note DSP values ----
    auto pitchFor = [&](const Note& n, const ChanState& st) -> int {
        const InstrumentSlot& slot = b.instruments[n.slot];
        const audio::Sample* smp = sampleOf(slot.id);
        double rateRatio = (double)slot.brr.pcmRate / audio::kDspRate;
        double p;
        if (smp && smp->fixedPitch) {
            p = 4096.0 * rateRatio * n.pitchScale * std::pow(2.0, st.bend / 8192.0 * st.bendRange / 12.0);
        } else {
            const ChannelSetting* set = s.FindChannel(n.ch);
            double key = n.key + (set ? set->transpose : 0) + st.bend / 8192.0 * st.bendRange;
            double root = smp ? smp->rootHz : 261.63;
            p = 4096.0 * (audio::NoteHz(key) / root) * rateRatio;
        }
        int pi = (int)std::lround(p);
        if (pi > 0x3FFF || pi < 1) {
            b.info.pitchClamped++;
            pi = std::clamp(pi, 1, 0x3FFF);
        }
        return pi;
    };
    auto volFor = [&](const Note& n, const ChanState& st, int& l, int& r) {
        const ChannelSetting* set = s.FindChannel(n.ch);
        double amp = (n.vel / 127.0) * (st.volume / 127.0) * (st.expression / 127.0) * (set ? set->volume / 100.0 : 1.0) *
                     volumeTrim(b.instruments[n.slot].id);
        double pan = st.pan / 127.0;
        double gl = std::min(1.0, std::cos(pan * 1.5707963) * 1.41421356);
        double gr = std::min(1.0, std::sin(pan * 1.5707963) * 1.41421356);
        l = std::clamp((int)std::lround(amp * gl * 76), 0, 127);
        r = std::clamp((int)std::lround(amp * gr * 76), 0, 127);
    };

    // ---- song length and loop ----
    int lastEnd = 0;
    for (auto& n : notes) lastEnd = std::max(lastEnd, n.end);
    int endTick = std::max(lastEnd + 1, toTick(mf.lastTick));
    if (loopEndMidi >= 0) endTick = std::max(1, toTick((uint32_t)loopEndMidi));
    int loopTick = loopMidi >= 0 ? toTick((uint32_t)loopMidi) : 0;
    if (loopTick >= endTick) loopTick = 0;
    b.info.seconds = endTick / (double)kTickHz;
    b.info.loopStartSeconds = loopTick / (double)kTickHz;
    b.info.notes = (int)notes.size();
    if (notes.empty()) {
        b.error = "The MIDI file has no playable notes.";
        return b;
    }

    // ---- build tick groups ----
    Emitter em;
    em.groups[0];
    em.groups[loopTick];
    for (int i = 0; i < (int)notes.size(); ++i) {
        Note& n = notes[i];
        if (n.start >= endTick) continue;
        int l, r;
        volFor(n, n.state, l, r);
        int p = pitchFor(n, n.state);
        em.groups[n.start].ons.push_back({(uint8_t)(OpNoteOn | n.voice), (uint8_t)(p & 0xFF), (uint8_t)(p >> 8),
                                          (uint8_t)l, (uint8_t)r, (uint8_t)n.slot});
        int stop = n.cutAt >= 0 ? std::min(n.end, n.cutAt) : n.end;
        stop = std::min(stop, endTick);
        if (n.cutAt < 0 || n.cutAt > n.end) em.groups[stop].offs.push_back({(uint8_t)(OpNoteOff | n.voice)});
    }
    // Mid-note controller updates (one per voice per tick and kind).
    {
        std::map<std::tuple<int, int, bool>, std::vector<uint8_t>> mods;
        for (const CtrlChange& c : ctrls) {
            for (const Note& n : notes) {
                if (n.ch != c.ch) continue;
                int stop = n.cutAt >= 0 ? std::min(n.end, n.cutAt) : n.end;
                if (!(c.tick > n.start && c.tick < stop)) continue;
                ChanState st = c.state;
                if (c.pitch) {
                    int p = pitchFor(n, st);
                    mods[{c.tick, n.voice, true}] = {(uint8_t)(OpPitch | n.voice), (uint8_t)(p & 0xFF), (uint8_t)(p >> 8)};
                } else {
                    int l, r;
                    volFor(n, st, l, r);
                    mods[{c.tick, n.voice, false}] = {(uint8_t)(OpVolume | n.voice), (uint8_t)l, (uint8_t)r};
                }
            }
        }
        for (auto& kv : mods)
            if (std::get<0>(kv.first) < endTick) em.groups[std::get<0>(kv.first)].mods.push_back(kv.second);
    }
    // End of song: release everything.
    auto& endGroup = em.groups[endTick];
    for (int v = 0; v < 8; ++v) endGroup.offs.push_back({(uint8_t)(OpNoteOff | v)});

    // ---- serialize ----
    std::vector<uint8_t>& ev = b.events;
    int prevTick = 0;
    int loopOffset = -1;
    for (auto& kv : em.groups) {
        int t = kv.first;
        int delta = t - prevTick;
        if (delta > 0) {
            while (delta > 0) {
                int d = std::min(delta, 0xFFFF);
                if (d < 0x80) ev.push_back((uint8_t)d);
                else { ev.push_back(OpWait16); ev.push_back((uint8_t)(d & 0xFF)); ev.push_back((uint8_t)(d >> 8)); }
                delta -= d;
            }
        }
        prevTick = t;
        if (t == loopTick && loopOffset < 0) loopOffset = (int)ev.size();
        if (t == endTick) {
            for (auto& o : kv.second.offs) ev.insert(ev.end(), o.begin(), o.end());
            break;
        }
        // Skip offs for voices re-keyed in this same tick.
        uint8_t rekey = 0;
        for (auto& o : kv.second.ons) rekey |= (uint8_t)(1 << (o[0] & 7));
        for (auto& o : kv.second.offs)
            if (!(rekey & (1 << (o[0] & 7)))) ev.insert(ev.end(), o.begin(), o.end());
        for (auto& o : kv.second.mods) ev.insert(ev.end(), o.begin(), o.end());
        for (auto& o : kv.second.ons) ev.insert(ev.end(), o.begin(), o.end());
    }
    ev.push_back(OpEnd);
    b.info.loops = true;
    b.loopAddr = aram::kEvents + std::max(0, loopOffset);

    // ---- ARAM image ----
    const auto& drv = DriverBinary();
    if ((int)drv.size() > aram::kDir - aram::kDriver) {
        b.error = "Sound driver is too large.";
        return b;
    }
    std::vector<uint8_t> mem(0x10000, 0);
    std::copy(drv.begin(), drv.end(), mem.begin() + aram::kDriver);
    int addr = aram::kEvents + (int)ev.size();
    for (auto& slot : b.instruments) {
        slot.aramAddr = addr;
        addr += (int)slot.brr.data.size();
        b.sampleBytes += (int)slot.brr.data.size();
    }
    if (addr > aram::kEnd) {
        b.error = "Music needs " + std::to_string((addr - aram::kDriver + 1023) / 1024) +
                  " KB of audio RAM but only 63 KB is available. Lower custom sample rates, use fewer instruments, "
                  "or shorten the song.";
        return b;
    }
    for (size_t i = 0; i < b.instruments.size(); ++i) {
        const InstrumentSlot& slot = b.instruments[i];
        int start = slot.aramAddr, loop = slot.brr.loop ? start + slot.brr.loopOffset : start;
        mem[aram::kDir + i * 4 + 0] = (uint8_t)(start & 0xFF);
        mem[aram::kDir + i * 4 + 1] = (uint8_t)(start >> 8);
        mem[aram::kDir + i * 4 + 2] = (uint8_t)(loop & 0xFF);
        mem[aram::kDir + i * 4 + 3] = (uint8_t)(loop >> 8);
        mem[aram::kInstr + i * 4 + 0] = (uint8_t)i;
        mem[aram::kInstr + i * 4 + 1] = slot.adsr1;
        mem[aram::kInstr + i * 4 + 2] = slot.adsr2;
        mem[aram::kInstr + i * 4 + 3] = slot.gain;
        std::copy(slot.brr.data.begin(), slot.brr.data.end(), mem.begin() + start);
    }
    mem[aram::kSong + 0] = (uint8_t)(b.loopAddr & 0xFF);
    mem[aram::kSong + 1] = (uint8_t)(b.loopAddr >> 8);
    mem[aram::kSong + 2] = b.masterVolume;
    std::copy(ev.begin(), ev.end(), mem.begin() + aram::kEvents);
    b.image.assign(mem.begin() + aram::kDriver, mem.begin() + addr);

    if (b.info.stolenNotes)
        b.warnings.push_back(std::to_string(b.info.stolenNotes) +
                             " note(s) were cut short: the SNES plays at most 8 notes at once.");
    if (b.info.droppedDrums)
        b.warnings.push_back(std::to_string(b.info.droppedDrums) + " drum hit(s) use sounds with no built-in drum.");
    if (b.info.pitchClamped)
        b.warnings.push_back(std::to_string(b.info.pitchClamped) +
                             " note(s) were too high for their instrument and were capped. Try transposing down.");
    b.ok = true;
    return b;
}

// ---------------------------------------------------------------------------
// Driver mirror

std::vector<DspWrite> DriverWrites(const Build& b, int ticks) {
    std::vector<DspWrite> w;
    if (!b.ok) return w;
    std::vector<uint8_t> mem(0x10000, 0);
    std::copy(b.image.begin(), b.image.end(), mem.begin() + aram::kDriver);
    static const uint8_t init[][2] = {{0x6C, 0x20}, {0x4C, 0x00}, {0x5C, 0x00}, {0x2C, 0x00}, {0x3C, 0x00}, {0x0D, 0x00},
                                      {0x2D, 0x00}, {0x3D, 0x00}, {0x4D, 0x00}, {0x5D, 0x0C}, {0x6D, 0xFF}, {0x7D, 0x00}};
    for (auto& p : init) w.push_back({0, p[0], p[1]});
    w.push_back({0, 0x0C, mem[aram::kSong + 2]});
    w.push_back({0, 0x1C, mem[aram::kSong + 2]});

    int ptr = aram::kEvents;
    int wait = 0;
    uint8_t koff = 0;
    bool stopped = false;
    for (int t = 1; t <= ticks; ++t) {
        if (stopped) continue;
        if (wait) { --wait; continue; }
        uint8_t kon = 0;
        bool koffChanged = false;
        auto fetch = [&]() { return mem[(ptr++) & 0xFFFF]; };
        for (int guard = 0; guard < 100000; ++guard) {
            uint8_t op = fetch();
            if (op == OpEnd) {
                int loop = mem[aram::kSong] | (mem[aram::kSong + 1] << 8);
                if (loop) { ptr = loop; continue; }
                stopped = true;
                koff = 0xFF;
                koffChanged = true;
                kon = 0;
                break;
            }
            if (op < 0x80) { wait = op - 1; break; }
            if (op == OpWait16) {
                int lo = fetch(), hi = fetch();
                wait = ((hi << 8) | lo) - 1;
                break;
            }
            int v = op & 7, base = v << 4;
            switch (op & 0xF0) {
                case OpNoteOn: {
                    uint8_t pl = fetch(), ph = fetch(), vl = fetch(), vr = fetch(), ins = fetch();
                    w.push_back({t, (uint8_t)(base | 2), pl});
                    w.push_back({t, (uint8_t)(base | 3), ph});
                    w.push_back({t, (uint8_t)(base | 0), vl});
                    w.push_back({t, (uint8_t)(base | 1), vr});
                    int x = (ins * 4) & 0xFF;
                    for (int r = 0; r < 4; ++r) w.push_back({t, (uint8_t)(base | (4 + r)), mem[aram::kInstr + x + r]});
                    kon |= (uint8_t)(1 << v);
                    koff &= (uint8_t)~(1 << v);
                    koffChanged = true;
                    break;
                }
                case OpNoteOff:
                    koff |= (uint8_t)(1 << v);
                    koffChanged = true;
                    break;
                case OpPitch: {
                    uint8_t pl = fetch(), ph = fetch();
                    w.push_back({t, (uint8_t)(base | 2), pl});
                    w.push_back({t, (uint8_t)(base | 3), ph});
                    break;
                }
                case OpVolume: {
                    uint8_t vl = fetch(), vr = fetch();
                    w.push_back({t, (uint8_t)(base | 0), vl});
                    w.push_back({t, (uint8_t)(base | 1), vr});
                    break;
                }
                default:
                    stopped = true;
                    koff = 0xFF;
                    koffChanged = true;
                    kon = 0;
                    guard = 1 << 30;
                    break;
            }
        }
        if (koffChanged) w.push_back({t, 0x5C, koff});
        if (kon) w.push_back({t, 0x4C, kon});
    }
    return w;
}

// ---------------------------------------------------------------------------
// S-DSP model

namespace {

const int kRates[32] = {0,    2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256, 192, 160, 128, 96, 80,
                        64,   48,   40,   32,   24,   20,  16,  12,  10,  8,   6,   5,   4,   3,   2,  1};

struct DspModel {
    std::vector<uint8_t> mem;
    uint8_t regs[128] = {};
    uint64_t counter = 0;

    struct Voice {
        bool on = false;
        int brrAddr = 0;      // current block
        int pos = 0;          // 12-bit fixed point within decoded stream
        int buf[20] = {};     // decoded samples: [0..3] history, [4..19] current block
        int p1 = 0, p2 = 0;
        int env = 0;
        enum { Attack, Decay, Sustain, Release } state = Release;
        int envTimer = 0;
        bool endAfterBlock = false;
    } v[8];

    bool RateTick(Voice& vc, int rate) {
        if (rate == 0) return false;
        if (++vc.envTimer >= kRates[rate]) { vc.envTimer = 0; return true; }
        return false;
    }

    void DecodeBlock(Voice& vc) {
        for (int i = 0; i < 4; ++i) vc.buf[i] = vc.buf[16 + i];
        uint8_t h = mem[vc.brrAddr & 0xFFFF];
        int shift = h >> 4, filter = (h >> 2) & 3;
        for (int i = 0; i < 16; ++i) {
            int byte = mem[(vc.brrAddr + 1 + i / 2) & 0xFFFF];
            int nib = (i & 1) ? (byte & 15) : (byte >> 4);
            if (nib >= 8) nib -= 16;
            int s = shift <= 12 ? ((nib << shift) >> 1) : (nib < 0 ? -2048 : 0);
            int p1 = vc.p1, p2 = vc.p2;
            switch (filter) {
                case 1: s += p1 + ((-p1) >> 4); break;
                case 2: s += (p1 << 1) + ((-p1 * 3) >> 5) - p2 + (p2 >> 4); break;
                case 3: s += (p1 << 1) + ((-p1 * 13) >> 6) - p2 + ((p2 * 3) >> 4); break;
            }
            s = std::clamp(s, -32768, 32767);
            s = (int16_t)(s << 1) >> 1;
            vc.p2 = vc.p1;
            vc.p1 = s;
            vc.buf[4 + i] = s;
        }
        vc.endAfterBlock = h & 1;
    }

    void KeyOn(int i) {
        Voice& vc = v[i];
        int srcn = regs[(i << 4) | 4];
        int dir = regs[0x5D] << 8;
        vc.brrAddr = mem[(dir + srcn * 4) & 0xFFFF] | (mem[(dir + srcn * 4 + 1) & 0xFFFF] << 8);
        vc.pos = 0;
        vc.p1 = vc.p2 = 0;
        for (int& b : vc.buf) b = 0;
        DecodeBlock(vc);
        vc.env = 0;
        vc.envTimer = 0;
        vc.state = Voice::Attack;
        vc.on = true;
    }

    void Write(uint8_t reg, uint8_t val) {
        regs[reg & 0x7F] = val;
        if (reg == 0x5C) {
            for (int i = 0; i < 8; ++i)
                if (val & (1 << i)) v[i].state = Voice::Release;
        } else if (reg == 0x4C) {
            for (int i = 0; i < 8; ++i)
                if (val & (1 << i)) KeyOn(i);
        }
    }

    void Envelope(int i) {
        Voice& vc = v[i];
        uint8_t a1 = regs[(i << 4) | 5], a2 = regs[(i << 4) | 6];
        if (vc.state == Voice::Release) {
            vc.env = std::max(0, vc.env - 8);
            return;
        }
        if (!(a1 & 0x80)) {  // GAIN (direct mode only)
            uint8_t g = regs[(i << 4) | 7];
            if (!(g & 0x80)) vc.env = (g & 0x7F) * 16;
            return;
        }
        if (vc.state == Voice::Attack) {
            int ar = a1 & 15;
            int rate = ar * 2 + 1;
            if (RateTick(vc, rate)) vc.env += rate == 31 ? 1024 : 32;
            if (vc.env >= 0x7E0) { vc.env = std::min(vc.env, 0x7FF); vc.state = Voice::Decay; }
        } else if (vc.state == Voice::Decay) {
            int dr = (a1 >> 4) & 7;
            if (RateTick(vc, dr * 2 + 16)) vc.env -= ((vc.env - 1) >> 8) + 1;
            int sl = a2 >> 5;
            if ((vc.env >> 8) <= sl) vc.state = Voice::Sustain;
        } else {
            int sr = a2 & 31;
            if (RateTick(vc, sr)) vc.env -= ((vc.env - 1) >> 8) + 1;
        }
        vc.env = std::clamp(vc.env, 0, 0x7FF);
    }

    void Sample(int& outL, int& outR) {
        int sumL = 0, sumR = 0;
        for (int i = 0; i < 8; ++i) {
            Voice& vc = v[i];
            if (!vc.on) continue;
            Envelope(i);
            int idx = vc.pos >> 12, frac = vc.pos & 0xFFF;
            int s0 = vc.buf[4 + idx], s1 = idx + 1 < 16 ? vc.buf[4 + idx + 1] : vc.buf[4 + idx];
            int smp = s0 + (((s1 - s0) * frac) >> 12);
            int out = (smp * 2 * vc.env) >> 11;
            sumL += (out * (int8_t)regs[(i << 4) | 0]) >> 7;
            sumR += (out * (int8_t)regs[(i << 4) | 1]) >> 7;
            int pitch = (regs[(i << 4) | 2] | (regs[(i << 4) | 3] << 8)) & 0x3FFF;
            vc.pos += pitch;
            while ((vc.pos >> 12) >= 16) {
                vc.pos -= 16 << 12;
                if (vc.endAfterBlock) {
                    uint8_t h = mem[vc.brrAddr & 0xFFFF];
                    if (h & 2) {
                        int srcn = regs[(i << 4) | 4];
                        int dir = regs[0x5D] << 8;
                        vc.brrAddr = mem[(dir + srcn * 4 + 2) & 0xFFFF] | (mem[(dir + srcn * 4 + 3) & 0xFFFF] << 8);
                    } else {
                        vc.on = false;
                        vc.env = 0;
                        break;
                    }
                } else {
                    vc.brrAddr += 9;
                }
                DecodeBlock(vc);
            }
            if (vc.state == Voice::Release && vc.env == 0) vc.on = false;
        }
        outL = std::clamp((sumL * (int8_t)regs[0x0C]) >> 7, -32768, 32767);
        outR = std::clamp((sumR * (int8_t)regs[0x1C]) >> 7, -32768, 32767);
    }
};

}  // namespace

std::vector<int16_t> RenderPreview(const Build& b, int loops, double maxSeconds) {
    std::vector<int16_t> out;
    if (!b.ok) return out;
    int songTicks = (int)std::lround(b.info.seconds * kTickHz);
    int loopTick = (int)std::lround(b.info.loopStartSeconds * kTickHz);
    int total = songTicks + std::max(0, loops - 1) * (songTicks - loopTick) + 1;
    total = std::min(total, (int)(maxSeconds * kTickHz));
    auto writes = DriverWrites(b, total);

    DspModel dsp;
    dsp.mem.assign(0x10000, 0);
    std::copy(b.image.begin(), b.image.end(), dsp.mem.begin() + aram::kDriver);
    const int perTick = audio::kDspRate / kTickHz;  // 160 samples
    size_t wi = 0;
    out.reserve((size_t)total * perTick * 2);
    for (int t = 0; t <= total; ++t) {
        while (wi < writes.size() && writes[wi].tick == t) {
            dsp.Write(writes[wi].reg, writes[wi].value);
            ++wi;
        }
        for (int i = 0; i < perTick; ++i) {
            int l, r;
            dsp.Sample(l, r);
            out.push_back((int16_t)l);
            out.push_back((int16_t)r);
        }
    }
    // Fade the last 3 seconds of a looping preview.
    if (loops > 1) {
        size_t fade = std::min(out.size() / 2, (size_t)audio::kDspRate * 3);
        size_t startFrame = out.size() / 2 - fade;
        for (size_t f = 0; f < fade; ++f) {
            double g = 1.0 - (double)f / fade;
            out[(startFrame + f) * 2] = (int16_t)(out[(startFrame + f) * 2] * g);
            out[(startFrame + f) * 2 + 1] = (int16_t)(out[(startFrame + f) * 2 + 1] * g);
        }
    }
    return out;
}

}  // namespace snes::music
