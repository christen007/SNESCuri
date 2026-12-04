#include "Audio.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace snes::audio {

namespace {
constexpr double kPi = 3.14159265358979323846;

int Clamp16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

// One BRR nibble through the S-DSP decoder (15-bit sample domain).
inline int DecodeNibble(int nib, int shift, int filter, int p1, int p2) {
    int s = shift <= 12 ? ((nib << shift) >> 1) : (nib < 0 ? -2048 : 0);
    switch (filter) {
        case 1: s += p1 + ((-p1) >> 4); break;
        case 2: s += (p1 << 1) + ((-p1 * 3) >> 5) - p2 + (p2 >> 4); break;
        case 3: s += (p1 << 1) + ((-p1 * 13) >> 6) - p2 + ((p2 * 3) >> 4); break;
        default: break;
    }
    s = Clamp16(s);
    return (int16_t)(s << 1) >> 1;
}

uint32_t g_rng = 0x1234567;
double Noise() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return ((g_rng >> 8) & 0xFFFF) / 32768.0 - 1.0;
}

std::vector<int16_t> Normalize(const std::vector<double>& v, double peak = 0.85) {
    double m = 1e-9;
    for (double x : v) m = std::max(m, std::fabs(x));
    std::vector<int16_t> out(v.size());
    for (size_t i = 0; i < v.size(); ++i) out[i] = (int16_t)std::lround(v[i] / m * peak * 32767);
    return out;
}

// Single-cycle waveform of 64 samples from harmonic amplitudes (index = harmonic number).
Sample Wave(const std::string& name, const std::vector<std::pair<int, double>>& harmonics) {
    const int N = 64;
    std::vector<double> v(N, 0.0);
    for (auto& h : harmonics)
        for (int i = 0; i < N; ++i) v[i] += h.second * std::sin(2 * kPi * h.first * i / N);
    Sample s;
    s.name = name;
    s.pcm = Normalize(v, 0.8);
    s.rate = kDspRate;
    s.loop = true;
    s.loopStart = 0;
    s.rootHz = (double)kDspRate / N;  // 500 Hz at pitch $1000
    return s;
}

std::vector<std::pair<int, double>> Series(int maxK, double (*amp)(int)) {
    std::vector<std::pair<int, double>> h;
    for (int k = 1; k <= maxK; ++k)
        if (amp(k) != 0.0) h.push_back({k, amp(k)});
    return h;
}

Sample Drum(const std::string& name, double seconds, double (*fn)(double t, int i)) {
    const int rate = 16000;
    int n = (int)(seconds * rate);
    std::vector<double> v(n);
    g_rng = 0xC0FFEE;
    for (int i = 0; i < n; ++i) v[i] = fn((double)i / rate, i);
    Sample s;
    s.name = name;
    s.pcm = Normalize(v, 0.9);
    s.rate = rate;
    s.fixedPitch = true;
    return s;
}

double SweepSine(double t, double f0, double f1, double tau) {
    // phase of an exponential frequency sweep from f0 to f1
    double f = f1 + (f0 - f1) * std::exp(-t / tau);
    (void)f;
    double phase = 2 * kPi * (f1 * t + (f0 - f1) * tau * (1 - std::exp(-t / tau)));
    return std::sin(phase);
}

