"""Check render scale/style storage, aliases, defaults and input rejection."""
from host_env import BUILD, ROOT, run, wsl_path


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson",
        "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/render-appearance-cjson.o", *includes)
    executable = build + "/render-appearance-test"
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/render_appearance.cpp"), source + "/services/RenderAppearance.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp",
        build + "/render-appearance-cjson.o", "-l:libcrypto.so.3", "-o", executable)
    run(executable)
    print("Render appearance defaults, flat settings, scale, style, aliases and rejection checks passed, ASan and UBSan")


if __name__ == "__main__":
    main()
