#include "core/Json.h"
#include "formats/Midi.h"
#include "infinite_rust.h"
#include "infinite_rust_formats.h"
#include "infinite_rust_wire.h"
#include "platform/net/BuildingRpc.h"
#include "platform/net/InventoryWire.h"
#include "platform/net/ItemStackResponse.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace infinite;

void appendU16Le(std::string& out, uint16_t v) {
    out.push_back(static_cast<char>(v & 0xff));
    out.push_back(static_cast<char>((v >> 8) & 0xff));
}

void appendU32Le(std::string& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((v >> (i * 8)) & 0xff));
}

void appendU16Be(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
    out.push_back(static_cast<uint8_t>(v & 0xff));
}

void appendU32Be(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 3; i >= 0; --i) out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xff));
}

void appendMsgpackBin(std::string& out, std::string_view text) {
    assert(text.size() <= 255);
    out.push_back(static_cast<char>(0xc4));
    out.push_back(static_cast<char>(text.size()));
    out.append(text);
}

std::string wrapBuildingRpc(std::string_view msgpackPayload, uint32_t trailer = 9753608U) {
    std::string packet;
    uint32_t len = static_cast<uint32_t>(msgpackPayload.size());
    while (len >= 0x80) {
        packet.push_back(static_cast<char>((len & 0x7f) | 0x80));
        len >>= 7;
    }
    packet.push_back(static_cast<char>(len));
    packet.append(msgpackPayload);
    appendU32Le(packet, trailer);
    return packet;
}

template <typename Fn>
void expectError(Fn&& fn, std::string_view expectedCode) {
    try {
        fn();
        assert(false && "expected Error was not thrown");
    } catch (const Error& err) {
        assert(err.code == expectedCode);
    }
}