std::vector<Instrument> MakeBuiltins() {
    std::vector<Instrument> v;
    auto add = [&](const char* id, const char* name, Sample s, uint8_t a1, uint8_t a2, float vol, bool drum = false) {
        Instrument in;
        in.id = id;
        in.name = name;
        in.sample = std::move(s);
        in.sample.name = name;
        in.adsr1 = a1;
        in.adsr2 = a2;
        in.volume = vol;
        in.isDrum = drum;
        v.push_back(std::move(in));
    };
    add("piano", "Piano", Wave("Piano", Series(10, [](int k) { return 1.0 / std::pow(k, 1.4); })), 0xDF, 0x6E, 1.0f);
    add("bell", "Bell", Wave("Bell", {{1, 1.0}, {2, 0.45}, {4, 0.35}, {8, 0.15}}), 0xBF, 0x4C, 0.9f);
    add("organ", "Organ", Wave("Organ", {{1, 1.0}, {2, 0.7}, {3, 0.5}, {4, 0.35}, {6, 0.25}, {8, 0.2}}), 0xFF, 0xE0, 0.75f);
    add("pluck", "Guitar / Pluck",
        Wave("Pluck", Series(12, [](int k) { return std::exp(-k / 6.0) / k; })), 0xCF, 0x50, 1.0f);
    add("bass", "Bass", Wave("Bass", {{1, 1.0}, {2, 0.35}, {3, 0.15}, {5, 0.06}}), 0xEF, 0xA8, 1.0f);
    add("strings", "Strings", Wave("Strings", Series(14, [](int k) { return 1.0 / k; })), 0xFA, 0xE0, 0.7f);
    add("brass", "Brass", Wave("Brass", Series(12, [](int k) { return 1.0 / std::pow(k, 0.8); })), 0xFC, 0xC2, 0.7f);
    add("reed", "Reed",
        Wave("Reed", Series(14, [](int k) { return std::sin(kPi * k * 0.25) / k; })), 0xFD, 0xE0, 0.75f);
    add("flute", "Flute", Wave("Flute", {{1, 1.0}, {2, 0.15}, {3, 0.05}}), 0xFB, 0xE0, 0.9f);
    add("square", "Square Lead", Wave("Square", Series(15, [](int k) { return (k & 1) ? 1.0 / k : 0.0; })), 0xFF,
        0xE0, 0.65f);
    add("saw", "Saw Lead", Wave("Saw", Series(15, [](int k) { return 1.0 / k; })), 0xFF, 0xE0, 0.65f);
    add("pad", "Soft Pad", Wave("Pad", {{1, 1.0}, {2, 0.3}, {3, 0.15}}), 0xF8, 0xE0, 0.8f);
    add("sine", "Sine", Wave("Sine", {{1, 1.0}}), 0xFF, 0xE0, 0.9f);

    add("drum-kick", "Kick", Drum("Kick", 0.25, [](double t, int) {
            return SweepSine(t, 160, 45, 0.035) * std::exp(-t / 0.09) + (t < 0.004 ? 0.6 : 0.0);
        }), 0xFF, 0xE0, 1.0f, true);
    add("drum-snare", "Snare", Drum("Snare", 0.2, [](double t, int) {
            return 0.75 * Noise() * std::exp(-t / 0.05) + 0.5 * std::sin(2 * kPi * 190 * t) * std::exp(-t / 0.035);
        }), 0xFF, 0xE0, 0.9f, true);
    add("drum-clap", "Clap", Drum("Clap", 0.18, [](double t, int) {
            double env = std::exp(-t / 0.04) + (t > 0.012 ? 0.7 * std::exp(-(t - 0.012) / 0.03) : 0.0);
            return Noise() * env;
        }), 0xFF, 0xE0, 0.8f, true);
    add("drum-hat", "Closed Hat", Drum("Closed Hat", 0.06, [](double t, int i) {
            static double last = 0;
            double n = Noise();
            double hp = n - last;  // crude high-pass
            last = n;
            (void)i;
            return hp * std::exp(-t / 0.015);
        }), 0xFF, 0xE0, 0.6f, true);
    add("drum-openhat", "Open Hat", Drum("Open Hat", 0.3, [](double t, int) {
            static double last = 0;
            double n = Noise();
            double hp = n - last;
            last = n;
            return hp * std::exp(-t / 0.09);
        }), 0xFF, 0xE0, 0.55f, true);
    add("drum-crash", "Crash", Drum("Crash", 0.7, [](double t, int) {
            static double last = 0;
            double n = Noise();
            double hp = n - 0.6 * last;
            last = n;
            return hp * std::exp(-t / 0.25);
        }), 0xFF, 0xE0, 0.55f, true);
    add("drum-ride", "Ride", Drum("Ride", 0.35, [](double t, int) {
            static double last = 0;
            double n = Noise();
            double hp = n - last;
            last = n;
            return 0.6 * hp * std::exp(-t / 0.12) + 0.25 * std::sin(2 * kPi * 3200 * t) * std::exp(-t / 0.1);
        }), 0xFF, 0xE0, 0.5f, true);
    add("drum-tom", "Tom", Drum("Tom", 0.3, [](double t, int) {
            return SweepSine(t, 220, 120, 0.06) * std::exp(-t / 0.1);
        }), 0xFF, 0xE0, 0.9f, true);
    return v;
}

}  // namespace

