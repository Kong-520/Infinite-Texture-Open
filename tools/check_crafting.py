"""Compare native recipe queries and planning with the read-only original planner."""
import json
import os
import random

from host_env import BUILD, ROOT, run, wsl_path
from check_web import JDK, jar, run as java_run
from import_recipes import SOURCE


def identity(item):
    return {"id": item["id"], "aux": item["aux"]}


def key(item):
    return item["id"] + "@" + str(item["aux"])


def summary(recipe):
    return {name: recipe[name] for name in ("id", "type", "station")} | {
        "output": identity(recipe["output"]), "outputCount": recipe["output"]["count"]}


def detail(recipe):
    return summary(recipe) | {"ingredients": recipe["ingredients"]}


def reference(directory, catalog, plans):
    recipe_file = directory / "catalog.tsv"
    recipe_file.write_text("\n".join("\t".join([r["id"], r["type"], r["station"], r["output"]["id"],
        str(r["output"]["aux"]), str(r["output"]["count"]), *[str(i["count"]) + ";" +
            ",".join(key(choice) for choice in i["choices"]) for i in r["ingredients"]]])
        for r in catalog["recipes"]), encoding="utf-8")
    plan_file = directory / "plans.tsv"
    plan_file.write_text("\n".join("\t".join([p["id"], str(p["aux"]), str(p["quantity"]),
        ";".join(key(i) + "=" + str(i["count"]) for i in p["stock"]),
        ";".join(k + "=" + v for k, v in p["selections"].items())]) for p in plans), encoding="utf-8")
    compiler = [jar("org.jetbrains.kotlin", name, "2.2.20") for name in
        ("kotlin-compiler-embeddable", "kotlin-stdlib", "kotlin-script-runtime", "kotlin-daemon-embeddable")]
    compiler += [jar("org.jetbrains.kotlin", "kotlin-reflect", "1.6.10"),
        jar("org.jetbrains.kotlinx", "kotlinx-coroutines-core-jvm", "1.8.0"), jar("org.jetbrains", "annotations", "13.0")]
    stdlib = jar("org.jetbrains.kotlin", "kotlin-stdlib", "2.2.20")
    classes = directory / "classes"
    java_run(JDK / "java.exe", "-cp", os.pathsep.join(map(str, compiler)),
        "org.jetbrains.kotlin.cli.jvm.K2JVMCompiler", "-no-stdlib", "-no-reflect", "-classpath", stdlib,
        "-d", classes, SOURCE / "CraftingPlanner.kt", ROOT / "tools/tests/crafting_reference.kt")
    output = java_run(JDK / "java.exe", "-cp", os.pathsep.join(map(str, (classes, stdlib))),
        "com.vdl.kong520.ui.Crafting_referenceKt", recipe_file, plan_file)
    return [json.loads(line) for line in output.splitlines()]


