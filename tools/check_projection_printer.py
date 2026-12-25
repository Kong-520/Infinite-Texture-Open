"""Exercise ProjectionPrinter survival legality, support selection and chunked plant mesh."""
from host_env import BUILD, ROOT, run, wsl_path


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    cpp = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + cpp, "-I" + cpp + "/third_party/cjson",
                "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    run("gcc", "-c", cpp + "/third_party/cjson/cJSON.c", "-o", build + "/printer-cjson.o", *includes)
    sources = ["services/ProjectionPrinter.cpp", "building/Projection.cpp", "building/ProjectionShapes.cpp",
               "core/Json.cpp", "platform/crypto/Crypto.cpp"]
    executable = build + "/projection-printer-test"
    run("g++", "-std=c++20", "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-ffunction-sections", "-fdata-sections",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/projection_printer.cpp"),
        *(cpp + "/" + source for source in sources), build + "/printer-cjson.o",
        "-Wl,--gc-sections", "-l:libcrypto.so.3", "-o", executable)
    print(run(executable).strip(), flush=True)


if __name__ == "__main__":
    main()
