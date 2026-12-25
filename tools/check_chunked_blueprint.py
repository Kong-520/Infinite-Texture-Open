"""Compile (in parallel) and run ChunkedBlueprint ASan/UBSan correctness suite + 100M-block benchmark."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
from host_env import BUILD, ROOT, run, wsl_path
from check_rust import ensure_rust_host_lib, rust_include_flag


SOURCES = [
    "core/Json.cpp",
    "platform/crypto/Crypto.cpp",
    "formats/StreamIo.cpp",
    "formats/StreamingSchematic.cpp",
    "formats/StreamingLitematic.cpp",
    "formats/StreamingBinary.cpp",
    "formats/StreamingWriters.cpp",
    "building/BlockMapper.cpp",
    "building/BlockMapperJava.cpp",
    "building/BlockMapperNative.cpp",
    "building/BlockTransform.cpp",
    "building/CommandFormatter.cpp",
    "building/ConstructionPlan.cpp",
    "building/Document.cpp",
    "building/ProjectionShapes.cpp",
    "building/Projection.cpp",
    "building/ChunkedBlueprint.cpp",
    "building/ChunkedBlueprintBuilder.cpp",
    "building/ChunkedProjection.cpp",
    "building/ChunkedProjectionMesh.cpp",
    "building/StreamingImport.cpp",
    "services/ProjectionPrinter.cpp",
    "formats/Bdx.cpp",
    "formats/Brotli.cpp",
    "formats/IBuild.cpp",
    "formats/Infinity.cpp",
    "formats/Litematic.cpp",
    "formats/RawNbt.cpp",
    "formats/Schematic.cpp",
]


def compile_parallel(tag, flags, includes, cpp_root, out_dir, sources):
    out_dir.mkdir(parents=True, exist_ok=True)
    jobs = []
    objs = []
    for rel in sources:
        src = cpp_root / rel
        obj = out_dir / (rel.replace("/", "_") + ".o")
        objs.append(wsl_path(obj))
        if not obj.exists() or obj.stat().st_mtime < src.stat().st_mtime:
            jobs.append((wsl_path(src), wsl_path(obj)))

    def compile_one(pair):
        src_p, obj_p = pair
        run("g++", "-std=c++20", *flags, "-Wall", "-Wextra", "-Werror", *includes, "-c", src_p, "-o", obj_p)

    workers = min(8, os.cpu_count() or 4)
    with ThreadPoolExecutor(max_workers=workers) as pool:
        list(pool.map(compile_one, jobs))
    return objs


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    rust_lib = ensure_rust_host_lib()
    cpp_root = ROOT / "app/src/main/cpp"
    cpp = wsl_path(cpp_root)
    build = wsl_path(BUILD)
    includes = [
        "-I" + cpp,
        "-I" + cpp + "/third_party/cjson",
        rust_include_flag(),
        "-I" + wsl_path(ROOT / "third_party/brotli/c/include"),
        "-I" + build + "/zlib/usr/include",
        "-I" + build + "/openssl/usr/include",
        "-I" + build + "/openssl/usr/include/x86_64-linux-gnu",
    ]
    cjson_obj = build + "/chunked-cjson.o"
    run("gcc", "-O2", "-c", cpp + "/third_party/cjson/cJSON.c", "-o", cjson_obj, *includes)

    test_src = wsl_path(ROOT / "tools/tests/chunked_blueprint.cpp")
    libs = [cjson_obj, rust_lib, "-l:libbrotlidec.so.1", "-l:libbrotlienc.so.1",
            "-l:libcrypto.so.3", "-l:libz.so.1", "-pthread", "-ldl", "-lm"]

    # 1. Parallel ASan + UBSan build
    asan_flags = ["-g", "-O1", "-fsanitize=address,undefined"]
    asan_objs = compile_parallel("asan", asan_flags, includes, cpp_root, BUILD / "chunked-objs-asan", SOURCES)
    asan_test_obj = build + "/chunked-objs-asan/test.o"
    run("g++", "-std=c++20", *asan_flags, "-Wall", "-Wextra", "-Werror", *includes, "-c", test_src, "-o", asan_test_obj)
    asan_bin = build + "/chunked-blueprint-asan"
    run("g++", *asan_flags, asan_test_obj, *asan_objs, *libs, "-o", asan_bin)

    assets = wsl_path(ROOT / "app/src/main/assets")
    real_files = []
    jianzhu = Path(r"D:\Downloads\jianzhu")
    if jianzhu.exists():
        for p in sorted(jianzhu.iterdir()):
            if p.is_file():
                real_files.append(wsl_path(p))

    out = run(asan_bin, "correctness", assets, "/tmp/infinite-chunked-asan", *real_files)
    print(out, flush=True)

    # 2. Parallel -O2 100,000,000-block benchmark on native Linux ext4 (/tmp)
    opt_flags = ["-O2"]
    opt_objs = compile_parallel("opt", opt_flags, includes, cpp_root, BUILD / "chunked-objs-opt", SOURCES)
    opt_test_obj = build + "/chunked-objs-opt/test.o"
    run("g++", "-std=c++20", *opt_flags, "-Wall", "-Wextra", "-Werror", *includes, "-c", test_src, "-o", opt_test_obj)
    bench_bin = build + "/chunked-blueprint-bench"
    run("g++", *opt_flags, opt_test_obj, *opt_objs, *libs, "-o", bench_bin)
    bench_out = run(bench_bin, "benchmark100m", assets, "/tmp/infinite-chunked-bench")
    print(bench_out, flush=True)


if __name__ == "__main__":
    main()
