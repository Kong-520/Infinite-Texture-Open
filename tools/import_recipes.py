"""Extract the legacy offline recipe data without writing into the reference tree."""
import base64
import gzip
import json
import re
import os
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SOURCE = Path(os.environ.get("LEGACY_UI_DIR", "legacy/app/src/main/java/com/vdl/kong520/ui"))


def main():
    source = (SOURCE / "CraftingRecipeCatalogData.kt").read_text(encoding="utf-8")
    encoded = "".join(re.findall(r'"([A-Za-z0-9+/=]+)"', source.split("arrayOf(", 1)[1]))
    data = gzip.decompress(base64.b64decode(encoded))
    assert len(data) == int(re.search(r"DECODED_BYTES = (\d+)", source)[1])
    document = json.loads(data)
    assert len(document["recipes"]) == document["recipeCount"] == 1511
    assert len({row["id"] for row in document["recipes"]}) == 1511
    assert document["sourceRecipeCount"] == 1511 + sum(document["exclusions"].values())
    (ROOT / "app/src/main/assets/data/recipes.json").write_bytes(data)
    print(f"Extracted {len(document['recipes'])} recipes, {len(data)} bytes")


if __name__ == "__main__":
    main()
