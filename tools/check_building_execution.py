"""Exercise durable building execution checkpoints without legacy product sources."""
from host_env import BUILD, ROOT, run, wsl_path


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    from check_rust import ensure_rust_host_lib, rust_include_flag
    rust_lib = ensure_rust_host_lib()
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson", rust_include_flag(),
        "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    cjson = build + "/building-execution-cjson.o"
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", cjson, *includes)
    output = wsl_path(BUILD / "building-execution-store-fixture")
    run("g++", "-std=c++20", "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-pthread",
        "-fsanitize=address,undefined", *includes,
        wsl_path(ROOT / "tools/tests/building_execution_store.cpp"),
        source + "/services/BuildingExecutionStore.cpp", source + "/services/BuildingCommands.cpp",
        source + "/platform/crypto/Crypto.cpp", cjson, rust_lib, "-l:libcrypto.so.3", "-ldl", "-lm", "-o", output)
    print(run(output).strip() + ", ASan and UBSan")
    undo_output = wsl_path(BUILD / "construction-undo-fixture")
    run("g++", "-std=c++20", "-g", "-O1", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections", *includes,
        wsl_path(ROOT / "tools/tests/construction_undo.cpp"), source + "/building/ConstructionPlan.cpp",
        source + "/building/CommandFormatter.cpp", source + "/building/BlockMapper.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", cjson,
        "-l:libcrypto.so.3", "-o", undo_output)
    print(run(undo_output).strip() + ", ASan and UBSan")


if __name__ == "__main__":
    main()
