package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class PolicyTest {
    private fun ok(json: String) = (Policy.parse(json) as Policy.Result.Ok).policy

    @Test fun emptyObjectIsPermissive() {
        val p = ok("{}")
        assertTrue(p.allowTor && p.allowDownloads && p.allowHistory)
        assertNull(p.httpsOnly); assertFalse(p.isRestrictedNavigation)
    }

    @Test fun parsesAllFields() {
        val p = ok("""{"homepage":"https://corp.example/","searchEngine":"https://duckduckgo.com/?q={query}",
            "httpsOnly":true,"allowTor":false,"allowDownloads":false,
            "blockedDomains":["Bad.Example","*.evil.org"],"allowOnlyDomains":["corp.example"]}""")
        assertEquals("https://corp.example/", p.homepage); assertEquals(true, p.httpsOnly)
        assertFalse(p.allowTor); assertFalse(p.allowDownloads)
        assertEquals(setOf("bad.example", "evil.org"), p.blockedDomains)
        assertTrue(p.isRestrictedNavigation)
    }

    @Test fun failsClosedOnInvalid() {
        for (bad in listOf("{", "[]", """{"httpsOnly":"yes"}""", """{"homepage":"ftp://x"}""",
            """{"searchEngine":"https://x.com/"}""", """{"blockedDomains":"a"}""", """{"blockedDomains":[""]}""",
            """{"allowTor":1}""", "{} x", "{'a':1}")) {
            assertTrue("must be invalid: $bad", Policy.parse(bad) is Policy.Result.Invalid)
        }
    }

    @Test fun navigationRules() {
        val p = ok("""{"blockedDomains":["bad.example"],"allowOnlyDomains":["corp.example","good.org"]}""")
        assertTrue(p.isNavigationAllowed("https://intranet.corp.example/x"))
        assertFalse(p.isNavigationAllowed("https://other.com"))
        assertFalse(ok("""{"blockedDomains":["bad.example"]}""").isNavigationAllowed("https://a.bad.example/"))
        assertTrue(ok("""{"blockedDomains":["bad.example"]}""").isNavigationAllowed("https://fine.example/"))
        assertTrue(p.isNavigationAllowed("about:blank"))
    }

    @Test fun settingsPolicyOverride() {
        val policy = ok("""{"httpsOnly":true,"homepage":"https://corp.example/"}""")
        val user = Settings(httpsOnly = false, homepage = "https://my.page/")
        val effective = user.applyPolicy(policy)
        assertTrue(effective.httpsOnly); assertEquals("https://corp.example/", effective.homepage)
        val saved = effective.copy(sendGpc = false).withoutPolicyFields(user, policy)
        assertFalse(saved.httpsOnly); assertEquals("https://my.page/", saved.homepage); assertFalse(saved.sendGpc)
    }
}
