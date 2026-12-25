"""BDX opcode fixtures, independent Brotli decoding and canonical round trips."""
import hashlib
import json
import struct
import brotli
from host_env import BUILD, ROOT, run, wsl_path


def text(value):
    return value.encode() + b"\0"


def word(value):
    return struct.pack(">H", value)


def dword(value):
    return struct.pack(">i", value)


def command(redstone=b"\0", mode=2):
    return (dword(mode) + text("say kept") + text("name") + text("last") + dword(42) +
            bytes((1, 1, 0)) + redstone)


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    from check_rust import ensure_rust_host_lib, rust_include_flag
    rust_lib = ensure_rust_host_lib()
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson", rust_include_flag(),
                "-I" + wsl_path(ROOT / "third_party/brotli/c/include"),
                "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/bdx-cjson.o", *includes)
    executable = build + "/bdx-test"
    run("g++", "-std=c++20", "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        *includes, wsl_path(ROOT / "tools/tests/bdx.cpp"), source + "/formats/Bdx.cpp", source + "/formats/Brotli.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/bdx-cjson.o", rust_lib,
        "-l:libbrotlidec.so.1", "-l:libbrotlienc.so.1", "-l:libcrypto.so.3", "-pthread", "-ldl", "-lm", "-o", executable)
    directory = BUILD / "bdx-fixtures"
    directory.mkdir(exist_ok=True)

    def check(name, commands, invalid=False, raw=None):
        path = directory / (name + ".bdx")
        wire = b"BD@" + brotli.compress(b"BDX\0" + text("fixture") + commands)
        if raw is not None:
            wire = raw
        path.write_bytes(wire)
        output = directory / (name + "-out.bdx")
        result = run(executable, "invalid" if invalid else "valid", wsl_path(path), wsl_path(output))
        if invalid:
            return None
        encoded = output.read_bytes()
        stream = brotli.decompress(encoded[3:])
        assert encoded[:3] == b"BD@" and stream.startswith(b"BDX\0fixture\0") and stream[-1] == 88
        print(name + " canonical SHA-256 " + hashlib.sha256(stream).hexdigest(), flush=True)
        return json.loads(result)

    palette = b"\1" + text("stone") + b"\1" + text("seaLantern")
    place = b"\7" + word(0) + word(128)
    first = check("placement", palette + place + b"\x0e\x0d" + word(1) + text('["facing_direction"=2]') + b"X")
    assert first["blocks"][0]["aux"] == 128 and first["blocks"][1]["id"] == "minecraft:sea_lantern"
    steps = [(2, word(4)), (3, b""), (4, word(5)), (6, word(6)), (8, b""), (12, dword(8)),
             (14, b""), (15, b""), (16, b""), (17, b""), (18, b""), (19, b""),
             (20, struct.pack(">h", -3)), (21, dword(100)), (22, struct.pack(">h", -3)),
             (23, dword(100)), (24, struct.pack(">h", -3)), (25, dword(100)),
             (28, b"\xff"), (29, b"\xff"), (30, b"\xff")]
    position = [0, 0, 0]
    commands = palette
    for op, payload in steps:
        commands += bytes((op,)) + payload + place
        if op in (2, 3, 4, 6, 8, 12):
            axis = {2: 0, 3: 0, 4: 1, 6: 2, 8: 2, 12: 2}[op]
            delta = 1 if not payload else int.from_bytes(payload, "big")
            value = position[axis] + delta
            position = [0, 0, 0]
            position[axis] = value
        else:
            axis = (op - 14) // 2 if op <= 19 else (op - 20) // 2 if op <= 25 else op - 28
            delta = (1 if op % 2 == 0 else -1) if op <= 19 else int.from_bytes(payload, "big", signed=True)
            position[axis] += delta
    moved = check("coordinates", commands + b"X")
    assert position in [block["position"] for block in moved["blocks"]]
    for name, flag in (("standard", b"\0"), ("omitted", b""), ("placeholder", b"\x0e")):
        cmd = b"\1" + text("chain_command_block") + b"\x1b" + word(0) + word(5) + command(flag)
        value = check(name, cmd + b"\x0e" + place + b"X")
        assert value["blocks"][0]["command"] == "say kept" and not value["blocks"][0]["redstone"]
        assert value["blocks"][1]["position"] == [1, 0, 0]
    overwritten = check("overwrite", palette + place + b"\x1a" + command() + place + b"X")
    assert "command" not in overwritten["blocks"][0]
    compact = b"\1" + text("minecraft:diamond") + bytes((3,)) + word(2) + bytes((5,))
    chest = check("container", b"\1" + text("chest") + b"\x28" + word(0) + word(3) + compact + b"X")
    assert chest["blocks"][0]["items"] == 1
    nbt = bytes((10, 0, 0, 8, 4, 0)) + b"Text" + bytes((5, 0)) + b"hello" + bytes((0,))
    entity = check("entity", palette + b"\1" + text("[]") + b"\x29" + word(0) + word(2) + word(2) + nbt + b"X")
    assert entity["blocks"][0]["nbt"] == len(nbt)
    for op, payload in ((32, word(1)), (33, struct.pack(">I", 70000)), (34, word(1) + command()),
                        (35, struct.pack(">I", 70000) + command()), (37, word(1) + compact),
                        (38, struct.pack(">I", 70000) + compact)):
        runtime = check("runtime-" + str(op), b"\x1f\x75" + bytes((op,)) + payload + b"X")
        assert runtime["blocks"][0]["id"] == "minecraft:stone"
    malformed = (b"X", palette + b"\7\0", palette + b"\7" + word(8) + word(0) + b"X",
                 palette + b"\x0aX", b"\x1a" + command() + b"X",
                 palette + b"\x15" + dword(2147483647) + b"\x0e" + place + b"X")
    for index, stream in enumerate(malformed):
        check("invalid-" + str(index), stream, invalid=True)
    check("bad-header", b"", invalid=True, raw=b"bad!")
    check("truncated-brotli", b"", invalid=True, raw=b"BD@\xff")
    print("BDX opcode, legacy dialect, overwrite, container, NBT and 8 rejection fixtures passed, ASan and UBSan", flush=True)


if __name__ == "__main__":
    main()
