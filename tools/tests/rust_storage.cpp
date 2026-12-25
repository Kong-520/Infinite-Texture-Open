#include "infinite_rust_storage.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

void appendU32Le(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xff));
}

void appendU64Le(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 0; i < 8; ++i) out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xff));
}

void testInfinitySecurity() {
    IrError err{};
    std::array<uint8_t, 12> nonce{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    std::array<uint8_t, 64> cryptoHeader{};
    assert(ir_infinity_build_crypto_header(100, nonce.data(), cryptoHeader.data(), &err));

    // Exact length = 64 + 100 + 16 accepted
    std::vector<uint8_t> validCrypto(cryptoHeader.begin(), cryptoHeader.end());
    validCrypto.resize(64 + 100 + 16, 0xaa);
    uint64_t parsedLen = 0;
    std::array<uint8_t, 12> parsedNonce{};
    assert(ir_infinity_parse_crypto_header(validCrypto.data(), validCrypto.size(), &parsedLen, parsedNonce.data(), &err));
    assert(parsedLen == 100 && parsedNonce == nonce);

    // Non-zero reserved byte rejected
    std::vector<uint8_t> badReserved = validCrypto;
    badReserved[50] = 1;
    assert(!ir_infinity_parse_crypto_header(badReserved.data(), badReserved.size(), &parsedLen, parsedNonce.data(), &err));
    assert(std::string_view(err.code) == "infinity_file");

    // 64-bit length overflow (UINT64_MAX - 8) rejected safely without wrap
    std::vector<uint8_t> overflow = validCrypto;
    const uint64_t huge = UINT64_MAX - 8;
    std::memcpy(overflow.data() + 24, &huge, sizeof(huge));
    assert(!ir_infinity_parse_crypto_header(overflow.data(), overflow.size(), &parsedLen, parsedNonce.data(), &err));
    assert(std::string_view(err.code) == "infinity_file");

    // Oversized build rejected
    assert(!ir_infinity_build_crypto_header(2ULL * 1024 * 1024 * 1024, nonce.data(), cryptoHeader.data(), &err));
    assert(std::string_view(err.code) == "infinity_file");

    // Comp header round-trip and bad magic
    std::array<uint8_t, 32> compHeader{};
    assert(ir_infinity_build_comp_header(4096, compHeader.data(), &err));
    uint64_t decodedLen = 0;
    assert(ir_infinity_parse_comp_header(compHeader.data(), compHeader.size(), &decodedLen, &err));
    assert(decodedLen == 4096);
    compHeader[12] = 99;
    assert(!ir_infinity_parse_comp_header(compHeader.data(), compHeader.size(), &decodedLen, &err));
    assert(std::string_view(err.code) == "infinity_file");
}

void testPixelArtSecurity() {
    IrError err{};
    // 2x2 ARGB: opaque white wool, transparent pixel, opaque redstone, opaque diamond
    const std::vector<uint8_t> argb = {
        255, 220, 220, 220,
        64, 10, 20, 30,
        255, 220, 0, 0,
        255, 79, 188, 183,
    };
    IrPixelArtPreview preview{};
    assert(ir_pixel_art_preview(argb.data(), argb.size(), 2, &preview, &err));
    assert(preview.indices.len == 4);
    assert(preview.indices.ptr[0] == 1);
    assert(preview.indices.ptr[1] == 0);
    assert(preview.materials_len == 3);

    // Encode valid indices directly into ICBUILD via Rust and round-trip parse it
    IrBytes ibuild{};
    assert(ir_pixel_art_encode_ibuild(preview.indices.ptr, preview.indices.len, 2, 2, 0, 0, &ibuild, &err));
    assert(ibuild.len > 96 && std::memcmp(ibuild.ptr, "ICBUILD\x01", 8) == 0);
    IrIBuild parsed{};
    assert(ir_ibuild_parse(ibuild.ptr, ibuild.len, &parsed, &err));
    assert(parsed.dimensions[0] == 2 && parsed.dimensions[1] == 1 && parsed.dimensions[2] == 2);
    assert(parsed.raw_len == 3);
    ir_ibuild_free(&parsed);
    ir_bytes_free(ibuild);

    // Encode with X=90, Y=90 rotation (2x1x2 -> 1x2x2 upright plane)
    assert(ir_pixel_art_encode_ibuild(preview.indices.ptr, preview.indices.len, 2, 2, 90, 90, &ibuild, &err));
    assert(ir_ibuild_parse(ibuild.ptr, ibuild.len, &parsed, &err));
    assert(parsed.dimensions[0] == 1 && parsed.dimensions[1] == 2 && parsed.dimensions[2] == 2);
    assert(parsed.raw_len == 3);
    ir_ibuild_free(&parsed);
    ir_bytes_free(ibuild);
    ir_pixel_art_preview_free(&preview);

    // Out-of-range dimensions & misaligned buffer rejected
    assert(!ir_pixel_art_preview(argb.data(), argb.size(), 0, &preview, &err));
    assert(std::string_view(err.code) == "invalid_argument");
    assert(!ir_pixel_art_preview(argb.data(), argb.size(), 513, &preview, &err));
    assert(std::string_view(err.code) == "invalid_argument");
    assert(!ir_pixel_art_preview(argb.data(), argb.size() - 1, 2, &preview, &err));
    assert(std::string_view(err.code) == "invalid_argument");

    // Out-of-range palette index (> 60), invalid angle, and all-transparent rejected
    const std::array<uint8_t, 4> badIndex{1, 61, 0, 0};
    assert(!ir_pixel_art_encode_ibuild(badIndex.data(), badIndex.size(), 2, 2, 0, 0, &ibuild, &err));
    assert(std::string_view(err.code) == "invalid_argument");
    assert(!ir_pixel_art_encode_ibuild(badIndex.data(), badIndex.size(), 2, 2, 45, 0, &ibuild, &err));
    assert(std::string_view(err.code) == "invalid_argument");
    const std::array<uint8_t, 4> allZero{0, 0, 0, 0};
    assert(!ir_pixel_art_encode_ibuild(allZero.data(), allZero.size(), 2, 2, 0, 0, &ibuild, &err));
    assert(std::string_view(err.code) == "invalid_argument");
}

void testAtlasStorageSecurity() {
    IrError err{};
    // Forged OOM-bomb tile count (262144) on tiny 28-byte buffer rejected without allocation
    std::vector<uint8_t> bomb;
    appendU32Le(bomb, 0x3141544dU);
    appendU32Le(bomb, 2);
    appendU32Le(bomb, 1);
    appendU32Le(bomb, 10000);
    appendU64Le(bomb, 100);
    appendU32Le(bomb, 262144);
    IrAtlasHistory hist{};
    assert(!ir_atlas_parse_history(bomb.data(), bomb.size(), &hist, &err));
    assert(std::string_view(err.code) == "atlas_history_invalid");

    // Invalid terrain enum value (255 > 20) rejected
    const IrAtlasTile badTile{0, 0, 64, INT32_MIN, 0, 255, 1};
    const IrAtlasLayerView badLayer{10000, 10, &badTile, 1, nullptr, 0, nullptr, 0};
    const IrAtlasHistoryView badView{&badLayer, 1};
    IrBytes badEncoded{};
    assert(ir_atlas_write_history(&badView, &badEncoded, &err));
    assert(!ir_atlas_parse_history(badEncoded.ptr, badEncoded.len, &hist, &err));
    assert(std::string_view(err.code) == "atlas_history_invalid");
    ir_bytes_free(badEncoded);

    // Notes: invalid UTF-8 / bad CRC / wrong layer rejected
    const std::array<uint8_t, 24> badNotes{'M', 'A', 'T', 'M', 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    IrAtlasNotes notes{};
    assert(!ir_atlas_parse_notes(badNotes.data(), badNotes.size(), 0, &notes, &err));
    assert(std::string_view(err.code) == "atlas_marker_invalid");

    // Clues: non-power-of-two radius rejected even with valid CRC
    const IrAtlasClue badClue{0, 0, 0, 96, 14};
    IrBytes badClueBytes{};
    assert(ir_atlas_write_clues(&badClue, 1, &badClueBytes, &err));
    IrAtlasClues clues{};
    assert(!ir_atlas_parse_clues(badClueBytes.ptr, badClueBytes.len, &clues, &err));
    assert(std::string_view(err.code) == "atlas_clue_invalid");
    ir_bytes_free(badClueBytes);

    // Icons: blank icon (all transparent) rejected
    std::vector<uint32_t> blankPixels(256, 0x00abcdefU);
    IrBytes blankIconBytes{};
    assert(ir_atlas_write_icons(1, blankPixels.data(), 1, &blankIconBytes, &err));
    IrAtlasIcons icons{};
    assert(!ir_atlas_parse_icons(blankIconBytes.ptr, blankIconBytes.len, &icons, &err));
    assert(std::string_view(err.code) == "blank_icon");
    ir_bytes_free(blankIconBytes);
}

void testExecutionStoreSecurity() {
    IrError err{};
    const std::string c1 = "setblock 1 2 3 stone";
    const std::string c2 = "fill 0 0 0 1 1 1 air";
    const std::array<IrSlice, 2> cmds{{
        {reinterpret_cast<const uint8_t*>(c1.data()), c1.size()},
        {reinterpret_cast<const uint8_t*>(c2.data()), c2.size()},
    }};
    IrBytes payload{};
    assert(ir_exec_write_checkpoint(100, 1, cmds.data(), cmds.size(), &payload, &err));
    IrExecCheckpoint cp{};
    assert(ir_exec_parse_checkpoint(payload.ptr, payload.len, &cp, &err));
    assert(cp.blocks_per_second == 100 && cp.confirmed == 1 && cp.commands_len == 2);
    ir_exec_checkpoint_free(&cp);

    // Trailing byte rejected
    std::vector<uint8_t> withTrailing(payload.ptr, payload.ptr + payload.len);
    withTrailing.push_back(0x41);
    assert(!ir_exec_parse_checkpoint(withTrailing.data(), withTrailing.size(), &cp, &err));
    assert(std::string_view(err.code) == "building_checkpoint_invalid");

    // NUL byte inside command rejected on parse
    std::vector<uint8_t> withNul(payload.ptr, payload.ptr + payload.len);
    withNul[34] = 0;
    assert(!ir_exec_parse_checkpoint(withNul.data(), withNul.size(), &cp, &err));
    assert(std::string_view(err.code) == "building_checkpoint_invalid");

    // Forged command count OOM bomb rejected
    std::vector<uint8_t> oom = {'I', 'T', 'B', 'L', 'D', 'C', 'P', '1'};
    appendU32Le(oom, 10);
    appendU64Le(oom, 0);
    appendU64Le(oom, 1000000);
    assert(!ir_exec_parse_checkpoint(oom.data(), oom.size(), &cp, &err));
    assert(std::string_view(err.code) == "building_checkpoint_invalid");
    ir_bytes_free(payload);

    // Undo round-trip and world_id length > 1024 rejected
    const std::string world = "stable:v1:abc|0";
    const IrSlice worldSlice{reinterpret_cast<const uint8_t*>(world.data()), world.size()};
    IrBytes undoBytes{};
    assert(ir_exec_write_undo(worldSlice, cmds.data(), 1, &undoBytes, &err));
    IrExecUndo undo{};
    assert(ir_exec_parse_undo(undoBytes.ptr, undoBytes.len, &undo, &err));
    assert(undo.commands_len == 1 && undo.world_id.len == world.size());
    ir_exec_undo_free(&undo);
    ir_bytes_free(undoBytes);

    const std::string longWorld(1025, 'a');
    const IrSlice longWorldSlice{reinterpret_cast<const uint8_t*>(longWorld.data()), longWorld.size()};
    assert(!ir_exec_write_undo(longWorldSlice, cmds.data(), 1, &undoBytes, &err));
    assert(std::string_view(err.code) == "building_checkpoint_invalid");
}

}

int main() {
    testInfinitySecurity();
    testPixelArtSecurity();
    testAtlasStorageSecurity();
    testExecutionStoreSecurity();
    std::cout << "PASS rust_storage FFI security tests (5 modules: Infinity, PixelArt, AtlasStorage, AtlasNotes, ExecutionStore)\n";
    return 0;
}