def main():
    directory = BUILD / "crafting"
    directory.mkdir(parents=True, exist_ok=True)
    catalog = json.loads((ROOT / "app/src/main/assets/data/recipes.json").read_text(encoding="utf-8"))
    recipes = catalog["recipes"]
    queries = []

    def query(args, expected):
        queries.append({"args": args, "valid": True, "expected": expected})

    stations = {}
    for recipe in recipes:
        stations.setdefault(recipe["station"], []).append(recipe)
    query(["requestRecipeCatalog"], {"sourceVersion": catalog["sourceVersion"], "recipeCount": len(recipes),
        "sourceRecipeCount": catalog["sourceRecipeCount"], "excludedRecipeCount": sum(catalog["exclusions"].values()),
        "stations": {station: len(rows) for station, rows in stations.items()}})
    for recipe in recipes:
        query(["requestRecipeById", recipe["id"]], detail(recipe))
    query(["requestRecipeById", "missing"], None)
    for station, rows in stations.items():
        ordered = sorted(rows, key=lambda r: r["id"])
        for offset in (0, 1, 31, len(rows), 4096):
            query(["requestStationRecipes", station, offset, 32],
                {"ready": True, "total": len(rows), "recipes": [summary(r) for r in ordered[offset:offset + 32]]})
    query(["requestStationRecipes", "missing", 0, 32], {"ready": False, "error": "unknown_station"})
    outputs = {key(r["output"]): identity(r["output"]) for r in recipes}
    for target in outputs.values():
        rows = [detail(r) for r in recipes if identity(r["output"]) == target]
        for row in rows:
            del row["output"]
        query(["requestItemRecipes", target["id"], target["aux"]],
            {"sourceVersion": catalog["sourceVersion"], "output": target, "recipes": rows})
    aliases = [{"id": row["id"], "aux": row["aux"] if row["aux"] >= 0 else 37,
        "expected": identity(row["output"]) if row["aux"] >= 0 else {"id": row["output"]["id"], "aux": 37}}
        for row in catalog["aliases"]]
    aliases += [{"id": "\u3000STONE\u00a0", "aux": 4, "expected": {"id": "minecraft:polished_diorite", "aux": 0}}]
    for target in list(outputs.values())[::7]:
        rows = []
        for recipe in recipes:
            if any(c["id"] == target["id"] and c["aux"] in (-1, target["aux"])
                    for ingredient in recipe["ingredients"] for c in ingredient["choices"]):
                row = summary(recipe)
                del row["type"]
                rows.append(row)
        for offset in (0, 1, 10000):
            query(["requestRecipeUses", target["id"], target["aux"], offset, 64],
                {"total": len(rows), "recipes": rows[offset:offset + 64]})
    bad = [["requestRecipeCatalog", 1], ["requestRecipeById", ""], ["requestRecipeById", "a" * 193],
        ["requestStationRecipes", "furnace", -1, 32], ["requestStationRecipes", "furnace", 4097, 32],
        ["requestStationRecipes", "furnace", 0, 33], ["requestItemRecipes", "Stone", 0],
        ["requestItemRecipes", "stone", -1], ["requestItemRecipes", "stone", 65536],
        ["requestItemRecipes", "stone", 0.5], ["requestCraftingPlan", "stone", 0, 0, ""],
        ["requestCraftingPlan", "stone", 0, 1000001, ""], ["requestCraftingPlan", "stone", 0, 1, "x" * 32769],
        ["requestRecipeUses", "stone", 0, -1, 32], ["requestRecipeUses", "stone", 0, 0, 65],
        ["requestCatalogSearch", "a" * 101, 0, 1], ["requestCatalogSearch", "", 0, 0]]
    queries += [{"args": args, "valid": False} for args in bad]
    query(["requestCraftingPlan", "stone", 0, 1, "{}"], {"ready": False, "error": "invalid_snapshot"})
    query(["requestCraftingPlan", "stone", 0, 1, "bad"], {"ready": False, "error": "invalid_snapshot"})
    for identifier in ("bad:id:id", "x" * 181):
        snapshot = {"ready": True, "selectedSlot": 0,
            "items": [{"slot": 0, "id": identifier, "aux": 0, "count": 1}]}
        query(["requestCraftingPlan", "stone", 0, 1, json.dumps(snapshot)],
            {"ready": False, "error": "invalid_item"})
    plans = []

    def plan(target, quantity, stock=None, selections=None):
        plans.append(target | {"quantity": quantity, "stock": stock or [], "selections": selections or {}})

    randomizer = random.Random(20261212)
    for recipe in recipes:
        target = identity(recipe["output"])
        plan(target, 1)
        plan(target, 65, [target | {"count": 3}])
        stock = []
        for ingredient in recipe["ingredients"]:
            item = identity(randomizer.choice(ingredient["choices"]))
            if item["aux"] == -1:
                item["aux"] = randomizer.choice([0, 1, 10, 2])
            if not any(identity(entry) == item for entry in stock):
                stock.append(item | {"count": ingredient["count"]})
        plan(target, 7, stock)
    for target in ("minecraft:unknown", "minecraft:diamond", "minecraft:oak_planks"):
        plan({"id": target, "aux": 0}, 1)
    for recipe in recipes[::37]:
        plan(identity(recipe["output"]), 1000000)
        plan(identity(recipe["output"]), 9, selections={"recipe:" + key(recipe["output"]): "missing"})
        plan(identity(recipe["output"]), 9, selections={"recipe:" + key(recipe["output"]): recipe["id"]})
    fixture = {"catalog": catalog, "names": json.loads((ROOT / "app/src/main/assets/data/item-names.json").read_text(encoding="utf-8")),
        "queries": queries, "aliases": aliases, "plans": plans}
    path = directory / "fixture.json"
    path.write_text(json.dumps(fixture, ensure_ascii=False), encoding="utf-8")
    source, build = wsl_path(ROOT / "app/src/main/cpp"), wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party", "-I" + source + "/third_party/cjson",
        "-I" + build + "/openssl/usr/include", "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", build + "/crafting-cjson.o", *includes)
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1", "-pthread",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/crafting.cpp"), source + "/services/Crafting.cpp", source + "/services/CraftingPlan.cpp", source + "/services/DisplayNames.cpp",
        source + "/services/ChestMemory.cpp", source + "/services/ChestLocations.cpp",
        source + "/services/InventorySnapshot.cpp", source + "/core/Json.cpp",
        source + "/platform/crypto/Crypto.cpp", build + "/crafting-cjson.o", "-l:libcrypto.so.3", "-o", build + "/crafting-test")
    actual = json.loads(run(build + "/crafting-test", wsl_path(path)))
    expected = reference(directory, catalog, plans)
    assert len(actual) == len(expected) == len(plans)
    for index, (native, legacy) in enumerate(zip(actual, expected)):
        if native != legacy:
            (directory / "mismatch.json").write_text(json.dumps({"request": plans[index], "native": native,
                "legacy": legacy}, indent=2), encoding="utf-8")
            raise AssertionError(f"planning mismatch {index}, see {directory / 'mismatch.json'}")
    for request, legacy in zip(plans[:100], expected[:100]):
        compatible = json.loads(json.dumps(legacy))
        if compatible["ready"]:
            for name in ("leftovers", "inventoryUsed", "decisions"):
                del compatible[name]
            for step in compatible["steps"]:
                del step["type"]
                del step["ingredients"]
            compatible["warnings"] = [warning["code"] for warning in compatible["warnings"]]
        snapshot = {"ready": True, "selectedSlot": 0,
            "items": [item | {"slot": slot} for slot, item in enumerate(request["stock"])]}
        query(["requestCraftingPlan", request["id"], request["aux"], request["quantity"], json.dumps(snapshot)], compatible)
    path.write_text(json.dumps(fixture, ensure_ascii=False), encoding="utf-8")
    run(build + "/crafting-test", wsl_path(path))
    print(f"PASS {len(queries)} native query and {len(aliases)} alias checks, ASan and UBSan")
    print(f"PASS {len(plans)} full plan comparisons with original Kotlin planner")


if __name__ == "__main__":
    main()
