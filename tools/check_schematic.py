"""Check schematic semantics and canonical NBT against independently encoded fixtures."""
import gzip
import hashlib
import struct

from host_env import BUILD, ROOT, run, wsl_path


def text(value):
    raw = value.encode("utf-8")
    return struct.pack(">H", len(raw)) + raw


def tag(kind, name, payload):
    return bytes([kind]) + text(name) + payload


def short(name, value):
    return tag(2, name, struct.pack(">h", value))


def integer(name, value):
    return tag(3, name, struct.pack(">i", value))


def byte_array(name, payload):
    return tag(7, name, struct.pack(">i", len(payload)) + payload)


def string(name, value):
    return tag(8, name, text(value))


def records(name, *fields):
    return tag(9, name, b"\x0a" + struct.pack(">i", len(fields)) +
               b"".join(record + b"\x00" for record in fields))


def compound(name, *children):
    return tag(10, name, b"".join(children) + b"\x00")


def size(width, height, length):
    return (short("Width", width), short("Height", height), short("Length", length))


def root(*fields):
    return compound("Schematic", *fields)


def mcedit(marker):
    dimensions = size(3, 1, 1)
    offset = (integer("WEOffsetX", -3), integer("WEOffsetY", 12), integer("WEOffsetZ", 5))
    extras = (compound("SchematicaMapping", short("example:block", 281)),) if marker else ()
    materials = string("Materials", "Alpha")
    upper_ids = bytes.fromhex("12 30" if marker else "21 03")
    blocks = (byte_array("Blocks", bytes.fromhex("19 54 0a")),
              byte_array("Data", bytes.fromhex("0f 05 c9")),
              byte_array("AddBlocks", upper_ids))
    packed = root(*blocks, *offset, materials, *extras, *dimensions)
    return packed, root(*dimensions, *extras, *offset, materials, *blocks)


def sponge():
    dimensions = size(2, 2, 2)
    offset = tag(11, "Offset", struct.pack(">4i", 3, -20, 2, 11))
    entries = (
        integer("minecraft:air", 0), integer("minecraft:oak_planks", 127),
        integer("minecraft:oak_log[axis=z]", 128), integer("minecraft:glass", 16383),
        integer("minecraft:obsidian", 16384), integer("minecraft:stone", 65535),
    )
    block_data = byte_array("BlockData", bytes.fromhex("00 7f 8001 ff7f 808001 ffff03 8001 00"))
    version = integer("Version", 2)
    data_version = integer("DataVersion", 3953)
    palette_max = integer("PaletteMax", 65536)
    raw = (integer("x", 1) + integer("y", 0) + integer("z", 0) +
           string("Identifier", "minecraft:oak_planks") + short("Aux", 3))
    extras = (
        records("BlockEntities", string("Id", "minecraft:sign") + string("Text1", "测试")),
        records("Entities"),
        compound("Metadata", string("Name", "Portable")),
        compound("Infinitecz", integer("FormatVersion", 1), records("RawBlocks", raw)),
    )
    packed = root(block_data, *extras, data_version, *dimensions, offset, version,
                  palette_max, compound("Palette", *reversed(entries)))
    canonical = root(*dimensions, *extras, offset, version, data_version, compound("Palette", *entries),
                     palette_max, block_data)
    return packed, canonical


def sponge_v3(wrapped):
    dimensions = size(2, 1, 2)
    offset = tag(11, "Offset", struct.pack(">4i", 3, -4, 9, -7))
    offset_x = integer("WEOffsetX", 17)
    version = integer("Version", 3)
    data_version = integer("DataVersion", 3953)
    palette = compound("Palette", integer("minecraft:air", 0), integer("minecraft:barrel[facing=east]", 255))
    block_data = byte_array("Data", bytes.fromhex("00 ff01 00 ff01"))
    block_entities = records("BlockEntities", string("Id", "minecraft:barrel") +
                             compound("Data", string("CustomName", "Stored")))
    vendor = compound("Metadata", string("Name", "Blocks"))
    metadata = compound("Metadata", string("Name", "Schematic"))
    biomes = compound("Biomes", compound("Palette", integer("minecraft:plains", 0)),
                      byte_array("Data", b"\x00" * 4))
    entities = records("Entities", string("Id", "minecraft:item_frame"))
    fields = (*dimensions, metadata, biomes, entities, offset, offset_x, version, data_version)
    original = root(compound("Blocks", block_entities, block_data, vendor, palette), *fields)
    canonical = root(*fields, compound("Blocks", palette, block_entities, vendor, block_data))
    if not wrapped:
        return original, canonical
    outside = compound("Metadata", string("Name", "Outer"))
    return compound("", original, outside), compound("", outside, canonical)


