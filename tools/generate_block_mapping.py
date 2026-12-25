"""Extract immutable block names and mapping constants from the read-only baseline."""
import json
import re
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LEGACY = Path(os.environ.get("LEGACY_BUILD_IMPORT_DIR", "legacy/app/src/main/cpp/build_import"))


def table(source, name):
    return source.split(name + "[] = {", 1)[1].split("};", 1)[0]


def main():
    source = (LEGACY / "BlockMapper.cpp").read_text(encoding="utf-8")
    names = re.findall(r'"([a-z0-9_]+)"', table((LEGACY / "TargetBlockRegistry.h").read_text(), "kNames"))
    legacy = {}
    for key, name in re.findall(r'\{(\d+), "minecraft:([a-z0-9_]+)"\}', table(source, "kLegacyEntries")):
        legacy.setdefault(key, name)
    flat = {key: [name, int(aux)] for key, name, aux in
            re.findall(r'\{"([a-z0-9_]+)", "([a-z0-9_]+)", (\d+)\}', table(source, "kFlatBlocks"))}
    slabs = {key: [name, double, int(aux), int(top)] for key, name, double, aux, top in
             re.findall(r'\{"([a-z0-9_]+)", "([a-z0-9_]+)", "([a-z0-9_]+)", (\d+), (\d+)\}',
                        table(source.split("bool mapStoneSlab(", 1)[1], "kSlabs"))}
    assert (len(names), len(legacy), len(flat), len(slabs)) == (983, 251, 36, 53)
    stateful_source = source.split("bool isBedrockFallbackStateful(", 1)[1].split("\n}", 1)[0]
    stateful_names = set(re.findall(r'leaf == "([a-z0-9_]+)"', stateful_source))
    stateful_suffixes = re.findall(r'endsWith\(leaf, "([a-z0-9_]+)"\)', stateful_source)
    stateful = sorted(name for name in names if name in stateful_names or
                      any(name.endswith(suffix) for suffix in stateful_suffixes) or "rail" in name)
    data = {"names": sorted(set(names) | set(legacy.values())), "legacy": legacy, "flat": flat, "slabs": slabs,
            "stateful": stateful}
    output = ROOT / "app/src/main/assets/data/block-mapping.json"
    output.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Generated {len(data['names'])} target names, {len(legacy)} legacy IDs, {len(flat)} aliases, {len(slabs)} slabs")


if __name__ == "__main__":
    main()
