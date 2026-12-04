#!/usr/bin/env python3
"""Writes the Meadow example song (an original 16-bar loop) as a format-1 MIDI file."""
import os
import struct
import sys

OUT = sys.argv[1] if len(sys.argv) > 1 else "examples/Meadow/assets/meadow_theme.mid"
PPQ = 480
NOTE = {"C": 0, "C#": 1, "D": 2, "D#": 3, "E": 4, "F": 5, "F#": 6, "G": 7, "G#": 8, "A": 9, "A#": 10, "B": 11}


def n(name):
    return 12 * (int(name[-1]) + 1) + NOTE[name[:-1]]


def vlq(v):
    out = [v & 0x7F]
    v >>= 7
    while v:
        out.insert(0, 0x80 | (v & 0x7F))
        v >>= 7
    return bytes(out)


class Track:
    def __init__(self):
        self.ev = []  # (tick, order, bytes)

    def add(self, tick, data):
        self.ev.append((tick, len(self.ev), bytes(data)))

    def note(self, ch, start_beats, beats, key, vel):
        t0 = int(round(start_beats * PPQ))
        t1 = int(round((start_beats + beats) * PPQ)) - 10
        self.add(t0, [0x90 | ch, key, vel])
        self.add(t1, [0x80 | ch, key, 0])

    def meta(self, tick, kind, payload):
        self.add(tick, [0xFF, kind] + list(vlq(len(payload))) + list(payload))

    def encode(self, end_tick):
        evs = sorted(self.ev, key=lambda e: (e[0], 0 if e[2][0] & 0xF0 == 0x80 else 1, e[1]))
        out, last = b"", 0
        for t, _, d in evs:
            out += vlq(t - last) + d
            last = t
        out += vlq(max(0, end_tick - last)) + b"\xff\x2f\x00"
        return b"MTrk" + struct.pack(">I", len(out)) + out


CHORDS = ["C", "Am", "F", "G", "C", "Am", "F", "G", "F", "G", "Em", "Am", "F", "G", "C", "C"]
VOICING = {"C": ["C4", "E4", "G4"], "Am": ["A3", "C4", "E4"], "F": ["A3", "C4", "F4"],
           "G": ["G3", "B3", "D4"], "Em": ["B3", "E4", "G4"]}
ROOT = {"C": "C2", "Am": "A1", "F": "F1", "G": "G1", "Em": "E2"}
MELODY = [
    [("E5", 1), ("G5", 1), ("C6", 1.5), ("B5", .5)],
    [("A5", 2), ("G5", 1), ("E5", 1)],
    [("F5", 1), ("A5", 1), ("C6", 1), ("A5", 1)],
    [("G5", 3), ("D5", 1)],
    [("E5", 1), ("G5", 1), ("C6", 1), ("D6", 1)],
    [("E6", 2), ("D6", 1), ("C6", 1)],
    [("A5", 1.5), ("G5", .5), ("F5", 1), ("A5", 1)],
    [("G5", 4)],
    [("A5", 1), ("C6", 1), ("F6", 1.5), ("E6", .5)],
    [("D6", 2), ("B5", 1), ("G5", 1)],
    [("B5", 1), ("E6", 1), ("D6", 1), ("B5", 1)],
    [("C6", 2), ("A5", 2)],
    [("A5", 1), ("C6", 1), ("F6", 1), ("E6", 1)],
    [("D6", 1), ("B5", 1), ("G5", 1), ("D6", 1)],
    [("C6", 2), ("G5", 1), ("E5", 1)],
    [("C6", 4)],
]

conductor, melody, strings, bass, drums = Track(), Track(), Track(), Track(), Track()
conductor.meta(0, 0x03, b"Meadow Theme")
conductor.meta(0, 0x51, struct.pack(">I", 60000000 // 112)[1:])  # 112 BPM
conductor.meta(0, 0x58, bytes([4, 2, 24, 8]))
conductor.meta(0, 0x06, b"loopStart")

for tr, ch, prog, vol, pan, name in ((melody, 0, 73, 110, 72, b"Flute"), (strings, 1, 48, 92, 50, b"Strings"),
                                     (bass, 2, 33, 110, 64, b"Bass"), (drums, 9, 0, 105, 64, b"Drums")):
    tr.meta(0, 0x03, name)
    tr.add(0, [0xC0 | ch, prog])
    tr.add(0, [0xB0 | ch, 7, vol])
    tr.add(0, [0xB0 | ch, 10, pan])

for bar, chord in enumerate(CHORDS):
    b0 = bar * 4
    beat = b0
    for name, length in MELODY[bar]:
        melody.note(0, beat, length, n(name), 100)
        beat += length
    for name in VOICING[chord]:
        strings.note(1, b0, 4, n(name), 64)
    root = n(ROOT[chord])
    for i, off in enumerate((0, 12, 7, 12)):
        bass.note(2, b0 + i, 0.9, root + off, 92)
    for e in range(8):
        drums.note(9, b0 + e * 0.5, 0.25, 42, 60 if e % 2 else 78)
    drums.note(9, b0, 0.5, 36, 112)
    drums.note(9, b0 + 2, 0.5, 36, 112)
    drums.note(9, b0 + 2.5, 0.5, 36, 90)
    drums.note(9, b0 + 1, 0.5, 38, 100)
    drums.note(9, b0 + 3, 0.5, 38, 100)
    if bar in (0, 8):
        drums.note(9, b0, 1, 49, 90)
# expressive touch: a small pitch bend on the last melody note
end = 16 * 4 * PPQ
for k, bend in enumerate((0, 600, 1200, 600, 0)):
    v = 8192 + bend
    melody.add(int(15.5 * 4 * PPQ) + k * 120, [0xE0, v & 0x7F, v >> 7])

tracks = [conductor, melody, strings, bass, drums]
data = b"MThd" + struct.pack(">IHHH", 6, 1, len(tracks), PPQ)
for t in tracks:
    data += t.encode(end)
os.makedirs(os.path.dirname(OUT) or ".", exist_ok=True)
open(OUT, "wb").write(data)
print(f"wrote {OUT} ({len(data)} bytes)")
