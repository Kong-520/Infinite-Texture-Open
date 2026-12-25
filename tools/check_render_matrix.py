"""Check dropped-item and first-person matrix decorations are finite and neutral at rest."""
from host_env import BUILD, ROOT, run, wsl_path


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    source = wsl_path(ROOT / "app/src/main/cpp")
    build = wsl_path(BUILD)
    includes = ["-I" + source]
    executable = build + "/render-matrix-test"
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/render_matrix.cpp"), source + "/services/RenderMatrix.cpp",
        "-o", executable)
    run(executable)
    print("Dropped-item scale/rotation and first-person motion/attack matrix checks passed, ASan and UBSan")


if __name__ == "__main__":
    main()
