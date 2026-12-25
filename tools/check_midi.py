"""Check MIDI event normalization and timing."""
from host_env import BUILD, ROOT, run, wsl_path
from check_rust import ensure_rust_host_lib, rust_include_flag


def main():
    rust_lib = ensure_rust_host_lib()
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    executable = build + "/midi-test"
    run("g++", "-std=c++20", "-g", "-O1", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-I" + source,
        "-I" + source + "/third_party/cjson", rust_include_flag(),
        wsl_path(ROOT / "tools/tests/midi.cpp"), source + "/formats/Midi.cpp",
        rust_lib, "-pthread", "-ldl", "-lm",
        "-o", executable)
    run(executable)
    print("MIDI timing, running status, sustain, pitch bend, percussion and malformed input checks passed, ASan and UBSan")


if __name__ == "__main__":
    main()
