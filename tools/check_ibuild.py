"""Check plaintext ICBUILD v1 against pixel exports and the legacy wire layout."""
import argparse
import hashlib
from pathlib import Path
import struct
import subprocess
import zlib

from host_env import BUILD, ROOT, run, wsl_path


HEADER = struct.Struct("<8sII6iQI3Q3I8x")
TRAILER = struct.Struct("<8sQII")


def text(value):
    raw = value.encode("utf-8")
    return struct.pack("<I", len(raw)) + raw


def native(position, aux, legacy_id, identifier, state="", entity=""):
    return struct.pack("<3iHi", *position, aux, legacy_id) + text(identifier) + text(state) + text(entity)


def legacy_layout(raw=None, indices=(0, 1, 0, 1, 2, 0, 0, 0), extra=b""):
    name = "Workshop"
    palette = ("minecraft:air", "minecraft:stone", "minecraft:chain_command_block")
    if raw is None:
        raw = (native((1, 1, 1), 128, -1, "minecraft:oak_hanging_sign", '{"facing":2}', '{"text":"hello"}'),
               native((1, 0, 0), 4, 1, "minecraft:stone"))
    command = struct.pack("<3iHBBi", 0, 1, 0, 2, 13, 0, 42)
    command += b"".join(map(text, ("say stored", "last", "name", "filtered")))
    payload = (text(name) + b"".join(map(text, palette)) + b"".join(raw) + command +
               struct.pack("<8H", *indices) + extra)
    header = HEADER.pack(b"ICBUILD\x01", 1, 15, 2, 2, 2, -11, 23, -37, 8, len(palette),
                         8, len(raw), 1, len(name), HEADER.size, TRAILER.size)
    trailer = TRAILER.pack(b"ICBEND\x01\x00", len(payload), zlib.crc32(payload), 0)
    return header + payload + trailer


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--legacy-reader", type=Path)
    args = parser.parse_args()
    fixtures = BUILD / "ibuild-fixtures"
    fixtures.mkdir(parents=True, exist_ok=True)
    if args.legacy_reader:
        subprocess.run([str(args.legacy_reader.resolve()), str(fixtures)], check=True)
    from check_rust import ensure_rust_host_lib, rust_include_flag
    rust_lib = ensure_rust_host_lib()
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    executable = build + "/ibuild-test"
    run("g++", "-std=c++20", "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        "-I" + source, "-I" + source + "/third_party/cjson", rust_include_flag(), "-I" + build + "/zlib/usr/include",
        wsl_path(ROOT / "tools/tests/ibuild.cpp"), source + "/formats/IBuild.cpp",
        source + "/building/PixelArt.cpp", rust_lib, "-l:libz.so.1", "-pthread", "-ldl", "-lm", "-o", executable)
    if args.legacy_reader:
        for width in (3, 512):
            name = f"pixel-{width}"
            fixture = fixtures / (name + ".IBuild")
            run(executable, name, wsl_path(fixture))
            print(f"{name} old/new reader SHA-256 {hashlib.sha256(fixture.read_bytes()).hexdigest()}")
    else:
        run(executable, "pixel-3")
        run(executable, "pixel-512")
        print("Pixel Art 3 × 2 and 512 × 512 encoder-to-reader checks passed")
    wire = legacy_layout()
    fixture = fixtures / "legacy-layout.IBuild"
    fixture.write_bytes(wire)
    run(executable, "legacy-layout", wsl_path(fixture))
    checksum = bytearray(wire)
    checksum[-8] ^= 1
    volume = bytearray(wire)
    volume[40] = 7
    invalid = (
        wire[:-1], checksum, volume,
        legacy_layout(raw=(native((2, 0, 0), 0, 0, "minecraft:stone"),)),
        legacy_layout(raw=(native((1, 0, 0), 0, 0, "minecraft:stone"),) * 2),
        legacy_layout(indices=(0, 1, 0, 1, 2, 0, 0, 3)),
        legacy_layout(extra=b"\x00"),
    )
    fixture = fixtures / "invalid.IBuild"
    for broken in invalid:
        fixture.write_bytes(broken)
        run(executable, "invalid", wsl_path(fixture))
    print(f"ICBUILD payload and {len(invalid)} malformed cases passed")


if __name__ == "__main__":
    main()
