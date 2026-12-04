// SNES audio building blocks: PCM samples, BRR encoding, WAV import and the
// built-in instrument set.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace snes::audio {

constexpr int kDspRate = 32000;  // S-DSP output rate; pitch $1000 plays samples at this rate

struct Sample {
    std::string name;
    std::vector<int16_t> pcm;   // mono
    int rate = kDspRate;        // sample rate of pcm
    bool loop = false;
    int loopStart = 0;          // in samples
    double rootHz = 261.63;     // pitch of the recording (pitched instruments)
    bool fixedPitch = false;    // drums: always played at the recorded pitch
};

// Encoded BRR data. Loop start is rounded to a 16-sample block.
struct Brr {
    std::vector<uint8_t> data;  // 9 bytes per 16 samples
    bool loop = false;
    int loopOffset = 0;         // bytes from start
    int pcmRate = kDspRate;
    int samples = 0;
};

// Encodes with the best filter/shift per block (filter 0 on the first and loop-start blocks).
Brr EncodeBrr(const Sample& s);
// Decodes one pass of a BRR stream (no looping); used by tests.
std::vector<int16_t> DecodeBrr(const std::vector<uint8_t>& brr);

// Resample (linear) to a new rate; loop points are scaled.
Sample Resample(const Sample& s, int newRate);

// WAV: 8/16/24-bit PCM or 32-bit float, any channel count (mixed to mono).
// Reads the "smpl" chunk for root note and loop points when present.
bool LoadWav(const std::string& path, Sample& out, std::string& error);
bool WriteWav(const std::string& path, const std::vector<int16_t>& interleaved, int channels, int rate,
              std::string& error);

// ---------------- Built-in instruments ----------------

struct Instrument {
    std::string id;       // stable id used in project files, e.g. "square", "drum-kick"
    std::string name;     // display name
    Sample sample;
    uint8_t adsr1 = 0xFF, adsr2 = 0xE0, gain = 0x7F;
    float volume = 1.0f;  // relative loudness trim
    bool isDrum = false;
};

const std::vector<Instrument>& BuiltinInstruments();
const Instrument* FindBuiltin(const std::string& id);
// General MIDI program (0-127) -> built-in melodic instrument id.
std::string GmInstrumentFor(int program);
// General MIDI drum note (channel 10) -> drum id and pitch scale (1.0 = recorded pitch). "" if unmapped.
std::string GmDrumFor(int note, double& pitchScale);

double NoteHz(double note);  // MIDI note -> Hz (A4 = 440)

}  // namespace snes::audio
