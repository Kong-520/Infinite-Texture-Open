"""Exercise subtle effect schema, ambient behavior and impact sparks."""
from host_env import BUILD, ROOT, run, wsl_path


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson",
        "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu",
        "-I" + wsl_path(ROOT / "tools/tests/stubs")]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/subtle-effects-cjson.o", *includes)
    executable = build + "/subtle-effects-test"
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-ffunction-sections", "-fdata-sections",
        *includes, wsl_path(ROOT / "tools/tests/subtle_effects.cpp"), source + "/game/SubtleEffects.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp",
        build + "/subtle-effects-cjson.o", "-Wl,--gc-sections", "-l:libcrypto.so.3", "-o", executable)
    run(executable)
    print("Subtle effects state, schema, impact sparks, sprint dust, gliding airflow and heat particle checks passed, ASan and UBSan")


if __name__ == "__main__":
    main()
