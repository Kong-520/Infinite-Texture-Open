package com.vdl.kong520.ui

import java.io.File

private fun json(value: Any?): String = when (value) {
    null -> "null"
    is String -> "\"" + value.replace("\\", "\\\\").replace("\"", "\\\"") + "\""
    is Map<*, *> -> value.entries.joinToString(",", "{", "}") { json(it.key) + ":" + json(it.value) }
    is List<*> -> value.joinToString(",", "[", "]", transform = ::json)
    else -> value.toString()
}

private fun item(value: CraftingItem) = mapOf("id" to value.id, "aux" to value.aux)
private fun quantity(value: CraftingQuantity) = item(value.item) + ("count" to value.count)
private fun result(value: CraftingResult): Map<String, Any?> {
    val plan = value.plan ?: return mapOf("ready" to false, "error" to value.error)
    return mapOf("ready" to true, "target" to item(plan.target), "requested" to plan.requested,
        "targetFromInventory" to plan.targetFromInventory,
        "materials" to plan.materials.map { item(it.item) + mapOf("required" to it.required,
            "fromInventory" to it.fromInventory, "missing" to it.missing, "source" to it.source) },
        "steps" to plan.steps.map { mapOf("recipe" to it.recipeId, "type" to it.type, "station" to it.station,
            "output" to item(it.output), "batches" to it.batches, "produced" to it.produced,
            "ingredients" to it.ingredients.map(::quantity)) },
        "leftovers" to plan.leftovers.map(::quantity), "inventoryUsed" to plan.inventoryUsed.map(::quantity),
        "decisions" to plan.decisions.map { decision -> mapOf("key" to decision.key, "kind" to decision.kind,
            "subjectItem" to item(decision.subjectItem), "selectedValue" to decision.selectedValue,
            "options" to decision.options.map { option -> buildMap<String, Any> {
                put("value", option.value)
                option.item?.let { put("item", item(it)) }
                option.recipeId?.let { put("recipeId", it) }
                option.station?.let { put("station", it) }
            } }) },
        "warnings" to plan.warnings.map { warning -> buildMap<String, Any> {
            put("code", warning.code)
            put("detail", warning.detail)
            warning.item?.let { put("item", item(it)) }
        } })
}

fun main(args: Array<String>) {
    val recipes = File(args[0]).readLines().map { line ->
        val fields = line.split('\t')
        CraftingRecipe(fields[0], fields[1], fields[2], CraftingItem(fields[3], fields[4].toInt()),
            fields[5].toLong(), fields.drop(6).map { ingredient ->
                val (count, choices) = ingredient.split(';')
                CraftingIngredient(count.toLong(), choices.split(',').map { CraftingItem.fromKey(it)!! })
            })
    }
    val planner = CraftingPlanner(recipes)
    File(args[1]).forEachLine { line ->
        val fields = line.split('\t')
        val stock = if (fields[3].isEmpty()) emptyMap() else fields[3].split(';').associate {
            val (key, count) = it.split('=')
            CraftingItem.fromKey(key)!! to count.toLong()
        }
        val selections = if (fields[4].isEmpty()) emptyMap() else fields[4].split(';').associate {
            val (key, value) = it.split('=')
            key to value
        }
        println(json(result(planner.plan(CraftingRequest(CraftingItem(fields[0], fields[1].toInt()),
            fields[2].toLong(), stock, selections)))))
    }
}
