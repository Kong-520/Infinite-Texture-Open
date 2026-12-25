"""Check render-thread camera capture and cross-thread HUD snapshots."""
from host_env import BUILD, ROOT, run, wsl_path


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson",
        "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu",
        "-I" + wsl_path(ROOT / "tools/tests/stubs")]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/camera-snapshot-cjson.o", *includes)
    executable = build + "/camera-snapshot-test"
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/camera_snapshot.cpp"), source + "/game/CameraSnapshot.cpp",
        source + "/game/HookManager.cpp", source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp",
        build + "/camera-snapshot-cjson.o", "-l:libcrypto.so.3", "-o", executable)
    print(run(executable).strip() + ", ASan and UBSan")


if __name__ == "__main__":
    main()
