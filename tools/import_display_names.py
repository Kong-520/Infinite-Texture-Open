"""Extract legacy language data into the module asset, without changing the reference tree."""
import base64
import gzip
import json
import re
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LEGACY = Path(os.environ.get("LEGACY_REPO_DIR", "legacy"))
UI = LEGACY / "app/src/main/java/com/vdl/kong520/ui"


def expression(source, name):
    start = re.search(r"\bval " + name + r" = \w+\(", source).end()
    depth = 1
    for position in range(start, len(source)):
        if source[position] == "(":
            depth += 1
        elif source[position] == ")":
            depth -= 1
            if depth == 0:
                return source[start:position]
    raise ValueError(name)


def strings(source):
    return [json.loads(value) for value in re.findall(r'"(?:[^"\\]|\\.)*"', source)]


def main():
    display = (UI / "MinecraftBedrockDisplayNames.kt").read_text(encoding="utf-8")
    translations = (UI / "MinecraftZhCnTranslations.kt").read_text(encoding="utf-8")
    result = {}
    for source, names in (
        (display, ("blockNameAliases", "legacySlabFamilyAliases", "itemLanguageAliases")),
        (translations, ("canonicalExactAliases", "coralColorNames", "entityNames")),
    ):
        for name in names:
            values = strings(re.sub(r"//[^\n]*", "", expression(source, name)))
            result[name] = dict(zip(values[::2], values[1::2], strict=True))
    for name in ("legacySlabLanguageKeys", "legacyStateLanguageKeys"):
        result[name] = {key: strings(values) for key, values in
            re.findall(r'"([^"]+)" to listOf\((.*?)\)', expression(display, name), re.S)}
    for name in ("legacySkullItemKeys", "bedColorLanguageKeys", "legacyBoatWoodLanguageKeys",
        "legacyDyeLanguageKeys", "legacyBannerLanguageKeys"):
        result[name] = strings(expression(display, name))
    result["nonInventoryNeteaseNames"] = strings(expression(translations, "nonInventoryNeteaseNames"))
    result["potionEffectsByAux"] = dict(re.findall(r'(\d+) to "([^"]+)"',
        expression(translations, "potionEffectsByAux")))
    decoded = gzip.decompress(base64.b64decode("".join(strings(expression(translations, "encodedEntries")))))
    result["entries"] = {}
    for line in decoded.decode("utf-8").splitlines():
        key, _, value = line.partition("\t")
        if len(key) > 2 and value:
            result["entries"][key] = value.partition("\t")[0].rstrip()
    destination = ROOT / "app/src/main/assets/data/item-names.json"
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Extracted {len(result['entries'])} names and {len(result) - 1} rule tables")


if __name__ == "__main__":
    main()