double NoteHz(double note) { return 440.0 * std::pow(2.0, (note - 69.0) / 12.0); }

// ---------------------------------------------------------------------------
// BRR

Brr EncodeBrr(const Sample& in) {
    Brr out;
    out.pcmRate = in.rate;
    out.loop = in.loop;
    std::vector<int> src(in.pcm.begin(), in.pcm.end());
    int loopStart = 0;
    if (in.loop && !src.empty()) {
        int ls = std::clamp(in.loopStart, 0, (int)src.size() - 1);
        int len = (int)src.size() - ls;
        loopStart = ((ls + 8) / 16) * 16;
        int loopLen = std::max(16, ((len + 8) / 16) * 16);
        std::vector<int> body;
        for (int i = 0; i < loopLen; ++i) body.push_back(src[ls + (i % len)]);
        src.resize(loopStart);
        // Samples between the rounded loop start and the original one keep their content.
        for (int i = (int)src.size(); i < loopStart; ++i) src.push_back(in.pcm[std::min(i, (int)in.pcm.size() - 1)]);
        src.insert(src.end(), body.begin(), body.end());
    } else {
        while (src.size() % 16) src.push_back(0);
        src.insert(src.end(), 16, 0);  // trailing silent block
    }
    if (src.empty()) src.assign(16, 0);
    out.samples = (int)src.size();
    out.loopOffset = (loopStart / 16) * 9;

    int p1 = 0, p2 = 0;
    const int blocks = (int)src.size() / 16;
    for (int b = 0; b < blocks; ++b) {
        bool forceZero = (b == 0) || (in.loop && b * 16 == loopStart);
        long long bestErr = LLONG_MAX;
        int bestShift = 0, bestFilter = 0;
        uint8_t bestNib[16] = {};
        int bestP1 = 0, bestP2 = 0;
        for (int f = 0; f < (forceZero ? 1 : 4); ++f)
            for (int sh = 0; sh <= 12; ++sh) {
                int q1 = p1, q2 = p2;
                long long err = 0;
                uint8_t nib[16];
                for (int i = 0; i < 16; ++i) {
                    int target = src[b * 16 + i] >> 1;
                    int pred = DecodeNibble(0, 0, f, q1, q2);  // filter prediction alone
                    double ideal = (double)(target - pred) * 2.0 / (double)(1 << sh);
                    int n = (int)std::lround(ideal);
                    n = std::clamp(n, -8, 7);
                    int s = DecodeNibble(n, sh, f, q1, q2);
                    // try neighbors in case of clamping effects
                    for (int d = -1; d <= 1; d += 2) {
                        int n2 = n + d;
                        if (n2 < -8 || n2 > 7) continue;
                        int s2 = DecodeNibble(n2, sh, f, q1, q2);
                        if (std::abs(s2 - target) < std::abs(s - target)) { n = n2; s = s2; }
                    }
                    long long e = s - target;
                    err += e * e;
                    nib[i] = (uint8_t)(n & 15);
                    q2 = q1;
                    q1 = s;
                    if (err >= bestErr) break;
                }
                if (err < bestErr) {
                    bestErr = err;
                    bestShift = sh;
                    bestFilter = f;
                    std::memcpy(bestNib, nib, 16);
                    bestP1 = q1;
                    bestP2 = q2;
                }
            }
        bool last = (b == blocks - 1);
        uint8_t header = (uint8_t)((bestShift << 4) | (bestFilter << 2) | (in.loop ? 2 : 0) | (last ? 1 : 0));
        out.data.push_back(header);
        for (int i = 0; i < 16; i += 2) out.data.push_back((uint8_t)((bestNib[i] << 4) | bestNib[i + 1]));
        p1 = bestP1;
        p2 = bestP2;
    }
    return out;
}

