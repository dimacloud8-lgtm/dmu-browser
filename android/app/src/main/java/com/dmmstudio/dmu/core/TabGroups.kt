package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asInt
import com.dmmstudio.dmu.core.Json.asList
import com.dmmstudio.dmu.core.Json.asLong
import com.dmmstudio.dmu.core.Json.asObject
import com.dmmstudio.dmu.core.Json.asString

/** Colour label index into the UI palette (0 until [TabGroups.PALETTE_SIZE]). */
data class TabGroup(val id: Int, val name: String, val color: Int, val category: String)

/** Group definitions with category and colour label; tab assignment lives with the tabs themselves. */
class TabGroups(initial: List<TabGroup> = emptyList()) {
    companion object {
        const val PALETTE_SIZE = 8
        const val MAX_GROUPS = 20
        const val MAX_NAME = 40
        const val MAX_CATEGORY = 24
        const val NO_GROUP = 0

        fun clean(text: String, max: Int): String = text.trim().replace(Regex("\\s+"), " ").take(max)

        fun fromJsonList(list: List<Any?>?): TabGroups =
            TabGroups(list.orEmpty().mapNotNull { v ->
                val o = v.asObject() ?: return@mapNotNull null
                TabGroup(o["id"].asInt(), o["name"].asString(), o["color"].asInt(), o["category"].asString())
            })
    }

    private val items = LinkedHashMap<Int, TabGroup>()
    private var nextId = 1

    init {
        initial.forEach { g ->
            if (items.size < MAX_GROUPS && g.id > 0 && g.id !in items) {
                items[g.id] = normalized(g)
                nextId = maxOf(nextId, g.id + 1)
            }
        }
    }

    val groups: List<TabGroup> get() = items.values.toList()
    fun get(id: Int): TabGroup? = items[id]
    fun categories(): List<String> = items.values.map { it.category }.filter { it.isNotEmpty() }.distinct().sorted()

    /** Null when the limit is reached or the name is empty. */
    fun create(name: String, color: Int, category: String = ""): TabGroup? {
        val cleaned = clean(name, MAX_NAME)
        if (cleaned.isEmpty() || items.size >= MAX_GROUPS) return null
        val group = normalized(TabGroup(nextId++, cleaned, color, category))
        items[group.id] = group
        return group
    }

    fun update(id: Int, name: String? = null, color: Int? = null, category: String? = null): Boolean {
        val old = items[id] ?: return false
        val newName = name?.let { clean(it, MAX_NAME) }
        if (newName != null && newName.isEmpty()) return false
        items[id] = normalized(old.copy(name = newName ?: old.name, color = color ?: old.color, category = category ?: old.category))
        return true
    }

    fun remove(id: Int): Boolean = items.remove(id) != null

    private fun normalized(g: TabGroup) =
        g.copy(name = clean(g.name, MAX_NAME).ifEmpty { "Група" }, color = g.color.mod(PALETTE_SIZE), category = clean(g.category, MAX_CATEGORY))

    fun toJsonList(): List<Map<String, Any?>> =
        items.values.map { mapOf("id" to it.id, "name" to it.name, "color" to it.color, "category" to it.category) }

}

/** Display order for the tab switcher: ungrouped tabs first, then one section per group in creation order. */
object TabSections {
    data class Section(val group: TabGroup?, val tabIds: List<Long>)

    fun build(groups: TabGroups, tabIds: List<Long>, groupOf: (Long) -> Int): List<Section> {
        val ungrouped = tabIds.filter { groups.get(groupOf(it)) == null }
        val result = ArrayList<Section>()
        if (ungrouped.isNotEmpty()) result += Section(null, ungrouped)
        groups.groups.forEach { g ->
            val members = tabIds.filter { groupOf(it) == g.id }
            if (members.isNotEmpty()) result += Section(g, members)
        }
        return result
    }
}

/** A tab inside a saved workspace; [group] is an index into [Workspace.groups] or -1. */
data class SavedTab(val url: String, val title: String, val group: Int)

data class SavedGroup(val name: String, val color: Int, val category: String)

data class Workspace(
    val id: String, val name: String, val color: Int,
    val tabs: List<SavedTab>, val groups: List<SavedGroup>, val selected: Int, val updatedAt: Long,
)

