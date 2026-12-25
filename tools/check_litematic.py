"""Check Litematic geometry, palettes, and NBT against independently packed Java data."""

import gzip
import hashlib
import struct

from host_env import BUILD, ROOT, run, wsl_path
from check_schematic import compound, integer, records, string, tag


def vector(name, point):
    return compound(name, *(integer(axis, value) for axis, value in zip("xyz", point)))


def packed_states(indices, bits, padding=0):
    stream = sum(index << (offset * bits) for offset, index in enumerate(indices))
    stream |= padding << (len(indices) * bits)
    word_count = (len(indices) * bits + 63) // 64
    words = ((stream >> (word * 64)) & ((1 << 64) - 1) for word in range(word_count))
    return tag(12, "BlockStates", struct.pack(">i", word_count) + b"".join(
        struct.pack(">Q", word) for word in words))


def sample(padding=0, bad_id=False, bad_size=False, duplicate=False):
    palette = records("BlockStatePalette", string("Name", "minecraft:air"),
                      string("Name", "minecraft:stone"),
                      string("Name", "minecraft:oak_log") + compound("Properties", string("axis", "z")),
                      string("Name", "minecraft:glass"), string("Name", "minecraft:obsidian"))
    indices = [index % 5 for index in range(24)]
    if bad_id:
        indices[21] = 7
    first_states = packed_states(indices, 3, padding)
    position = vector("Position", (10, 4, -7))
    size = vector("Size", (0 if bad_size else -4, 2, 3))
    tile_entities = records("TileEntities", string("id", "minecraft:chest") + integer("x", 2))
    entities = records("Entities", string("id", "minecraft:pig"))
    first = compound("Overhang", first_states, tile_entities, palette, size, position, entities)
    canonical_first = compound("Overhang", position, size, palette, first_states, tile_entities, entities)
    cap_palette = records("BlockStatePalette", string("Name", "minecraft:air"), string("Name", "minecraft:glass"))
    cap = compound("Cap", vector("Position", (9, 6, -7)), vector("Size", (2, 1, 1)), cap_palette,
                   packed_states([1, 0], 2))
    version = integer("Version", 6)
    metadata = compound("Metadata", string("Name", "两区"), integer("RegionCount", 2))
    regions = compound("Regions", first, cap, cap) if duplicate else compound("Regions", first, cap)
    source = compound("Litematic", version, regions, metadata)
    canonical = compound("Litematic", version, metadata, compound("Regions", canonical_first, cap))
    return source, canonical


def main():
    fixtures = BUILD / "litematic-fixtures"
    fixtures.mkdir(parents=True, exist_ok=True)
    from check_rust import ensure_rust_host_lib, rust_include_flag
    rust_lib = ensure_rust_host_lib()
    cpp = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    executable = build + "/litematic-test"
    run("g++", "-std=c++20", "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        "-I" + cpp, "-I" + cpp + "/third_party/cjson", rust_include_flag(), "-I" + build + "/zlib/usr/include",
        wsl_path(ROOT / "tools/tests/litematic.cpp"), cpp + "/formats/Litematic.cpp",
        rust_lib, "-l:libz.so.1", "-pthread", "-ldl", "-lm", "-o", executable)
    source, canonical = sample()
    for filename, payload in (("raw", source), ("gzip", gzip.compress(source, mtime=0))):
        path = fixtures / (filename + ".litematic")
        output = fixtures / (filename + ".roundtrip.litematic")
        path.write_bytes(payload)
        run(executable, "roundtrip", wsl_path(path), wsl_path(output))
        expected = hashlib.sha256(canonical).hexdigest()
        actual = hashlib.sha256(gzip.decompress(output.read_bytes())).hexdigest()
        assert actual == expected
        print(f"{filename} canonical NBT SHA-256 {actual}")
    rejected = (source[:-1], source + b"tail", sample(padding=1)[0], sample(bad_id=True)[0],
                sample(bad_size=True)[0], sample(duplicate=True)[0])
    path = fixtures / "invalid.litematic"
    for payload in rejected:
        path.write_bytes(payload)
        run(executable, "reject", wsl_path(path))
    path.write_bytes(source)
    run(executable, "limited", wsl_path(path))
    print("2 semantic round trips and 7 rejection cases passed")


if __name__ == "__main__":
    main()
