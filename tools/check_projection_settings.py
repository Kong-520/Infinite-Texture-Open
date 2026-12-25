"""Exercise projection setting schema and construction rate bounds."""
from host_env import BUILD, ROOT, run, wsl_path


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson",
        "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/projection-settings-cjson.o", *includes)
    executable = build + "/projection-settings-test"
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-ffunction-sections", "-fdata-sections",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/projection_settings.cpp"), source + "/building/Projection.cpp",
        source + "/building/ProjectionShapes.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/projection-settings-cjson.o",
        "-Wl,--gc-sections", "-l:libcrypto.so.3", "-o", executable)
    run(executable)
    print("Projection settings rate schema, patch, serialization and bounds checks passed, ASan and UBSan")


if __name__ == "__main__":
    main()
