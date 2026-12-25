"""Exercise journal persistence using independent little-endian legacy fixtures."""
from host_env import BUILD, ROOT, run, wsl_path
from pathlib import Path
from tempfile import TemporaryDirectory
import gzip
import struct
import zlib


def header(version, count=1):
    return struct.pack("<III", 0x3141544D, version, count)


def history(version):
    layer = struct.pack("<iQI", 10000, 108, 1)
    cell = struct.pack("<iiiiIBQ", -1, 2, 80, -2147483648, 9, 1, 102)
    walk = struct.pack("<Iiii", 1, -3, 8, 81)
    detail = struct.pack("<Iii", 1, -1, 2) + struct.pack("<iB", 80, 1) * 4
    return header(version) + layer + cell + walk + (detail if version == 2 else b"")


def notes():
    name = "林间小屋".encode("utf-8")
    icon = b"home"
    data = struct.pack("<4sIQI", b"MATM", 1, 17, 1)
    data += b"11223344-0000-4111-8aaa-aabbccddeeff"
    data += struct.pack("<QiiiiHB", 16, -3, 81, 8, 10000, len(name), len(icon)) + name + icon
    return data + struct.pack("<I", zlib.crc32(data))


def icons(colors):
    payload = struct.pack("<4sIQI", b"MATI", 1, len(colors), len(colors))
    for color in colors:
        payload += struct.pack("<256I", color, *([0] * 255))
    return payload + struct.pack("<I", zlib.crc32(payload))


def clues():
    data = struct.pack("<4sII", b"MACL", 1, 2)
    data += struct.pack("<iiiii", -3, 8, 0, 128, 14)
    data += struct.pack("<iiiii", 23, -28, 1, 512, 24)
    return data + struct.pack("<I", zlib.crc32(data))


def fixtures(path):
    for version in (1, 2):
        (path / f"v{version}.gz").write_bytes(gzip.compress(history(version)))
    bad = [b"", header(3), header(2, 261), history(1)[:-1], history(2) + b"x",
           header(2, 2) + history(2)[12:] * 2,
           header(1) + struct.pack("<iQI", 10000, 0, 262145)]
    for index, data in enumerate(bad):
        (path / f"bad{index}.gz").write_bytes(gzip.compress(data))
    (path / "bad7.gz").write_bytes(gzip.compress(history(1))[:-3])
    (path / "bad8.gz").write_bytes(history(1))
    (path / "notes.mat").write_bytes(notes())
    (path / "clues.mat").write_bytes(clues())
    (path / "bad-clues.mat").write_bytes(clues()[:-4] + bytes(4))
    (path / "marker_icons.mat").write_bytes(icons([0xFF884422]))
    (path / "wrong-crc.mat").write_bytes(notes()[:-4] + bytes(4))
    (path / "short.mat").write_bytes(notes()[:12])


def main():
    BUILD.mkdir(exist_ok=True, parents=True)
    from check_rust import ensure_rust_host_lib, rust_include_flag
    rust_lib = ensure_rust_host_lib()
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson", rust_include_flag(), "-I" + build + "/zlib/usr/include",
                "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/atlas-json.o", *includes)
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O1", "-g",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/atlas.cpp"), source + "/services/AtlasStorage.cpp",
        source + "/services/AtlasNotes.cpp", source + "/services/AtlasClues.cpp",
        source + "/services/AtlasScenery.cpp", source + "/services/Atlas.cpp", source + "/core/Json.cpp",
        source + "/platform/crypto/Crypto.cpp", build + "/atlas-json.o", rust_lib,
        "-l:libcrypto.so.3", "-l:libz.so.1", "-pthread", "-ldl", "-lm", "-o", build + "/atlas-test")
    with TemporaryDirectory(dir=BUILD) as directory:
        root = Path(directory)
        fixtures(root)
        print(run(build + "/atlas-test", wsl_path(root)).strip() + ", ASan and UBSan")
        assert gzip.decompress((root / "standard.gz").read_bytes()) == history(2)
        assert (root / "standard.mat").read_bytes() == notes()
        assert (root / "marker_icons.mat").read_bytes() == icons([0xFF884422, 0xFF000000])
        assert (root / "standard-clues.mat").read_bytes() == clues()
        print("PASS independent terrain v2, MATM, MATI and MACL byte comparisons")


if __name__ == "__main__":
    main()
