"""Verify ITOPEN01 AES-128-CBC pack encryption tool and C++ stream decoder."""
import hashlib
import importlib.util
import json
import random
import shutil
import zipfile
from pathlib import Path

from host_env import BUILD, ROOT, run, wsl_path
from check_rust import ensure_rust_host_lib, rust_include_flag


def load_pack_tool():
    tool_path = ROOT / "editions/open/tools/encrypt_pack.py"
    spec = importlib.util.spec_from_file_location("open_encrypt_pack", tool_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def build_fixtures(directory: Path, tool):
    if directory.exists():
        shutil.rmtree(directory)
    directory.mkdir(parents=True)
    key = tool.parse_key(tool.DEFAULT_KEY_HEX)
    manifest = {"files": []}
    for size in [0, 1, 15, 16, 17, 65535, 65536, 65537, 3 * 65536 + 11]:
        plain = random.Random(size).randbytes(size)
        sealed = tool.encrypt_bytes(plain, key)
        assert tool.decrypt_bytes(sealed, key) == plain
        filename = f"case-{size}.bin"
        (directory / filename).write_bytes(sealed)
        manifest["files"].append(dict(name=filename, sha256=hashlib.sha256(plain).hexdigest()))

    sample = (directory / "case-65537.bin").read_bytes()
    tampered_padding = bytearray(sample)
    tampered_padding[-1] ^= 0x55
    (directory / "tampered-padding.bin").write_bytes(tampered_padding)
    (directory / "truncated.bin").write_bytes(sample[:-1])
    (directory / "trailing.bin").write_bytes(sample + b"\x00")
    (directory / "bad-header.bin").write_bytes(b"NOTOPEN1" + b"\x00" * 32)
    (directory / "truncated-header.bin").write_bytes(b"ITOPEN01" + b"\x00" * 10)
    (directory / "empty-body.bin").write_bytes(b"ITOPEN01" + b"\x00" * 16)

    pack_dir = directory / "sample_pack"
    (pack_dir / "textures/blocks").mkdir(parents=True)
    (pack_dir / "manifest.json").write_text('{"format_version":2}', encoding="utf-8")
    (pack_dir / "textures/blocks/stone.png").write_bytes(b"\x89PNG\r\n\x1a\n" + random.Random(9).randbytes(4096))
    packed_zip = directory / "encrypted_pack.zip"
    encrypted_count = tool.encrypt_pack(pack_dir, packed_zip, key)
    assert encrypted_count == 1
    with zipfile.ZipFile(packed_zip, "r") as zf:
        assert zf.read("manifest.json") == b'{"format_version":2}'
        enc_tex = zf.read("textures/blocks/stone.png")
        assert enc_tex.startswith(tool.MAGIC)
        assert tool.decrypt_bytes(enc_tex, key) == (pack_dir / "textures/blocks/stone.png").read_bytes()

    archive_bytes = packed_zip.read_bytes()
    (directory / "pack-encrypted.bin").write_bytes(tool.encrypt_bytes(archive_bytes, key))
    manifest["archiveSha256"] = hashlib.sha256(archive_bytes).hexdigest()
    (directory / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    tool = load_pack_tool()
    target = BUILD / "open_edition"
    build_fixtures(target, tool)
    rust_lib = ensure_rust_host_lib()
    source = wsl_path(ROOT / "app/src/main/cpp")
    open_cpp = wsl_path(ROOT / "editions/open/cpp")
    build = wsl_path(BUILD)
    includes = [
        "-I" + source, "-I" + open_cpp, "-I" + source + "/third_party/cjson", rust_include_flag(),
    ]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/open-cjson.o", *includes)
    implementations = [
        source + "/core/Json.cpp",
        source + "/platform/crypto/Crypto.cpp",
        open_cpp + "/platform/auth/Session.cpp",
        open_cpp + "/platform/resource/OpenPackCipher.cpp",
        source + "/platform/resource/Archive.cpp",
    ]
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-g", "-O1", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/open_cipher.cpp"), *implementations,
        build + "/open-cjson.o", rust_lib, "-l:libssl.so.3", "-l:libcrypto.so.3", "-l:libz.so.1", "-pthread", "-ldl", "-lm",
        "-o", build + "/open-cipher-test")
    print(run(build + "/open-cipher-test", wsl_path(target)).strip() + ", ASan and UBSan")


if __name__ == "__main__":
    main()