def hybrid():
    dimensions = size(3, 1, 1)
    offset = (integer("WEOffsetX", -3), integer("WEOffsetY", 12), integer("WEOffsetZ", 5))
    secondary_offset = tag(11, "Offset", struct.pack(">4i", 3, 77, 88, 99))
    palette = compound("Palette", integer("minecraft:air", 0), integer("minecraft:glass", 128),
                       integer("minecraft:barrel[facing=east]", 255))
    palette_max = integer("PaletteMax", 256)
    blocks = byte_array("Blocks", bytes.fromhex("ff 80 00"))
    data = byte_array("Data", bytes.fromhex("ff 40 01"))
    materials = string("Materials", "Alpha")
    extra = records("TileEntities", string("id", "minecraft:barrel"))
    source = root(palette, blocks, data, materials, *dimensions, extra, palette_max, *offset, secondary_offset)
    canonical = root(*dimensions, extra, *offset, palette, palette_max, blocks, data, secondary_offset, materials)
    return source, canonical


def main():
    fixtures = BUILD / "schematic-fixtures"
    fixtures.mkdir(parents=True, exist_ok=True)
    from check_rust import ensure_rust_host_lib, rust_include_flag
    rust_lib = ensure_rust_host_lib()
    cpp = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    executable = build + "/schematic-test"
    run("g++", "-std=c++20", "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        "-I" + cpp, "-I" + cpp + "/third_party/cjson", rust_include_flag(), "-I" + build + "/zlib/usr/include",
        wsl_path(ROOT / "tools/tests/schematic.cpp"), cpp + "/formats/Schematic.cpp",
        rust_lib, "-l:libz.so.1", "-pthread", "-ldl", "-lm", "-o", executable)
    samples = (("worldedit", "legacy", mcedit(False), False),
               ("schematica", "legacy", mcedit(True), True),
               ("sponge-v2", "sponge", sponge(), True),
               ("sponge-v3-flat", "flat", sponge_v3(False), True),
               ("sponge-v3-wrapped", "wrapped", sponge_v3(True), True),
               ("hybrid", "hybrid", hybrid(), False))
    for name, variant, (source, canonical), compressed in samples:
        source_file = fixtures / (name + ".schematic")
        target = fixtures / (name + ".roundtrip.schematic")
        source_file.write_bytes(gzip.compress(source, mtime=0) if compressed else source)
        run(executable, variant, wsl_path(source_file), wsl_path(target))
        expected_hash = hashlib.sha256(canonical).hexdigest()
        actual_hash = hashlib.sha256(gzip.decompress(target.read_bytes())).hexdigest()
        assert actual_hash == expected_hash
        print(f"{name} canonical NBT SHA-256 {actual_hash}")
    usable = sponge()[0]
    malformed = (
        gzip.compress(usable, mtime=0)[:-1],
        gzip.compress(usable, mtime=0) + b"tail",
        usable + b"tail",
        root(*size(1, 1, 1), short("Width", 1), byte_array("Blocks", b"\x01")),
        root(*size(1, 1, 1), byte_array("Blocks", b"\x01"), byte_array("AddBlocks", b"")),
        root(*size(1, 1, 1), integer("Version", 2), integer("DataVersion", 3953),
             compound("Palette", integer("minecraft:air", 0)), byte_array("BlockData", b"\x01")),
        root(*size(1, 1, 1), integer("Version", 3), compound("Blocks")),
        root(*size(1, 1, 1), integer("PaletteMax", 2), byte_array("Blocks", b"\x01"),
             byte_array("Data", b"\x00"), compound("Palette", integer("minecraft:air", 0))),
        root(*size(1, 1, 1), integer("Version", 3), compound("Blocks",
             compound("Palette", integer("minecraft:air", 0)), byte_array("Data", b"\x00"),
             records("BlockEntities"), records("BlockEntities"))),
        compound("", root(*size(1, 1, 1), integer("Version", 2), compound("Blocks",
             compound("Palette", integer("minecraft:air", 0)), byte_array("Data", b"\x00")))),
    )
    bad = fixtures / "invalid.schematic"
    for payload in malformed:
        bad.write_bytes(payload)
        run(executable, "reject", wsl_path(bad))
    bad.write_bytes(usable)
    run(executable, "limited", wsl_path(bad))
    print(f"{len(samples)} semantic round trips and {len(malformed) + 1} rejection cases passed")


if __name__ == "__main__":
    main()
