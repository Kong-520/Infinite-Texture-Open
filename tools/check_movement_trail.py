"""Check movement trail sampling, actor changes and rendering."""
from host_env import BUILD, ROOT, run, wsl_path


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson",
        "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/movement-trail-cjson.o", *includes)
    executable = build + "/movement-trail-test"
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/movement_trail.cpp"), source + "/game/MovementTrail.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp",
        build + "/movement-trail-cjson.o", "-l:libcrypto.so.3", "-o", executable)
    run(executable)
    print("Movement trail sampling, actor lifecycle and geometry passed, ASan and UBSan")


if __name__ == "__main__":
    main()