void testBuildingRpc() {
    const std::string encoded = net::buildingCommand(123456, "/setblock 0 64 0 stone", "infinitecz_build_1");
    assert(!encoded.empty());
    assert(static_cast<uint8_t>(encoded.front()) == 0x82);
    assert(encoded.find("ExecuteCommandEvent") != std::string::npos);
    assert(encoded.find("123456") != std::string::npos);
    assert(encoded.find("/setblock 0 64 0 stone") != std::string::npos);
    assert(encoded.find("infinitecz_build_1") != std::string::npos);

    expectError([] { net::buildingCommand(-1, "/say hi", "u1"); }, "building_rpc_argument");
    expectError([] { net::buildingCommand(1, "", "u1"); }, "building_rpc_argument");
    expectError([] { net::buildingCommand(1, std::string_view("a\0b", 3), "u1"); }, "building_rpc_argument");
    expectError([] { net::buildingCommand(1, "/say hi", std::string_view("u\0x", 3)); }, "building_rpc_argument");

    // Valid Executed reply with unknown nested extra field skipped
    {
        std::string payload;
        payload.push_back(static_cast<char>(0x93));
        appendMsgpackBin(payload, "ModEventS2C");
        payload.push_back(static_cast<char>(0x94));
        appendMsgpackBin(payload, "Minecraft");
        appendMsgpackBin(payload, "aiCommand");
        appendMsgpackBin(payload, "AfterExecuteCommandEvent");
        payload.push_back(static_cast<char>(0x83));
        appendMsgpackBin(payload, "uuid");
        appendMsgpackBin(payload, "infinitecz_build_42");
        appendMsgpackBin(payload, "executeResult");
        payload.push_back(static_cast<char>(0xc3));
        appendMsgpackBin(payload, "extra");
        payload.push_back(static_cast<char>(0x92));
        payload.push_back(static_cast<char>(0x01));
        payload.push_back(static_cast<char>(0xc2));
        payload.push_back(static_cast<char>(0xc0));

        const std::optional<net::BuildingReply> reply = net::readBuildingReply(wrapBuildingRpc(payload));
        assert(reply.has_value());
        assert(reply->kind == net::BuildingReply::Kind::Executed);
        assert(reply->success);
        assert(reply->uuid == "infinitecz_build_42");
    }

    // Valid Output & Unavailable replies
    {
        std::string outPayload;
        outPayload.push_back(static_cast<char>(0x93));
        appendMsgpackBin(outPayload, "ModEventS2C");
        outPayload.push_back(static_cast<char>(0x94));
        appendMsgpackBin(outPayload, "Minecraft");
        appendMsgpackBin(outPayload, "aiCommand");
        appendMsgpackBin(outPayload, "ExecuteCommandOutputEvent");
        outPayload.push_back(static_cast<char>(0x81));
        appendMsgpackBin(outPayload, "uuid");
        appendMsgpackBin(outPayload, "infinitecz_build_out");
        outPayload.push_back(static_cast<char>(0xc0));

        const std::optional<net::BuildingReply> reply = net::readBuildingReply(wrapBuildingRpc(outPayload));
        assert(reply.has_value());
        assert(reply->kind == net::BuildingReply::Kind::Output);
        assert(reply->uuid == "infinitecz_build_out");
    }
    {
        std::string failPayload;
        failPayload.push_back(static_cast<char>(0x93));
        appendMsgpackBin(failPayload, "ModEventS2C");
        failPayload.push_back(static_cast<char>(0x94));
        appendMsgpackBin(failPayload, "Minecraft");
        appendMsgpackBin(failPayload, "aiCommand");
        appendMsgpackBin(failPayload, "AvailableCheckFailed");
        failPayload.push_back(static_cast<char>(0x81));
        appendMsgpackBin(failPayload, "reason");
        appendMsgpackBin(failPayload, "no_permission");
        failPayload.push_back(static_cast<char>(0xc0));

        const std::optional<net::BuildingReply> reply = net::readBuildingReply(wrapBuildingRpc(failPayload));
        assert(reply.has_value());
        assert(reply->kind == net::BuildingReply::Kind::Unavailable);
        assert(reply->reason == "no_permission");
    }

    // Unrelated event returns nullopt
    {
        std::string other;
        other.push_back(static_cast<char>(0x93));
        appendMsgpackBin(other, "OtherEvent");
        const std::optional<net::BuildingReply> reply = net::readBuildingReply(wrapBuildingRpc(other));
        assert(!reply.has_value());
    }

    // Malformed: empty, bad trailer, duplicate uuid, deep nested skip DoS
    expectError([] { net::readBuildingReply(""); }, "building_rpc_wire");
    expectError([] { net::readBuildingReply(wrapBuildingRpc("\x93", 12345)); }, "building_rpc_wire");
    {
        std::string dup;
        dup.push_back(static_cast<char>(0x93));
        appendMsgpackBin(dup, "ModEventS2C");
        dup.push_back(static_cast<char>(0x94));
        appendMsgpackBin(dup, "Minecraft");
        appendMsgpackBin(dup, "aiCommand");
        appendMsgpackBin(dup, "ExecuteCommandOutputEvent");
        dup.push_back(static_cast<char>(0x82));
        appendMsgpackBin(dup, "uuid");
        appendMsgpackBin(dup, "a");
        appendMsgpackBin(dup, "uuid");
        appendMsgpackBin(dup, "b");
        dup.push_back(static_cast<char>(0xc0));
        expectError([&] { net::readBuildingReply(wrapBuildingRpc(dup)); }, "building_rpc_wire");
    }
    {
        std::string deep;
        deep.push_back(static_cast<char>(0x93));
        appendMsgpackBin(deep, "ModEventS2C");
        deep.push_back(static_cast<char>(0x94));
        appendMsgpackBin(deep, "Minecraft");
        appendMsgpackBin(deep, "aiCommand");
        appendMsgpackBin(deep, "ExecuteCommandOutputEvent");
        deep.push_back(static_cast<char>(0x82));
        appendMsgpackBin(deep, "uuid");
        appendMsgpackBin(deep, "u1");
        appendMsgpackBin(deep, "bomb");
        for (int i = 0; i < 16; ++i) deep.push_back(static_cast<char>(0x91));
        deep.push_back(static_cast<char>(0xc0));
        deep.push_back(static_cast<char>(0xc0));
        expectError([&] { net::readBuildingReply(wrapBuildingRpc(deep)); }, "building_rpc_wire");
    }
}

