"""Build the host x86_64-unknown-linux-gnu Rust staticlib and run standalone FFI security tests."""
import os
import shutil
import subprocess
from pathlib import Path

from host_env import BUILD, ROOT, run, wsl_path

RUST_DIR = ROOT / "app/src/main/rust/infinite_rust"
RUST_INCLUDE = RUST_DIR / "include"
RUST_HOST_TARGET = BUILD / "rust-host"
RUST_HOST_LIB = RUST_HOST_TARGET / "x86_64-unknown-linux-gnu/release/libinfinite_rust.a"


def find_cargo() -> str:
    cargo = shutil.which("cargo")
    if cargo:
        return cargo
    candidate = Path.home() / ".cargo/bin/cargo.exe"
    if candidate.is_file():
        return str(candidate)
    raise RuntimeError("cargo executable not found in PATH or ~/.cargo/bin")


def ensure_rust_host_lib() -> str:
    cargo = find_cargo()
    env = os.environ.copy()
    cargo_bin = str(Path(cargo).parent)
    env["PATH"] = cargo_bin + os.pathsep + env.get("PATH", "")
    env["CARGO_TARGET_DIR"] = str(RUST_HOST_TARGET)
    env["RUSTFLAGS"] = "-C relocation-model=pic"
    RUST_HOST_TARGET.mkdir(parents=True, exist_ok=True)
    completed = subprocess.run(
        [
            cargo,
            "build",
            "--manifest-path",
            str(RUST_DIR / "Cargo.toml"),
            "--release",
            "--target",
            "x86_64-unknown-linux-gnu",
        ],
        env=env,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if completed.returncode != 0:
        raise RuntimeError(completed.stderr or completed.stdout)
    return wsl_path(RUST_HOST_LIB)


def rust_include_flag() -> str:
    return "-I" + wsl_path(RUST_INCLUDE)


def main():
    rust_lib = ensure_rust_host_lib()
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    executable = build + "/rust-core-test"
    run("g++", "-std=c++20", "-g", "-O1", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined",
        "-I" + source, "-I" + source + "/third_party/cjson", rust_include_flag(),
        wsl_path(ROOT / "tools/tests/rust_core.cpp"),
        source + "/platform/net/BuildingRpc.cpp",
        source + "/platform/net/ItemStackResponse.cpp",
        source + "/formats/Midi.cpp",
        rust_lib, "-pthread", "-ldl", "-lm",
        "-o", executable)
    output = run(executable)
    print(output.strip() if output else "PASS rust_core FFI security tests, ASan and UBSan")
    storage_exe = build + "/rust-storage-test"
    run("g++", "-std=c++20", "-g", "-O1", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined",
        "-I" + source, "-I" + source + "/third_party/cjson", rust_include_flag(),
        wsl_path(ROOT / "tools/tests/rust_storage.cpp"),
        rust_lib, "-pthread", "-ldl", "-lm",
        "-o", storage_exe)
    storage_out = run(storage_exe)
    print(storage_out.strip() if storage_out else "PASS rust_storage FFI security tests, ASan and UBSan")


if __name__ == "__main__":
    main()
