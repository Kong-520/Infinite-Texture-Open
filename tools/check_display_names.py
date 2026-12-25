"""Compare the production C++ resolver with the read-only original Kotlin implementation."""
import base64
import json
import os
import re
import zipfile

from host_env import BUILD, ROOT, run, wsl_path
from check_web import JDK, jar, run as java_run
from import_display_names import UI


def encode(value):
    return base64.b64encode(value.encode("utf-8")).decode("ascii")


def queries(definitions):
    identifiers = set()
    for key in definitions["entries"]:
        name = key[2:]
        identifiers.update((name, name.replace(".", "_"), name.replace("_", "."),
            "_".join(reversed(name.replace(".", "_").split("_")))))
    for table in ("blockNameAliases", "legacySlabFamilyAliases", "legacySlabLanguageKeys",
        "legacyStateLanguageKeys", "itemLanguageAliases", "canonicalExactAliases"):
        identifiers.update(definitions[table])
    identifiers.update(("potion", "splash_potion", "lingering_potion", "bed", "boat", "chest_boat",
        "dye", "banner", "skull", "emptymap", "arrow", "evoker_spawn_egg", "tropical_fish_spawn_egg",
        "music_disc_creator", "record_13", "bamboo_raft", "bamboo_chest_raft", "dark_oak_chest_boat",
        "stained_hardened_clay_red", "stained__hardened_clay_red", "coral_fan_dead_blue_fan",
        "coral_block_red_dead", "wood_stripped_big_oak", "silver_wool", "__stone", "tile.stone.name",
        "fixture", "fixture_alias", "collision_red", "red_collision", "red__collision", "bundle",
        "bare_tooltip", "dyed", "unbreakable", "fixture_double_slab", "double_slab_fixture"))
    result = [(name, aux) for name in sorted(identifiers) for aux in (0, 1, 7, 15, 16, 65535)]
    result += [("minecraft:" + name, 0) for name in sorted(identifiers)]
    for name in ("potion", "splash_potion", "lingering_potion", "bed", "boat", "chest_boat",
        "dye", "banner", "skull", "emptymap", "arrow", *definitions["legacyStateLanguageKeys"],
        *definitions["legacySlabLanguageKeys"], *definitions["legacySlabFamilyAliases"]):
        result += [(name, aux) for aux in range(64)]
    result += [(name, aux) for name in ("", " ", "Stone", "minecraft:", ":stone", "other:stone",
        "minecraft:stone:stone", "mine/craft:stone", "a" * 160, "a" * 161, "minecraft:石头",
        "stone[aux=1]", "stone\t", "stone/thing", "minecraft:stone/thing", "stone\0")
        for aux in (-1, 0, 65535, 65536)]
    requests = [("item", name, aux) for name, aux in result]
    identifier = re.compile(r"(?:[a-z0-9_.-]+:)?[a-z0-9_./-]+")
    requests += [("block", name, aux) for name, aux in result
                 if len(name) <= 160 and identifier.fullmatch(name) and 0 <= aux <= 65535]
    for name in sorted(definitions["entityNames"]):
        camel = "".join(part.capitalize() for part in name.split("_"))
        for key in (name, "minecraft:" + name, "entity." + name + ".name", name.replace(".", "_"),
                    name.replace("_", "-"), camel, name.upper(), "other:" + name):
            requests.append(("entity", key, 0))
    requests.append(("entity", "infinite_unknown", 0))
    return requests


def reference(directory):
    sources = {
        "Context.kt": """package android.content
class ApplicationInfo(val sourceDir: String, val splitSourceDirs: Array<String>?)
class Context(val applicationInfo: ApplicationInfo)
""",
        "Android.kt": """package android.util
object Base64 {
    const val NO_WRAP = 2
    fun decode(text: String, flags: Int): ByteArray = java.util.Base64.getDecoder().decode(text)
}
object Log {
    fun i(tag: String, message: String) = 0
    fun w(tag: String, message: String, error: Throwable) = 0
}
""",
        "Names.kt": """package com.vdl.kong520.ui
import android.content.Context
import android.content.ApplicationInfo
import java.io.File
fun main(args: Array<String>) {
    if (args.size > 1) MinecraftZhCnTranslations.ensureGameLanguage(
        Context(ApplicationInfo(args[1], args.drop(2).toTypedArray())))
    val decoder = java.util.Base64.getDecoder()
    val encoder = java.util.Base64.getEncoder()
    val identifier = Regex("(?:[a-z0-9_.-]+:)?[a-z0-9_./-]+")
    File(args[0]).forEachLine { line ->
        val (kind, encoded, state) = line.split('\\t')
        val id = String(decoder.decode(encoded), Charsets.UTF_8)
        val aux = state.toInt()
        val name = when (kind) {
            "item" -> if (id.length in 1..160 && identifier.matches(id) && aux in 0..65535)
                MinecraftBedrockDisplayNames.itemName(id, aux).orEmpty() else ""
            "block" -> MinecraftBedrockDisplayNames.blockName(id, aux).orEmpty()
            "entity" -> if (':' in id && !id.startsWith("minecraft:")) ""
                else MinecraftZhCnTranslations.entityName(id.substringAfter(':')).orEmpty()
            else -> error(kind)
        }
        println(encoder.encodeToString(name.toByteArray(Charsets.UTF_8)))
    }
}
""",
    }
    paths = []
    for name, source in sources.items():
        path = directory / name
        path.write_text(source, encoding="utf-8")
        paths.append(path)
    compiler = [jar("org.jetbrains.kotlin", name, "2.2.20") for name in
        ("kotlin-compiler-embeddable", "kotlin-stdlib", "kotlin-script-runtime", "kotlin-daemon-embeddable")]
    compiler += [jar("org.jetbrains.kotlin", "kotlin-reflect", "1.6.10"),
        jar("org.jetbrains.kotlinx", "kotlinx-coroutines-core-jvm", "1.8.0"),
        jar("org.jetbrains", "annotations", "13.0")]
    stdlib = jar("org.jetbrains.kotlin", "kotlin-stdlib", "2.2.20")
    classes = directory / "classes"
    java_run(JDK / "java.exe", "-cp", os.pathsep.join(map(str, compiler)),
        "org.jetbrains.kotlin.cli.jvm.K2JVMCompiler", "-no-stdlib", "-no-reflect", "-classpath", stdlib,
        "-d", classes, *paths, UI / "MinecraftBedrockDisplayNames.kt", UI / "MinecraftZhCnTranslations.kt")
    return [JDK / "java.exe", "-cp", os.pathsep.join(map(str, (classes, stdlib))), "com.vdl.kong520.ui.NamesKt"]