void testInventoryWireSecurity() {
    // 1. 32-bit LongArray multiply overflow rejected (0x40000000 * 8)
    {
        std::string extra = "\xff\xff\x01\x0a\x00\x00\x0c\x01\x00""a";
        appendU32Le(extra, 0x40000000U);
        IrItemRestrictions res{};
        IrError err{};
        const bool ok = ir_item_restrictions_parse(
            reinterpret_cast<const uint8_t*>(extra.data()), extra.size(), &res, &err);
        assert(!ok);
        assert(std::string_view(err.code) == "inventory_wire");
    }

    // 2. NBT recursion depth > 32 rejected
    {
        std::string deep = "\xff\xff\x01\x0a\x00\x00";
        for (int i = 0; i < 40; ++i) deep.append("\x0a\x00\x00", 3);
        IrItemRestrictions res{};
        IrError err{};
        const bool ok = ir_item_restrictions_parse(
            reinterpret_cast<const uint8_t*>(deep.data()), deep.size(), &res, &err);
        assert(!ok);
        assert(std::string_view(err.code) == "inventory_wire");
    }

    // 3. Valid canPlaceOn & canDestroy parsed cleanly
    {
        std::string valid;
        appendU16Le(valid, 0);
        appendU32Le(valid, 1);
        appendU16Le(valid, 5);
        valid.append("stone");
        appendU32Le(valid, 1);
        appendU16Le(valid, 4);
        valid.append("dirt");
        IrItemRestrictions res{};
        IrError err{};
        assert(ir_item_restrictions_parse(
            reinterpret_cast<const uint8_t*>(valid.data()), valid.size(), &res, &err));
        assert(res.can_place_on.items_len == 1);
        assert(res.can_destroy.items_len == 1);
        assert(std::string_view(reinterpret_cast<const char*>(res.can_place_on.items_ptr[0].ptr),
                                res.can_place_on.items_ptr[0].len) == "stone");
        assert(std::string_view(reinterpret_cast<const char*>(res.can_destroy.items_ptr[0].ptr),
                                res.can_destroy.items_ptr[0].len) == "dirt");
        ir_item_restrictions_free(&res);
    }

    // 4. ItemStackResponse rejected packet
    {
        const std::array<net::StackAddress, 2> addrs{{
            {net::StackContainer::Chest, 0},
            {net::StackContainer::Inventory, 1},
        }};
        // 1 response: status=1 (Rejected), requestId=zigzag(7)=14
        const std::string body = "\x01\x01\x0e";
        const std::optional<net::ItemStackResponse> parsed = net::readItemStackResponse(body, 7, addrs);
        assert(parsed.has_value());
        assert(parsed->status == net::ItemStackResponse::Status::Rejected);
    }
}

