package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asList
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class TabGroupsTest {
    @Test
    fun createUpdateRemove() {
        val g = TabGroups()
        val work = g.create("  Робота   проєкт ", 10, "Проєкти")!!
        assertEquals("Робота проєкт", work.name)
        assertEquals(2, work.color)            // palette wraps
        assertNull(g.create("   ", 1))
        assertTrue(g.update(work.id, color = 5, category = "A"))
        assertEquals(5, g.get(work.id)!!.color)
        assertFalse(g.update(work.id, name = " "))
        assertFalse(g.update(99, name = "x"))
        assertEquals(listOf("A"), g.categories())
        assertTrue(g.remove(work.id))
        assertFalse(g.remove(work.id))
    }

    @Test
    fun limitsAndJson() {
        val g = TabGroups()
        repeat(TabGroups.MAX_GROUPS) { assertNotNull(g.create("g$it", it)) }
        assertNull(g.create("extra", 0))
        val back = TabGroups.fromJsonList(Json.parseOrNull(Json.stringify(g.toJsonList())).asList())
        assertEquals(TabGroups.MAX_GROUPS, back.groups.size)
        assertEquals(g.groups, back.groups)
        assertEquals(TabGroups.MAX_GROUPS + 1, back.create("x", 0)?.id ?: TabGroups.MAX_GROUPS + 1)
        assertTrue(TabGroups.fromJsonList(listOf("bad", mapOf("id" to 0, "name" to "z"))).groups.isEmpty())
    }

    @Test
    fun sectionsPutUngroupedFirst() {
        val g = TabGroups()
        val a = g.create("A", 0)!!
        val b = g.create("B", 1)!!
        val of = mapOf(1L to a.id, 2L to 0, 3L to b.id, 4L to a.id, 5L to 77)
        val s = TabSections.build(g, listOf(1, 2, 3, 4, 5)) { of.getValue(it) }
        assertEquals(listOf(listOf(2L, 5L), listOf(1L, 4L), listOf(3L)), s.map { it.tabIds })
        assertNull(s[0].group)
        assertEquals(a, s[1].group)
    }

    private fun ws(id: String, vararg urls: String) = Workspace(
        id, "Робота", 1, urls.mapIndexed { i, u -> SavedTab(u, "t$i", if (i == 0) 0 else -1) },
        listOf(SavedGroup("G", 2, "C")), 1, 5L,
    )

    @Test
    fun workspaceSaveFiltersAndRoundTrips() {
        val store = WorkspaceStore()
        val saved = store.save(ws("w1", "https://a.com", "javascript:alert(1)", "http://b.com", "file:///etc/passwd", "about:blank"))!!
        assertEquals(listOf("https://a.com", "http://b.com"), saved.tabs.map { it.url })
        assertEquals(1, saved.selected)          // still inside the filtered list
        store.setActive("w1")
        val back = WorkspaceStore.fromJson(store.toJson())
        assertEquals("w1", back.activeId)
        assertEquals(saved, back.get("w1"))
        assertEquals("w2", back.newId())
    }

    @Test
    fun workspaceRenameRemoveAndLimits() {
        val store = WorkspaceStore()
        store.save(ws("w1", "https://a.com"))
        assertTrue(store.rename("w1", "  Нова "))
        assertEquals("Нова", store.get("w1")!!.name)
        assertFalse(store.rename("w1", " "))
        store.setActive("w1")
        assertTrue(store.remove("w1"))
        assertEquals("", store.activeId)
        assertFalse(store.setActive("nope"))
        repeat(WorkspaceStore.MAX_WORKSPACES) { assertNotNull(store.save(ws("w${it + 10}", "https://a.com"))) }
        assertNull(store.save(ws("wX", "https://a.com")))
        assertNotNull(store.save(ws("w10", "https://c.com")))   // replacing an existing one is always allowed
        val many = store.save(ws("w10", *Array(300) { "https://x.com/$it" }))!!
        assertEquals(WorkspaceStore.MAX_TABS, many.tabs.size)
    }

    @Test
    fun garbageJsonIsIgnored() {
        assertTrue(WorkspaceStore.fromJson("not json").all.isEmpty())
        assertTrue(WorkspaceStore.fromJson("{\"items\":[1,{\"id\":\"\"},{\"id\":\"w1\",\"tabs\":[{\"url\":\"javascript:1\"}]}]}").get("w1")!!.tabs.isEmpty())
    }
}
