"""Exercise command music scheduling independently of the game runtime."""
from host_env import BUILD, ROOT, run, wsl_path


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson"]
    executable = build + "/music-playback-test"
    run("g++", "-std=c++20", "-g", "-O1", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/music_playback.cpp"),
        source + "/services/MusicPlayback.cpp", "-o", executable)
    run(executable)
    print("Command music timing, batching, retry, cancellation, scope fencing and reset checks passed, ASan and UBSan")


if __name__ == "__main__":
    main()