def main():
    directory = BUILD / "names"
    directory.mkdir(parents=True, exist_ok=True)
    definitions = json.loads((ROOT / "app/src/main/assets/data/item-names.json").read_text(encoding="utf-8"))
    requests = queries(definitions)
    request_file = directory / "queries.tsv"
    request_file.write_text("".join(f"{kind}\t{encode(name)}\t{aux}\n" for kind, name, aux in requests), encoding="ascii")
    command = reference(directory)
    source = wsl_path(ROOT / "app/src/main/cpp")
    binary = wsl_path(directory / "display-names")
    build = wsl_path(BUILD)
    includes = ["-I" + source, "-I" + source + "/third_party/cjson", "-I" + build + "/openssl/usr/include",
        "-I" + build + "/openssl/usr/include/x86_64-linux-gnu"]
    cjson = wsl_path(directory / "cjson.o")
    run("gcc", "-c", source + "/third_party/cjson/cJSON.c", "-o", cjson)
    run("g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", *includes,
        wsl_path(ROOT / "tools/tests/display_names.cpp"), source + "/services/DisplayNames.cpp",
        source + "/core/Json.cpp", source + "/platform/crypto/Crypto.cpp", cjson, "-l:libcrypto.so.3", "-o", binary)
    vanilla = "\n".join(("\ufefftile.stone.stone.name=安装石头\t注释", "item.fixture.name=  基础物品  ",
        "item.bundle=收纳袋", "item.dyed=工具提示", "item.unbreakable=工具提示",
        "item.bare_tooltip.description=工具提示", "item.fixture_alias.name=别名",
        "item.collision.red.name=冲突甲", "item.red.collision.name=冲突乙",
        "item.fixture_double_slab.name=安装半砖", "item.double_slab_fixture.name=安装另一半砖",
        "itemGroup.name.potion=安装药水", "itemGroup.name.splashPotion=安装喷溅药水",
        "itemGroup.name.lingeringPotion=安装滞留药水", "potion.nightVision.name=安装夜视药水",
        "potion.nightVision.splash.name=安装喷溅夜视药水", "potion.nightVision.linger.name=安装滞留夜视药水"))
    netease = "\n".join(("item.fixture.name=覆盖物品\u3000", "item.bundle=覆盖收纳袋",
        "tile.stone.stone.name=覆盖石头", *(key + ".name=排除的覆盖" for key in definitions["nonInventoryNeteaseNames"])))
    split_vanilla = "item.fixture.name=分包基础物品\nitem.fixture_alias.name=分包别名"
    split_netease = "item.fixture.name=分包覆盖物品"
    base_apk, split_apk = directory / "base.apk", directory / "split.apk"
    for path, texts in ((base_apk, (vanilla, netease)), (split_apk, (split_vanilla, split_netease))):
        with zipfile.ZipFile(path, "w") as archive:
            for pack, text in zip(("vanilla", "vanilla_netease"), texts):
                archive.writestr(f"assets/assets/resource_packs/{pack}/texts/zh_CN.lang", text)
    scenarios = (("embedded", [], []), ("installed", [base_apk, split_apk],
        [dict(overlay=overlay, text=text) for overlay, text in
            ((False, vanilla), (False, split_vanilla), (True, netease), (True, split_netease))]))
    for label, apks, files in scenarios:
        original = java_run(*command, request_file, *apks).splitlines()
        expected = [base64.b64decode(line).decode("utf-8") for line in original]
        fixture = directory / (label + ".json")
        fixture.write_text(json.dumps(dict(definitions=definitions, files=files, queries=requests), ensure_ascii=False), encoding="utf-8")
        actual = json.loads(run(binary, wsl_path(fixture)))
        assert len(actual) == len(expected) == len(requests)
        failures = [(requests[index], before, after) for index, (before, after) in
            enumerate(zip(expected, actual)) if before != after]
        if failures:
            print(json.dumps(failures[:30], ensure_ascii=False, indent=2))
            raise AssertionError(f"{label}: {len(failures)} mismatches")
        print(f"PASS {len(requests)} {label} display names against original Kotlin, ASan and UBSan", flush=True)


if __name__ == "__main__":
    main()
