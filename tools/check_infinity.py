"""Independent legacy Infinity envelopes and native round trips."""
import struct
from pathlib import Path
import brotli
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from host_env import BUILD, ROOT, run, wsl_path
from check_ibuild import legacy_layout


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    from check_rust import ensure_rust_host_lib, rust_include_flag
    rust_lib = ensure_rust_host_lib()
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson", rust_include_flag(),
                "-I" + wsl_path(ROOT / "third_party/brotli/c/include"), "-I" + build + "/zlib/usr/include",
                "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/infinity-cjson.o", *includes)
    executable = build + "/infinity-test"
    run("g++", "-std=c++20", "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        *includes, wsl_path(ROOT / "tools/tests/infinity.cpp"), source + "/formats/Infinity.cpp",
        source + "/formats/IBuild.cpp", source + "/formats/Brotli.cpp", source + "/core/Json.cpp",
        source + "/platform/crypto/Crypto.cpp", build + "/infinity-cjson.o", rust_lib,
        "-l:libbrotlidec.so.1", "-l:libbrotlienc.so.1", "-l:libcrypto.so.3", "-l:libz.so.1", "-pthread", "-ldl", "-lm", "-o", executable)
    mask = bytes.fromhex("d4f96709f97ef4680e5759f6b43f542d1e28af8dd4dee47e8595841071f7e1e2")
    masked = bytes.fromhex("87753adeeeeb6171ac94c20d5aabae8d72406320d3693fcad72208a9f98662b9")
    cipher = AESGCM(bytes(a ^ b for a, b in zip(mask, masked)))
    plain = legacy_layout()
    compressed = struct.pack("<8sIIIIQ", b"INFCOMP\0", 1, 32, 1, 0, len(plain)) + brotli.compress(plain, quality=5, lgwin=22)

    def seal(payload):
        nonce = bytes(range(12))
        header = struct.pack("<8sIIIIQ12s20x", b"INFCRYPT", 1, 64, 1, 0, len(payload), nonce)
        return header + cipher.encrypt(nonce, payload, header)

    directory = BUILD / "infinity-fixtures"
    directory.mkdir(exist_ok=True)
    source_file = directory / "source.infinity"
    output = directory / "output.infinity"

    def check(wire, valid):
        source_file.write_bytes(wire)
        run(executable, "valid" if valid else "invalid", wsl_path(source_file), wsl_path(output))
        if not valid:
            return
        encoded = output.read_bytes()
        assert encoded[:8] == b"INFCRYPT" and len(encoded) >= 80
        payload = cipher.decrypt(encoded[32:44], encoded[64:], encoded[:64])
        magic, version, header_size, algorithm, flags, length = struct.unpack("<8sIIIIQ", payload[:32])
        assert (magic, version, header_size, algorithm, flags) == (b"INFCOMP\0", 1, 32, 1, 0)
        decoded = brotli.decompress(payload[32:])
        assert len(decoded) == length and decoded == plain == Path(str(output) + ".plain").read_bytes()

    for wire in (plain, compressed, seal(plain), seal(compressed)):
        check(wire, True)
    damaged = bytearray(seal(compressed))
    damaged[-1] ^= 1
    bad_header = bytearray(seal(compressed))
    bad_header[44] = 1
    bad_version = bytearray(compressed)
    bad_version[8] = 2
    bad_length = bytearray(compressed)
    bad_length[24] ^= 1
    for wire in (damaged, bad_header, bad_version, bad_length, compressed[:-1], compressed + b"x", seal(compressed)[:-1]):
        check(wire, False)
    print("Infinity 4 legacy layouts, native/Python AES-GCM and Brotli round trips, 7 malformed cases passed, ASan and UBSan")


if __name__ == "__main__":
    main()