std::vector<int16_t> DecodeBrr(const std::vector<uint8_t>& brr) {
    std::vector<int16_t> out;
    int p1 = 0, p2 = 0;
    for (size_t b = 0; b + 9 <= brr.size(); b += 9) {
        uint8_t h = brr[b];
        int shift = h >> 4, filter = (h >> 2) & 3;
        for (int i = 0; i < 16; ++i) {
            int byte = brr[b + 1 + i / 2];
            int nib = (i & 1) ? (byte & 15) : (byte >> 4);
            if (nib >= 8) nib -= 16;
            int s = DecodeNibble(nib, shift, filter, p1, p2);
            p2 = p1;
            p1 = s;
            out.push_back((int16_t)(s * 2));
        }
        if (h & 1) break;
    }
    return out;
}

Sample Resample(const Sample& s, int newRate) {
    if (newRate == s.rate || s.pcm.empty()) return s;
    Sample o = s;
    double ratio = (double)s.rate / newRate;
    int n = std::max(1, (int)std::lround(s.pcm.size() / ratio));
    o.pcm.resize(n);
    // simple low-pass when downsampling: average over the source span
    for (int i = 0; i < n; ++i) {
        double pos = i * ratio;
        if (ratio > 1.0) {
            int a = (int)pos, b = std::min((int)s.pcm.size(), (int)std::ceil(pos + ratio));
            double sum = 0;
            int c = 0;
            for (int k = a; k < b; ++k, ++c) sum += s.pcm[k];
            o.pcm[i] = (int16_t)(c ? sum / c : 0);
        } else {
            int a = (int)pos;
            double f = pos - a;
            int b = std::min(a + 1, (int)s.pcm.size() - 1);
            o.pcm[i] = (int16_t)std::lround(s.pcm[a] * (1 - f) + s.pcm[b] * f);
        }
    }
    o.rate = newRate;
    o.loopStart = (int)std::lround(s.loopStart / ratio);
    return o;
}

// ---------------------------------------------------------------------------
// WAV

bool LoadWav(const std::string& path, Sample& out, std::string& error) {
    std::ifstream f(std::filesystem::u8path(path), std::ios::binary);
    if (!f) { error = "Cannot open " + path; return false; }
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto u16 = [&](size_t o) { return (uint32_t)(d[o] | (d[o + 1] << 8)); };
    auto u32 = [&](size_t o) { return (uint32_t)(d[o] | (d[o + 1] << 8) | (d[o + 2] << 16) | ((uint32_t)d[o + 3] << 24)); };
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) || std::memcmp(&d[8], "WAVE", 4)) {
        error = "Not a WAV file.";
        return false;
    }
    int fmtTag = 0, channels = 0, rate = 0, bits = 0;
    size_t dataOff = 0, dataLen = 0;
    bool hasSmpl = false;
    int unity = 60;
    double fraction = 0;
    int loopS = -1, loopE = -1;
    for (size_t p = 12; p + 8 <= d.size();) {
        std::string id((const char*)&d[p], 4);
        size_t len = u32(p + 4), body = p + 8;
        if (body + len > d.size()) len = d.size() - body;
        if (id == "fmt " && len >= 16) {
            fmtTag = (int)u16(body);
            channels = (int)u16(body + 2);
            rate = (int)u32(body + 4);
            bits = (int)u16(body + 14);
            if (fmtTag == 0xFFFE && len >= 26) fmtTag = (int)u16(body + 24);
        } else if (id == "data") {
            dataOff = body;
            dataLen = len;
        } else if (id == "smpl" && len >= 36) {
            hasSmpl = true;
            unity = (int)u32(body + 12);
            fraction = u32(body + 16) / 4294967296.0;
            if (u32(body + 28) > 0 && len >= 60) {
                loopS = (int)u32(body + 36 + 8);
                loopE = (int)u32(body + 36 + 12);
            }
        }
        p = body + len + (len & 1);
    }
    if (!dataOff || channels < 1 || rate < 1000) { error = "WAV file has no usable audio data."; return false; }
    if (!((fmtTag == 1 && (bits == 8 || bits == 16 || bits == 24)) || (fmtTag == 3 && bits == 32))) {
        error = "Unsupported WAV encoding; use 8/16/24-bit PCM or 32-bit float.";
        return false;
    }
    int bps = bits / 8;
    size_t frames = dataLen / ((size_t)bps * channels);
    if (frames > (size_t)rate * 20) { error = "WAV is longer than 20 seconds; SNES samples must be short."; return false; }
    std::vector<double> mono(frames);
    for (size_t i = 0; i < frames; ++i) {
        double sum = 0;
        for (int c = 0; c < channels; ++c) {
            size_t o = dataOff + (i * channels + c) * bps;
            double v;
            if (fmtTag == 3) { float fl; std::memcpy(&fl, &d[o], 4); v = fl; }
            else if (bits == 8) v = (d[o] - 128) / 128.0;
            else if (bits == 16) v = (int16_t)u16(o) / 32768.0;
            else v = (double)((int32_t)((d[o] << 8) | (d[o + 1] << 16) | ((uint32_t)d[o + 2] << 24)) >> 8) / 8388608.0;
            sum += v;
        }
        mono[i] = sum / channels;
    }
    out = Sample{};
    out.name = std::filesystem::u8path(path).stem().u8string();
    out.pcm = Normalize(mono, 0.89);
    out.rate = rate;
    out.rootHz = NoteHz(unity + fraction);
    if (hasSmpl && loopS >= 0 && loopE > loopS && loopE <= (int)frames) {
        out.loop = true;
        out.loopStart = loopS;
        out.pcm.resize((size_t)loopE + 1 <= out.pcm.size() ? (size_t)loopE + 1 : out.pcm.size());
    }
    return true;
}

