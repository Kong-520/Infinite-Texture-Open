"""Check Container ESP double-chest merging, voxel clustering, and 3D/2.5D wireframe extraction."""
from host_env import BUILD, ROOT, run, wsl_path


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson",
        "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/container-esp-cjson.o", *includes)
    executable = build + "/container-esp-test"
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/container_esp.cpp"), source + "/services/ContainerEsp.cpp",
        source + "/render/GlowWireframe.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp",
        build + "/container-esp-cjson.o", "-l:libcrypto.so.3", "-o", executable)
    print(run(executable).strip() + ", ASan and UBSan")


if __name__ == "__main__":
    main()
