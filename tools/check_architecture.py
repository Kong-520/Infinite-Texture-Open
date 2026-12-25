"""Check repository architecture gates and mechanical source constraints."""
import re
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
CPP = ROOT / "app/src/main/cpp"
RUST = ROOT / "app/src/main/rust"
KOTLIN = ROOT / "app/src/main/kotlin"
EDITIONS = ROOT / "editions"


def source_files(root, patterns):
    if not root.exists():
        return []
    return sorted(path for pattern in patterns for path in root.rglob(pattern)
        if "third_party" not in path.parts and "generated" not in path.parts and "target" not in path.parts)


def check_lines(paths, limit):
    failures = []
    for path in paths:
        count = len(path.read_text(encoding="utf-8").splitlines())
        if count > limit:
            failures.append(f"{path.relative_to(ROOT)}: {count} > {limit}")
    return failures


def forbidden_matches(paths, pattern):
    expression = re.compile(pattern)
    failures = []
    for path in paths:
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            if expression.search(line):
                failures.append(f"{path.relative_to(ROOT).as_posix()}:{number}: {line.strip()}")
    return failures


def main():
    failures = []
    doc_path = ROOT / "README.md"
    doc_lines = len(doc_path.read_text(encoding="utf-8").splitlines())
    if doc_lines > 300:
        failures.append(f"{doc_path.name}: {doc_lines} > 300")
    cpp = source_files(CPP, ("*.cpp", "*.h", "*.inc")) + source_files(EDITIONS, ("*.cpp", "*.h", "*.inc"))
    rust = source_files(RUST, ("*.rs", "*.h"))
    kt = source_files(KOTLIN, ("*.kt",)) + source_files(EDITIONS, ("*.kt",))
    failures += check_lines(cpp, 600)
    failures += check_lines(rust, 600)
    failures += check_lines(kt, 600)
    if (CPP / "third_party/nlohmann").exists():
        failures.append("Unused third_party/nlohmann directory still exists")
    java = source_files(ROOT / "app/src/main", ("*.java",))
    if java:
        failures.append("Java sources found: " + ", ".join(str(path.relative_to(ROOT)) for path in java))
    failures += forbidden_matches(cpp, r"nlohmann|rapidjson")
    failures += forbidden_matches(kt, r"\bcatch\s*\(\s*\w+\s*:\s*(?:Exception|Throwable)\b")
    preferences = forbidden_matches(kt, r"SharedPreferences|getSharedPreferences")
    failures += [row for row in preferences
        if not row.startswith("app/src/main/kotlin/com/vdl/kong520/settings/SettingsStore.kt:")]
    crypto = forbidden_matches(cpp,
        r"\bEVP_Digest\b|\bEVP_Cipher(?:Init|Update|Final)?\b|PKCS5_PBKDF2|\bHMAC\s*\(|\bSHA1\s*\(")
    failures += [row for row in crypto if "platform/crypto/" not in row]
    registry = (ROOT / "app/src/main/cpp/game/FeatureRegistry.cpp").read_text(encoding="utf-8")
    if "FeatureRegistry::all()" not in registry:
        failures.append("FeatureRegistry::all is missing")
    if failures:
        raise SystemExit("Architecture checks failed:\n" + "\n".join(failures))
    print(f"PASS architecture gates: {doc_path.name} {doc_lines}/300 lines, "
          f"{len(cpp)} C++, {len(rust)} Rust, and {len(kt)} Kotlin files <=600 lines, no Java, single JSON library, "
          "central SettingsStore and crypto primitives")


if __name__ == "__main__":
    main()
