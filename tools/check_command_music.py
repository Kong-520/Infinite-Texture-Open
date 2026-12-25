"""Verify MIDI-to-command mapping and plan serialization."""
from host_env import BUILD, ROOT, run, wsl_path


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    from check_rust import ensure_rust_host_lib, rust_include_flag
    rust_lib = ensure_rust_host_lib()
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson", rust_include_flag(),
        "-I" + wsl_path(ROOT / "third_party/brotli/c/include"),
        "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    executable = build + "/command-music-test"
    run("g++", "-std=c++20", "-g", "-O1", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/command_music.cpp"),
        source + "/building/CommandMusic.cpp", source + "/formats/Bdx.cpp", source + "/formats/Brotli.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp",
        build + "/game-cjson.o", rust_lib, "-l:libbrotlidec.so.1", "-l:libbrotlienc.so.1", "-l:libcrypto.so.3",
        "-pthread", "-ldl", "-lm", "-o", executable)
    run(executable)
    print("Command music mapping, timing, folding, serialization and rejection checks passed, ASan and UBSan")


if __name__ == "__main__":
    main()
