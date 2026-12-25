#include "building/CommandMusic.h"
#include "core/Json.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <string>

using namespace infinite;
using namespace infinite::formats;

namespace {
formats::Midi sampleMidi() {
    formats::Midi midi{};
    midi.format = 1;
    midi.trackCount = 2;
    midi.division = 480;
    midi.ticksPerQuarter = 480;
    midi.endTick = 600;
    midi.durationMicroseconds = 625'000;
    const auto add = [&](uint64_t start, uint64_t end, uint64_t startMicroseconds,
        uint64_t endMicroseconds, uint8_t channel, uint8_t note, uint8_t velocity,
        uint8_t program, bool percussion) {
        formats::MidiNote value{};
        value.startTick = start;
        value.keyReleaseTick = end;
        value.endTick = end;
        value.startMicroseconds = startMicroseconds;
        value.endMicroseconds = endMicroseconds;
        value.channel = channel;
        value.note = note;
        value.velocity = velocity;
        value.program = program;
        value.pitchBendRangeCents = 200;
        value.percussion = percussion;
        midi.notes.push_back(value);
    };
    add(0, 240, 500'000, 625'000, 0, 73, 100, 73, false);
    add(0, 240, 123'456, 250'000, 0, 60, 100, 0, false);
    add(0, 0, 0, 125'000, 9, 35, 64, 0, true);
    add(0, 500'000, 500'000, 625'000, 1, 100, 127, 0, false);
    add(0, 250'000, 250'000, 375'000, 1, 20, 127, 0, false);
    return midi;
}

void requireError(const char* code, auto&& operation) {
    bool rejected = false;
    try {
        operation();
    } catch (const Error& error) {
        rejected = error.code == code;
    }
    assert(rejected);
}
}

int main() {
    const formats::Midi midi = sampleMidi();
    const building::CommandMusicPlan plan = building::compileCommandMusic(midi, {10, 64, -5});
    assert(plan.durationTicks == 13);
    assert(plan.points.size() == 5);
    assert(plan.points[0].tick == 0 && plan.points[0].sound == "note.bd");
    assert(plan.points[0].pitch == 1.0 && plan.points[0].command ==
        "/playsound note.bd @a 10 64 -5 0.504 1.000");
    assert(plan.points[1].startMicroseconds == 123'456 && plan.points[1].tick == 2);
    assert(plan.points[1].sound == "note.harp" && plan.points[1].command ==
        "/playsound note.harp @a 10 64 -5 0.787 0.707");
    assert(plan.points[2].startMicroseconds == 250'000 && plan.points[2].pitch < 0.562);
    assert(plan.points[3].startMicroseconds == 500'000 && plan.points[3].sound == "note.flute");
    assert(plan.points[4].startMicroseconds == 500'000 && plan.points[4].pitch > 1.78);

    const formats::Bdx layout = building::compileCommandMusicLayout(plan);
    assert(layout.blocks.size() == plan.points.size());
    assert(layout.blocks[0].identifier == "minecraft:impulse_command_block");
    assert(layout.blocks[1].identifier == "minecraft:chain_command_block");
    assert(layout.blocks[0].command && layout.blocks[0].command->mode == 0 &&
        layout.blocks[0].command->tickDelay == 0 && layout.blocks[0].command->needRedstone);
    assert(layout.blocks[1].command && layout.blocks[1].command->mode == 2 &&
        layout.blocks[1].command->tickDelay == 2 && !layout.blocks[1].command->needRedstone);
    assert(layout.blocks.back().command->text == plan.points.back().command);
    assert(formats::readBdx(formats::writeBdx(layout)) == layout);

    const Json summary = building::commandMusicJson(midi, plan, false);
    assert(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(summary.get(), "commandsIncluded")));
    assert(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(summary.get(), "sample")) == 5);
    assert(!cJSON_GetObjectItemCaseSensitive(summary.get(), "commands"));
    const Json report = building::commandMusicJson(midi, plan, true);
    const cJSON* commands = cJSON_GetObjectItemCaseSensitive(report.get(), "commands");
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(report.get(), "commandsIncluded")));
    assert(cJSON_GetArraySize(commands) == 5);
    assert(std::string(cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(commands, 1), "command")->valuestring) ==
        "/playsound note.harp @a 10 64 -5 0.787 0.707");

    formats::Midi empty = midi;
    empty.notes.clear();
    requireError("music_empty", [&] { building::compileCommandMusic(empty, {0, 0, 0}); });
    requireError("music_origin", [&] { building::compileCommandMusic(midi, {30000001, 0, 0}); });
}
