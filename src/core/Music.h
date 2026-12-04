// MIDI -> SNES music: song conversion, audio RAM image, and a DSP model used
// for the editor preview.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "Audio.h"
#include "Midi.h"

namespace snes::music {

// ---------------- Project settings ----------------

struct ChannelSetting {
    int channel = 0;              // 0-15
    std::string instrument = "auto";  // "auto", builtin id, or "wav:<project-relative path>"
    int volume = 100;             // percent
    int transpose = 0;            // semitones
    bool mute = false;
};

struct CustomSample {
    std::string source;           // project-relative WAV path
    int rootNote = 60;            // MIDI note the recording plays at
    bool useFileRoot = true;      // use the WAV "smpl" root note when present
    bool loop = false;
    bool useFileLoop = true;      // loop points from the WAV when present
    int rate = 16000;             // stored sample rate (lower = less audio RAM)
    uint8_t adsr1 = 0xFF, adsr2 = 0xE0;
};

struct Settings {
    std::string midiSource;       // project-relative .mid path ("" = no music)
    int masterVolume = 100;       // 0-127
    std::vector<ChannelSetting> channels;
    std::vector<CustomSample> samples;

    ChannelSetting& Channel(int ch);                 // creates on demand
    const ChannelSetting* FindChannel(int ch) const;
};

// ---------------- Driver interface (must match runtime/spc_driver.s) ----------------

namespace aram {
constexpr int kDriver = 0x0200;   // driver code
constexpr int kDir = 0x0C00;      // sample directory (DIR = $0C)
constexpr int kInstr = 0x0D00;    // instrument table: srcn, adsr1, adsr2, gain
constexpr int kSong = 0x0E00;     // song header: loop address (2), master volume (1), reserved (1)
constexpr int kEvents = 0x0E04;   // event stream
constexpr int kEnd = 0xFFC0;      // first byte not available (IPL ROM area)
constexpr int kMaxInstruments = 64;
}  // namespace aram

constexpr int kTickHz = 200;      // driver tick rate (timer 0, divider 40)

// Event opcodes
enum : uint8_t { OpEnd = 0x00, OpWait16 = 0x80, OpNoteOn = 0x90, OpNoteOff = 0xA0, OpPitch = 0xB0, OpVolume = 0xC0 };

// ---------------- Conversion ----------------

struct ChannelInfo {
    bool used = false;
    int program = 0;
    int notes = 0;
    int lowest = 127, highest = 0;
    std::string instrumentId;   // what "auto" resolved to
};

struct SongInfo {
    double seconds = 0;
    int notes = 0;
    int maxPolyphony = 0;
    int stolenNotes = 0;
    int droppedDrums = 0;
    int pitchClamped = 0;
    bool loops = true;
    double loopStartSeconds = 0;
    std::array<ChannelInfo, 16> channels;
};

struct InstrumentSlot {
    std::string id;          // builtin id or wav:path
    std::string name;
    audio::Brr brr;
    int aramAddr = 0;
    uint8_t adsr1 = 0xFF, adsr2 = 0xE0, gain = 0x7F;
};

struct Build {
    bool ok = false;
    std::string error;
    std::vector<std::string> warnings;
    SongInfo info;
    std::vector<InstrumentSlot> instruments;
    std::vector<uint8_t> events;   // event stream as stored at kEvents
    int loopAddr = 0;              // ARAM address to jump to at OpEnd (0 = stop)
    uint8_t masterVolume = 100;
    std::vector<uint8_t> image;    // ARAM contents from $0200 up to the last used byte (uploaded by the ROM)
    int aramUsed() const { return (int)image.size() + aram::kDriver; }
    int sampleBytes = 0;
};

// The SPC700 driver binary (embedded from runtime/spc_driver.bin).
const std::vector<uint8_t>& DriverBinary();

Build Convert(const midi::File& mf, const Settings& s, const std::string& projectFolder);

// ---------------- Driver behaviour & DSP model ----------------

struct DspWrite {
    int tick;      // 0 = init, n = n-th timer tick
    uint8_t reg, value;
};

// Exactly the register writes the SPC700 driver performs for the first `ticks` ticks.
std::vector<DspWrite> DriverWrites(const Build& b, int ticks);

// Renders the song through a model of the S-DSP (32 kHz stereo, interleaved).
// Plays up to `loops` passes of the looped section, then fades out.
std::vector<int16_t> RenderPreview(const Build& b, int loops = 2, double maxSeconds = 600.0);

}  // namespace snes::music
