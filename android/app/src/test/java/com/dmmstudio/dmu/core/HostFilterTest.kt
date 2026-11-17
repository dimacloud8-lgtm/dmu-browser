package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class HostFilterTest {
    @Test fun parsesHostsFileAndPlain() {
        assertEquals(listOf("ads.example.com"), HostFilter.parseHostLine("0.0.0.0 ads.example.com # comment"))
        assertEquals(listOf("a.example", "b.example"), HostFilter.parseHostLine("127.0.0.1 a.example b.example"))
        assertEquals(listOf("tracker.example"), HostFilter.parseHostLine("tracker.example"))
        assertTrue(HostFilter.parseHostLine("# only comment").isEmpty())
        assertTrue(HostFilter.parseHostLine("localhost").isEmpty())
    }

    @Test fun parsesAdblockRules() {
        assertEquals(listOf("ads.example.com"), HostFilter.parseHostLine("||ads.example.com^"))
        assertEquals(listOf("ads.example.com"), HostFilter.parseHostLine("||ads.example.com^\$third-party"))
        assertTrue(HostFilter.parseHostLine("||example.com/path^").isEmpty())
        assertTrue(HostFilter.parseHostLine("||example.com^\$script").isEmpty())
        assertTrue(HostFilter.parseHostLine("@@||example.com^").isEmpty())
        assertTrue(HostFilter.parseHostLine("example.com##.ad").isEmpty())
        assertTrue(HostFilter.parseHostLine("! comment").isEmpty())
    }

    @Test fun blocksSubdomains() {
        val f = HostFilter(policyHosts = setOf("blocked.corp"))
        assertTrue(f.isBlocked("x.doubleclick.net", true))
        assertFalse(f.isBlocked("x.doubleclick.net", false))
        assertTrue(f.isBlocked("a.blocked.corp", false))
        assertFalse(f.isBlocked("example.com", true))
    }

    @Test fun importMergeReplaceAndLimits() {
        val f = HostFilter()
        assertTrue(f.import("one.example\ntwo.example", merge = false) is HostFilter.ImportResult.Ok)
        f.import("three.example", merge = true)
        assertEquals(setOf("one.example", "two.example", "three.example"), f.importedSnapshot())
        f.import("only.example", merge = false)
        assertEquals(setOf("only.example"), f.importedSnapshot())
        assertTrue(f.isBlocked("sub.only.example", true))
        assertTrue(f.import("# nothing", merge = true) is HostFilter.ImportResult.Error)
        assertEquals(setOf("only.example"), f.importedSnapshot())
        val big = (1..50_001).joinToString("\n") { "h$it.example" }
        assertTrue(HostFilter.parseList(big) is HostFilter.ImportResult.Error)
    }
}
