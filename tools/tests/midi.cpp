#include "formats/Midi.h"
#include "core/Json.h"

#include <cassert>
#include <cstdint>
#include <vector>

namespace {

void append16(std::vector<uint8_t>& bytes, uint16_t value) {
    bytes.push_back(static_cast<uint8_t>(value >> 8U));
    bytes.push_back(static_cast<uint8_t>(value));
}

void append32(std::vector<uint8_t>& bytes, uint32_t value) {
    bytes.push_back(static_cast<uint8_t>(value >> 24U));
    bytes.push_back(static_cast<uint8_t>(value >> 16U));
    bytes.push_back(static_cast<uint8_t>(value >> 8U));
    bytes.push_back(static_cast<uint8_t>(value));
}

std::vector<uint8_t> makeMidi(uint16_t format, uint16_t division,
                              const std::vector<std::vector<uint8_t>>& tracks) {
    std::vector<uint8_t> bytes{'M', 'T', 'h', 'd'};
    append32(bytes, 6);
    append16(bytes, format);
    append16(bytes, static_cast<uint16_t>(tracks.size()));
    append16(bytes, division);
    for (const std::vector<uint8_t>& track : tracks) {
        bytes.insert(bytes.end(), {'M', 'T', 'r', 'k'});
        append32(bytes, static_cast<uint32_t>(track.size()));
        bytes.insert(bytes.end(), track.begin(), track.end());
    }
    return bytes;
}

void requireRejected(const std::vector<uint8_t>& bytes) {
    bool rejected = false;
    try {
        infinite::formats::readMidi(bytes);
    } catch (const infinite::Error& error) {
        rejected = error.code == "midi_file";
    }
    assert(rejected);
}

void verifyTempoSustainAndPercussion() {
    const std::vector<uint8_t> melody{
        0x00, 0xff, 0x51, 0x03, 0x07, 0xa1, 0x20,
        0x00, 0xc0, 0x05,
        0x00, 0xe0, 0x00, 0x50,
        0x00, 0x90, 0x3c, 0x64,
        0x81, 0x70, 0xb0, 0x40, 0x7f,
        0x81, 0x70, 0x80, 0x3c, 0x40,
        0x78, 0xb0, 0x40, 0x00,
        0x00, 0xff, 0x2f, 0x00
    };
    const std::vector<uint8_t> percussion{
        0x00, 0x99, 0x23, 0x5a,
        0x81, 0x70, 0x89, 0x23, 0x00,
        0x00, 0xff, 0x2f, 0x00
    };

    const infinite::formats::Midi midi = infinite::formats::readMidi(
        makeMidi(1, 480, {melody, percussion}));
    assert(midi.format == 1);
    assert(midi.trackCount == 2);
    assert(midi.ticksPerQuarter == 480);
    assert(midi.endTick == 600);
    assert(midi.durationMicroseconds == 625'000);
    assert(midi.tempos.size() == 1);
    assert(midi.tempos.front().microsecondsPerQuarter == 500'000);
    assert(midi.programs.size() == 1 && midi.programs.front().program == 5);
    assert(midi.pitchBends.size() == 1 && midi.pitchBends.front().value == 2048);
    assert(midi.controls.size() == 2);
    assert(midi.notes.size() == 2);

    const infinite::formats::MidiNote& note = midi.notes[0];
    assert(note.note == 60 && note.program == 5 && note.velocity == 100);
    assert(note.pitchBend == 2048 && note.pitchBendRangeCents == 200);
    assert(note.hasKeyRelease && note.keyReleaseTick == 480 && note.releaseVelocity == 64);
    assert(note.sustainExtended && note.endedBySustainRelease && note.endTick == 600);
    assert(note.startMicroseconds == 0 && note.endMicroseconds == 625'000);

    const infinite::formats::MidiNote& drum = midi.notes[1];
    assert(drum.percussion && drum.channel == 9 && drum.note == 35);
    assert(drum.endTick == 240 && drum.endMicroseconds == 250'000);
}

void verifySmpteTimingAndRunningStatus() {
    const std::vector<uint8_t> track{
        0x00, 0x90, 0x3c, 0x64,
        0x87, 0x68, 0x3c, 0x00,
        0x00, 0xff, 0x2f, 0x00
    };
    const infinite::formats::Midi midi = infinite::formats::readMidi(
        makeMidi(0, 0xe728, {track}));
    assert(midi.usesSmpte);
    assert(midi.framesPerSecondCode == -25);
    assert(midi.ticksPerFrame == 40);
    assert(midi.notes.size() == 1);
    assert(midi.notes.front().endTick == 1'000);
    assert(midi.durationMicroseconds == 1'000'000);
}

void verifyMalformedInputRejection() {
    const std::vector<uint8_t> oneNote{
        0x00, 0x90, 0x3c, 0x64,
        0x00, 0xff, 0x2f, 0x00
    };
    requireRejected(makeMidi(2, 480, {oneNote}));

    const std::vector<uint8_t> zeroTempo{
        0x00, 0xff, 0x51, 0x03, 0x00, 0x00, 0x00,
        0x00, 0xff, 0x2f, 0x00
    };
    requireRejected(makeMidi(0, 480, {zeroTempo}));

    const std::vector<uint8_t> invalidRunningStatus{
        0x00, 0x3c, 0x64,
        0x00, 0xff, 0x2f, 0x00
    };
    requireRejected(makeMidi(0, 480, {invalidRunningStatus}));
}

}

int main() {
    verifyTempoSustainAndPercussion();
    verifySmpteTimingAndRunningStatus();
    verifyMalformedInputRejection();
}
