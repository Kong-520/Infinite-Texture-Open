"""Exercise production script services and their runtime contracts."""
import argparse
from host_env import BUILD, ROOT, run, wsl_path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime-only", action="store_true", help="Reuse the QuickJS objects from a prior full check")
    args = parser.parse_args()
    BUILD.mkdir(parents=True, exist_ok=True)
    from check_rust import ensure_rust_host_lib, rust_include_flag
    rust_lib = ensure_rust_host_lib()
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson", rust_include_flag(),
        "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu",
        "-I" + build + "/zlib/usr/include", "-I" + source + "/third_party"]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/script-cjson.o", *includes)
    if not args.runtime_only:
        run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
            "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
            wsl_path(ROOT / "tools/tests/script_queries.cpp"), source + "/services/ScriptQueries.cpp",
            source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", build + "/script-cjson.o",
            "-l:libcrypto.so.3", "-o", build + "/script-query-test")
        print(run(build + "/script-query-test").strip())
    quickjs = source + "/third_party/quickjs/"
    objects = []
    for name in ("quickjs", "cutils", "dtoa", "libregexp", "libunicode"):
        target = build + "/script-" + name + ".o"
        if args.runtime_only:
            if not (BUILD / ("script-" + name + ".o")).is_file():
                parser.error("Missing QuickJS objects, run the full check first")
        else:
            run("gcc", "-std=gnu11", "-g", "-O1", "-D_GNU_SOURCE", '-DCONFIG_VERSION="2026-06-04"',
                "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-c", quickjs + name + ".c", "-o", target)
        objects.append(target)
    implementations = ["core/Json.cpp", "services/ScriptQueries.cpp", "services/InventorySnapshot.cpp", "services/ChunkGrid.cpp",
        "services/Crafting.cpp", "services/CraftingPlan.cpp", "services/DisplayNames.cpp", "services/BlockQueries.cpp", "platform/crypto/Crypto.cpp",
        "services/StructureSearch.cpp", "platform/net/Connection.cpp", "platform/net/HttpClient.cpp", "script/Engine.cpp", "script/Storage.cpp",
        "script/Files.cpp", "script/Api.cpp", "script/Value.cpp", "script/Scripts.cpp", "script/Screen.cpp"]
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-g", "-O1", "-pthread", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/scripts.cpp"), *[source + "/" + name for name in implementations],
        *objects, build + "/script-cjson.o", rust_lib, "-l:libssl.so.3", "-l:libcrypto.so.3", "-l:libz.so.1",
        "-lm", "-ldl", "-o", build + "/scripts-test")
    print(run(build + "/scripts-test", wsl_path(ROOT / "app/src/main/assets/data/recipes.json"),
        wsl_path(ROOT / "app/src/main/assets/data/item-names.json")).strip() + ", ASan and UBSan")


if __name__ == "__main__":
    main()