/** Saved workspaces (a named set of tabs with their groups) and the id of the active one. */
class WorkspaceStore(initial: List<Workspace> = emptyList(), activeId: String = "") {
    companion object {
        const val MAX_WORKSPACES = 30
        const val MAX_TABS = 100
        const val MAX_URL = 2048

        fun fromJson(text: String): WorkspaceStore {
            val o = Json.parseOrNull(text).asObject() ?: return WorkspaceStore()
            val list = o["items"].asList().orEmpty().mapNotNull { decode(it) }
            return WorkspaceStore(list, o["active"].asString())
        }

        private fun decode(v: Any?): Workspace? {
            val o = v.asObject() ?: return null
            val id = o["id"].asString().takeIf { it.isNotEmpty() } ?: return null
            val groups = o["groups"].asList().orEmpty().mapNotNull { g ->
                val go = g.asObject() ?: return@mapNotNull null
                SavedGroup(go["name"].asString(), go["color"].asInt(), go["category"].asString())
            }
            val tabs = o["tabs"].asList().orEmpty().mapNotNull { t ->
                val to = t.asObject() ?: return@mapNotNull null
                val url = to["url"].asString()
                if (!isSavable(url)) null else SavedTab(url, to["title"].asString().take(200), to["group"].asInt(-1).let { if (it in groups.indices) it else -1 })
            }
            return Workspace(id, TabGroups.clean(o["name"].asString(), TabGroups.MAX_NAME).ifEmpty { "Простір" },
                o["color"].asInt().mod(TabGroups.PALETTE_SIZE), tabs.take(MAX_TABS), groups.take(TabGroups.MAX_GROUPS),
                o["selected"].asInt().coerceIn(0, (tabs.size - 1).coerceAtLeast(0)), o["updatedAt"].asLong())
        }

        /** Only web pages are stored: internal, file and script URLs are not restored from a workspace. */
        fun isSavable(url: String): Boolean =
            url.length <= MAX_URL && (url.startsWith("https://", true) || url.startsWith("http://", true))
    }

    private val items = LinkedHashMap<String, Workspace>()
    var activeId: String = ""
        private set

    init {
        initial.take(MAX_WORKSPACES).forEach { items[it.id] = it }
        if (activeId in items) this.activeId = activeId
    }

    val all: List<Workspace> get() = items.values.sortedBy { it.name.lowercase() }
    fun get(id: String): Workspace? = items[id]

    fun newId(): String = "w" + ((items.keys.mapNotNull { it.removePrefix("w").toIntOrNull() }.maxOrNull() ?: 0) + 1)

    /** Creates or replaces; null when the limit is reached for a new workspace. */
    fun save(ws: Workspace): Workspace? {
        if (ws.id !in items && items.size >= MAX_WORKSPACES) return null
        val tabs = ws.tabs.filter { isSavable(it.url) }.take(MAX_TABS)
        val groups = ws.groups.take(TabGroups.MAX_GROUPS)
        val clean = ws.copy(
            name = TabGroups.clean(ws.name, TabGroups.MAX_NAME).ifEmpty { "Простір" },
            color = ws.color.mod(TabGroups.PALETTE_SIZE),
            tabs = tabs.map { it.copy(title = it.title.take(200), group = if (it.group in groups.indices) it.group else -1) },
            groups = groups, selected = ws.selected.coerceIn(0, (tabs.size - 1).coerceAtLeast(0)),
        )
        items[clean.id] = clean
        return clean
    }

    fun rename(id: String, name: String): Boolean {
        val ws = items[id] ?: return false
        val cleaned = TabGroups.clean(name, TabGroups.MAX_NAME)
        if (cleaned.isEmpty()) return false
        items[id] = ws.copy(name = cleaned)
        return true
    }

    fun remove(id: String): Boolean {
        if (activeId == id) activeId = ""
        return items.remove(id) != null
    }

    fun setActive(id: String): Boolean {
        if (id.isNotEmpty() && id !in items) return false
        activeId = id
        return true
    }

    fun toJson(): String = Json.stringify(
        mapOf(
            "v" to 1, "active" to activeId,
            "items" to items.values.map { w ->
                mapOf(
                    "id" to w.id, "name" to w.name, "color" to w.color, "selected" to w.selected, "updatedAt" to w.updatedAt,
                    "groups" to w.groups.map { mapOf("name" to it.name, "color" to it.color, "category" to it.category) },
                    "tabs" to w.tabs.map { mapOf("url" to it.url, "title" to it.title, "group" to it.group) },
                )
            },
        )
    )
}
