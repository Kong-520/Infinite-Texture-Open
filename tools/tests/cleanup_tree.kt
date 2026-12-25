package com.vdl.kong520.resources

import java.nio.file.Files

fun main() {
    var checks = 0
    fun expect(value: Boolean, message: String) {
        check(value) { message }
        checks++
    }
    val temporary = Files.createTempDirectory("infinite-texture-cleanup-").toFile()
    try {
        val files = temporary.resolve("files").apply { mkdirs() }
        val tree = CleanupTree(files)
        val cache = tree.roots[0].apply { mkdirs() }
        val resources = tree.roots[1].apply { mkdirs() }
        var invalid = 0
        val rules = CleanupRules(" player.*, [, (?i)terrain\\.json, ,word ") { invalid++ }
        expect(invalid == 1, "invalid legacy rules are skipped")
        expect(rules.matches("player.json"), "Java regex matching")
        expect(!rules.matches("xplayer.json"), "whole basename matching")
        expect(rules.matches("TERRAIN.JSON"), "Java inline flags")
        expect(rules.matches("word") && !rules.matches("word "), "trimmed rule")
        expect(CleanupRules(" , ") { error("empty rule compiled") }.empty, "empty rules")
        val owned = temporary.resolve("infinitecz_resources/active").apply { mkdirs() }
        owned.resolve("player.json").writeText("owned")
        for (root in tree.roots) {
            root.resolve("nested/empty").mkdirs()
            root.resolve("nested/player.json").writeText("conflict")
            root.resolve("TERRAIN.JSON").writeText("conflict")
            root.resolve("same.json").writeText("exact")
            root.resolve("xplayer.json").writeText("keep")
        }
        tree.clean(cache, rules, emptySet())
        tree.clean(resources, rules, setOf("same.json"))
        for (root in tree.roots) {
            expect(root.isDirectory, "root retained")
            expect(!root.resolve("nested").exists(), "matched files and empty directories removed")
            expect(!root.resolve("TERRAIN.JSON").exists(), "case-insensitive Java pattern")
            expect(root.resolve("xplayer.json").isFile, "unmatched file retained")
        }
        expect(cache.resolve("same.json").isFile && !resources.resolve("same.json").exists(), "exact names scoped to resource_packs")
        expect(owned.resolve("player.json").readText() == "owned", "owned source excluded from cleanup")
        expect(!tree.contains(cache, cache.resolve("../outside")), "parent escape")
        expect(!tree.contains(cache, cache.resolve("child/../same.json")), "dot segment")
        expect(!tree.contains(cache, temporary.resolve("outside")), "outside event path")
        expect(!tree.contains(cache, tree.roots[1]), "sibling root")
        expect(tree.contains(cache, cache), "watchable root")
        resources.resolve("nested/player.json").apply { parentFile.mkdirs(); writeText("keep") }
        tree.clean(resources, CleanupRules("") { error("empty rule compiled") }, emptySet())
        expect(resources.resolve("nested/player.json").isFile, "empty configuration preserves files")
    } finally {
        temporary.deleteRecursively()
    }
    println("PASS $checks cleanup regex and directory checks")
}