void testWebSocketFraming() {
    IrError err{};
    const std::string goodHdr =
        "HTTP/1.1 101 Switching Protocols\r\nUpgrade: WebSocket\r\nSec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=";
    const std::string accept = "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=";
    assert(ir_ws_validate_handshake(
        reinterpret_cast<const uint8_t*>(goodHdr.data()), goodHdr.size(),
        reinterpret_cast<const uint8_t*>(accept.data()), accept.size(), &err));
    assert(!ir_ws_validate_handshake(
        reinterpret_cast<const uint8_t*>(goodHdr.data()), goodHdr.size(),
        reinterpret_cast<const uint8_t*>("wrong"), 5, &err));
    assert(std::string_view(err.code) == "ws_handshake");

    // 64-bit length overflow rejected
    const uint8_t huge[10] = {0x81, 127, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    IrWsFrameView view{};
    assert(ir_ws_decode_frame(huge, sizeof(huge), 1024 * 1024, &view, &err) == IR_WS_ERROR);

    // Fragmented control frame & masked server frame rejected
    const uint8_t fragPing[2] = {0x09, 0x00};
    assert(ir_ws_decode_frame(fragPing, sizeof(fragPing), 1024, &view, &err) == IR_WS_ERROR);
    const uint8_t maskedServer[2] = {0x81, 0x80};
    assert(ir_ws_decode_frame(maskedServer, sizeof(maskedServer), 1024, &view, &err) == IR_WS_ERROR);

    // Encode masked client frame
    const uint8_t mask[4] = {0x12, 0x34, 0x56, 0x78};
    const uint8_t payload[5] = {'h', 'e', 'l', 'l', 'o'};
    IrBytes encoded{};
    assert(ir_ws_encode_frame(1, payload, sizeof(payload), mask, &encoded, &err));
    assert(encoded.len == 2 + 4 + 5);
    assert(encoded.ptr[0] == 0x81 && encoded.ptr[1] == 0x85);
    for (size_t i = 0; i < 5; ++i) assert((encoded.ptr[6 + i] ^ mask[i & 3]) == payload[i]);
    ir_bytes_free(encoded);
}

struct MemZip {
    const uint8_t* data;
    size_t size;
};

bool readMemZip(void* ctx, uint64_t offset, uint8_t* dst, size_t len) {
    const MemZip* z = static_cast<const MemZip*>(ctx);
    if (offset > z->size || len > z->size - offset) return false;
    if (len > 0) std::memcpy(dst, z->data + offset, len);
    return true;
}

std::string makeSingleEntryZip(std::string_view entryName, std::string_view body) {
    std::string zip;
    const uint32_t localOffset = 0;
    // Local file header
    appendU32Le(zip, 0x04034b50U);
    appendU16Le(zip, 20);
    appendU16Le(zip, 0);
    appendU16Le(zip, 0); // stored
    appendU16Le(zip, 0);
    appendU16Le(zip, 0);
    appendU32Le(zip, 0);
    appendU32Le(zip, static_cast<uint32_t>(body.size()));
    appendU32Le(zip, static_cast<uint32_t>(body.size()));
    appendU16Le(zip, static_cast<uint16_t>(entryName.size()));
    appendU16Le(zip, 0);
    zip.append(entryName);
    zip.append(body);

    const uint32_t cdOffset = static_cast<uint32_t>(zip.size());
    // Central directory header
    appendU32Le(zip, 0x02014b50U);
    appendU16Le(zip, 20);
    appendU16Le(zip, 20);
    appendU16Le(zip, 0);
    appendU16Le(zip, 0);
    appendU16Le(zip, 0);
    appendU16Le(zip, 0);
    appendU32Le(zip, 0);
    appendU32Le(zip, static_cast<uint32_t>(body.size()));
    appendU32Le(zip, static_cast<uint32_t>(body.size()));
    appendU16Le(zip, static_cast<uint16_t>(entryName.size()));
    appendU16Le(zip, 0);
    appendU16Le(zip, 0);
    appendU16Le(zip, 0);
    appendU16Le(zip, 0);
    appendU32Le(zip, 0);
    appendU32Le(zip, localOffset);
    zip.append(entryName);
    const uint32_t cdSize = static_cast<uint32_t>(zip.size()) - cdOffset;

    // EOCD
    appendU32Le(zip, 0x06054b50U);
    appendU16Le(zip, 0);
    appendU16Le(zip, 0);
    appendU16Le(zip, 1);
    appendU16Le(zip, 1);
    appendU32Le(zip, cdSize);
    appendU32Le(zip, cdOffset);
    appendU16Le(zip, 0);
    return zip;
}

void testZipSecurity() {
    // Reject path traversal, absolute path, Windows drive letter, NUL byte
    const std::vector<std::string> badNames = {
        "../evil.txt",
        "textures/../../evil.png",
        "/etc/passwd",
        "C:evil.txt",
        std::string("bad\0name.txt", 12),
    };
    for (const std::string& bad : badNames) {
        const std::string zip = makeSingleEntryZip(bad, "x");
        MemZip mem{reinterpret_cast<const uint8_t*>(zip.data()), zip.size()};
        IrZipDirectory dir{};
        IrError err{};
        assert(!ir_zip_parse_directory(zip.size(), &readMemZip, &mem, &dir, &err));
        assert(std::string_view(err.code) == "zip_path");
    }

    // Valid backslash path normalized to forward slashes + local header verified
    const std::string goodZip = makeSingleEntryZip("textures\\blocks\\stone.png", "PNGDATA");
    MemZip mem{reinterpret_cast<const uint8_t*>(goodZip.data()), goodZip.size()};
    IrZipDirectory dir{};
    IrError err{};
    assert(ir_zip_parse_directory(goodZip.size(), &readMemZip, &mem, &dir, &err));
    assert(dir.entries_len == 1);
    const IrZipEntry& entry = dir.entries_ptr[0];
    const std::string_view cleanName(reinterpret_cast<const char*>(entry.name.ptr), entry.name.len);
    assert(cleanName == "textures/blocks/stone.png");

    uint64_t dataOffset = 0;
    const std::string_view rawName = "textures\\blocks\\stone.png";
    assert(ir_zip_validate_local_header(
        reinterpret_cast<const uint8_t*>(goodZip.data()),
        reinterpret_cast<const uint8_t*>(rawName.data()), rawName.size(),
        entry.name.ptr, entry.name.len, entry.method, entry.offset, entry.compressed, goodZip.size(),
        &dataOffset, &err));
    assert(std::string_view(goodZip.data() + dataOffset, entry.compressed) == "PNGDATA");
    ir_zip_directory_free(&dir);
}

void testMidiSafety() {
    std::vector<uint8_t> smf = {'M', 'T', 'h', 'd'};
    appendU32Be(smf, 6);
    appendU16Be(smf, 0);
    appendU16Be(smf, 1);
    appendU16Be(smf, 480);
    const std::vector<uint8_t> track = {0x00, 0x90, 60, 100, 0x83, 0x60, 0x80, 60, 0, 0x00, 0xff, 0x2f, 0x00};
    smf.insert(smf.end(), {'M', 'T', 'r', 'k'});
    appendU32Be(smf, static_cast<uint32_t>(track.size()));
    smf.insert(smf.end(), track.begin(), track.end());

    const formats::Midi parsed = formats::readMidi(smf);
    assert(parsed.notes.size() == 1);
    assert(parsed.durationMicroseconds == 500000);

    // Format 2 rejected
    std::vector<uint8_t> fmt2 = smf;
    fmt2[9] = 2;
    expectError([&] { formats::readMidi(fmt2); }, "midi_file");

    // Truncated & empty rejected
    expectError([] { formats::readMidi({}); }, "midi_file");
    expectError([&] { formats::readMidi(std::span<const uint8_t>(smf.data(), 10)); }, "midi_file");
}

void testHttpWireSecurity() {
    IrError err{};
    // 1. Oversized HTTP header DoS (> 64 KiB without CRLFCRLF) rejected cleanly
    const std::string hugeHeader(70 * 1024, 'A');
    IrHttpHead head{};
    assert(ir_http_parse_head(reinterpret_cast<const uint8_t*>(hugeHeader.data()),
                              hugeHeader.size(), &head, &err) == IR_HTTP_ERROR);
    assert(std::string_view(err.code) == "http_format");

    // 2. Oversized chunk line (> 8 KiB) & invalid hex rejected
    const std::string hugeChunk(9000, 'f');
    uint64_t chunkSize = 0;
    size_t consumed = 0;
    assert(ir_http_parse_chunk_size(reinterpret_cast<const uint8_t*>(hugeChunk.data()),
                                    hugeChunk.size(), &chunkSize, &consumed, &err) == IR_HTTP_ERROR);
    const std::string badHex = "10000000000000000\r\n";
    assert(ir_http_parse_chunk_size(reinterpret_cast<const uint8_t*>(badHex.data()),
                                    badHex.size(), &chunkSize, &consumed, &err) == IR_HTTP_ERROR);

    // 3. Conflicting Content-Length rejected; identical values accepted
    uint64_t len = 0;
    const std::string conflict = "10, 20";
    assert(!ir_http_parse_content_length(reinterpret_cast<const uint8_t*>(conflict.data()), conflict.size(), &len, &err));
    const std::string matching = "42, 42";
    assert(ir_http_parse_content_length(reinterpret_cast<const uint8_t*>(matching.data()), matching.size(), &len, &err));
    assert(len == 42);

    // 4. URL CRLF injection & out-of-range port rejected
    IrHttpUrl url{};
    const std::string crlf = "https://example.org/\r\nX-Injected: 1";
    assert(!ir_http_parse_url(reinterpret_cast<const uint8_t*>(crlf.data()), crlf.size(), &url, &err));
    assert(std::string_view(err.code) == "invalid_url");
    const std::string badPort = "https://example.org:99999/";
    assert(!ir_http_parse_url(reinterpret_cast<const uint8_t*>(badPort.data()), badPort.size(), &url, &err));
    assert(std::string_view(err.code) == "invalid_url");
}

void testBedrockPacketsSecurity() {
    IrError err{};
    // 1. ItemComponentPacket recursive VarInt NBT depth > 64 rejected
    {
        std::string pkt;
        pkt.push_back(1); // 1 item
        pkt.push_back(15);
        pkt.append("minecraft:stone");
        appendU16Le(pkt, 1); // numeric id
        pkt.push_back(0); // components=0
        pkt.push_back(0); // version=0
        pkt.push_back(10); // root compound
        pkt.push_back(0); // empty name
        for (int i = 0; i < 70; ++i) {
            pkt.push_back(10); // nested compound
            pkt.push_back(0);
        }
        IrItemRegistry reg{};
        assert(!ir_bedrock_parse_item_registry(reinterpret_cast<const uint8_t*>(pkt.data()), pkt.size(), &reg, &err));
        assert(std::string_view(err.code) == "inventory_wire");
    }

    // 2. ClientboundMapItemDataPacket malformed texture bounds & trailing garbage rejected
    {
        const std::string badMap = "\x02\x06\x00\x00\x00\x00\x00\x00\x00\x00\x01\x01\x01\x01\x00\x03\x02";
        IrMapUpdate update{};
        assert(!ir_bedrock_parse_map_packet(reinterpret_cast<const uint8_t*>(badMap.data()), badMap.size(), &update, &err));
        assert(std::string_view(err.code) == "atlas_map_invalid");
    }
}

void testFormatsSecurity() {
    IrError err{};
    // 1. IBuild truncated / bad magic rejected without leak
    {
        const uint8_t bad[16] = {'N', 'O', 'P', 'E'};
        IrIBuild doc{};
        assert(!ir_ibuild_parse(bad, sizeof(bad), &doc, &err));
        assert(std::string_view(err.code) == "ibuild_file");
    }

    // 2. BDX nested LE-NBT depth > 64 rejected
    {
        std::string stream = "BDX\0author\0";
        stream.push_back(1);
        stream.append("minecraft:chest", 15);
        stream.push_back('\0');
        stream.push_back(1);
        stream.append("[]", 2);
        stream.push_back('\0');
        stream.push_back(41); // place with entity NBT
        stream.append("\x00\x00\x00\x01\x00\x01", 6);
        stream.append("\x0a\x00\x00", 3); // root compound
        for (int i = 0; i < 70; ++i) stream.append("\x0a\x00\x00", 3);
        IrBdxDoc doc{};
        assert(!ir_bdx_parse(reinterpret_cast<const uint8_t*>(stream.data()), stream.size(), nullptr, nullptr, &doc, &err));
        assert(std::string_view(err.code) == "bdx_file");
    }

    // 3. Litematic & Schematic deep Big-Endian NBT recursion (> 64) rejected
    {
        std::string deep;
        deep.append("\x0a\x00\x00", 3);
        for (int i = 0; i < 70; ++i) deep.append("\x0a\x00\x01""a", 4);
        IrLitematicDoc ldoc{};
        assert(!ir_litematic_parse(reinterpret_cast<const uint8_t*>(deep.data()), deep.size(), 1024, 65536, &ldoc, &err));
        assert(std::string_view(err.code) == "litematic_file");

        IrSchematicDoc sdoc{};
        assert(!ir_schematic_parse(reinterpret_cast<const uint8_t*>(deep.data()), deep.size(), 1024, 65536, &sdoc, &err));
        assert(std::string_view(err.code) == "schematic_file");
    }
}

}

int main() {
    testBuildingRpc();
    testInventoryWireSecurity();
    testWebSocketFraming();
    testZipSecurity();
    testMidiSafety();
    testHttpWireSecurity();
    testBedrockPacketsSecurity();
    testFormatsSecurity();
    std::cout << "PASS rust_core FFI security tests (12 modules: BuildingRpc, InventoryWire, WebSocket, ZipArchive, Midi, HttpWire, BedrockPackets, IBuild, Bdx, BigEndianNbt, Litematic, Schematic)\n";
    return 0;
}