bool WriteWav(const std::string& path, const std::vector<int16_t>& pcm, int channels, int rate, std::string& error) {
    std::ofstream f(std::filesystem::u8path(path), std::ios::binary);
    if (!f) { error = "Cannot write " + path; return false; }
    auto w32 = [&](uint32_t v) { f.put((char)v).put((char)(v >> 8)).put((char)(v >> 16)).put((char)(v >> 24)); };
    auto w16 = [&](uint16_t v) { f.put((char)v).put((char)(v >> 8)); };
    uint32_t bytes = (uint32_t)pcm.size() * 2;
    f.write("RIFF", 4); w32(36 + bytes); f.write("WAVE", 4);
    f.write("fmt ", 4); w32(16); w16(1); w16((uint16_t)channels); w32((uint32_t)rate);
    w32((uint32_t)rate * channels * 2); w16((uint16_t)(channels * 2)); w16(16);
    f.write("data", 4); w32(bytes);
    f.write((const char*)pcm.data(), bytes);
    return (bool)f;
}

// ---------------------------------------------------------------------------
// Built-ins and General MIDI mapping

const std::vector<Instrument>& BuiltinInstruments() {
    static const std::vector<Instrument> v = MakeBuiltins();
    return v;
}

const Instrument* FindBuiltin(const std::string& id) {
    for (auto& i : BuiltinInstruments())
        if (i.id == id) return &i;
    return nullptr;
}

std::string GmInstrumentFor(int p) {
    switch ((p / 8) & 15) {
        case 0: return "piano";
        case 1: return "bell";
        case 2: return "organ";
        case 3: return "pluck";
        case 4: return "bass";
        case 5: return "strings";
        case 6: return (p >= 52 && p <= 54) ? "pad" : "strings";
        case 7: return "brass";
        case 8: return "reed";
        case 9: return "flute";
        case 10: return p == 81 ? "saw" : "square";
        case 11: return "pad";
        case 12: return "pad";
        case 13: return "pluck";
        case 14: return "bell";
        default: return "sine";
    }
}

std::string GmDrumFor(int note, double& scale) {
    scale = 1.0;
    switch (note) {
        case 35: case 36: return "drum-kick";
        case 37: scale = 1.4; return "drum-snare";
        case 38: case 40: return "drum-snare";
        case 39: return "drum-clap";
        case 42: case 44: return "drum-hat";
        case 46: return "drum-openhat";
        case 49: case 52: case 55: case 57: return "drum-crash";
        case 51: case 53: case 59: return "drum-ride";
        case 41: scale = 0.7; return "drum-tom";
        case 43: scale = 0.8; return "drum-tom";
        case 45: scale = 0.9; return "drum-tom";
        case 47: scale = 1.0; return "drum-tom";
        case 48: scale = 1.12; return "drum-tom";
        case 50: scale = 1.25; return "drum-tom";
        default: return "";
    }
}

}  // namespace snes::audio
