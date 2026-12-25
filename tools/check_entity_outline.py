"""Check 3D model entity outline state and bone mesh geometry extraction."""
from host_env import BUILD, ROOT, run, wsl_path


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson",
        "-I" + wsl_path(ROOT / "tools/tests/stubs"),
        "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/entity-outline-cjson.o", *includes)
    executable = build + "/entity-outline-test"
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
        "-ffunction-sections", "-fdata-sections", *includes,
        wsl_path(ROOT / "tools/tests/entity_outline.cpp"),
        source + "/game/EntityOutline.cpp",
        source + "/game/ActorModelCapture.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp",
        build + "/entity-outline-cjson.o", "-Wl,--gc-sections", "-l:libcrypto.so.3", "-o", executable)
    print(run(executable).strip() or "3D EntityOutline & ActorModelCapture checks passed, ASan and UBSan")


if __name__ == "__main__":
    main()
