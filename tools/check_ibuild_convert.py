"""Exercise IBuild conversion to Schematic and Litematic."""
from host_env import BUILD, ROOT, run, wsl_path


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    from check_rust import ensure_rust_host_lib, rust_include_flag
    rust_lib = ensure_rust_host_lib()
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson", rust_include_flag(), "-I" + build + "/zlib/usr/include",
        "-I" + wsl_path(ROOT / "third_party/brotli/c/include"),
        "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/ibuild-convert-cjson.o", *includes)
    executable = build + "/ibuild-convert-test"
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/ibuild_convert.cpp"), source + "/formats/IBuildConvert.cpp",
        source + "/formats/RawNbt.cpp",
        source + "/formats/IBuild.cpp", source + "/formats/Schematic.cpp", source + "/formats/Litematic.cpp",
        source + "/formats/Bdx.cpp", source + "/formats/Brotli.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/ibuild-convert-cjson.o", rust_lib,
        "-l:libz.so.1", "-l:libbrotlidec.so.1", "-l:libbrotlienc.so.1", "-l:libcrypto.so.3", "-pthread", "-ldl", "-lm", "-o", executable)
    run(executable)
    print("IBuild to BDX/Schematic/Litematic conversion, raw NBT, command records, round trips and entity rejection checks passed, ASan and UBSan")


if __name__ == "__main__":
    main()
