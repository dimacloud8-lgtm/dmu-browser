package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.UrlUtils.SecurityLevel
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class UrlUtilsTest {
    private val google = UrlUtils.DEFAULT_SEARCH_TEMPLATE

    @Test fun parsesAuthority() {
        val u = ParsedUrl.parse("https://user:pw@Example.COM:8443/a?b=1#c")!!
        assertEquals("https", u.scheme); assertEquals("example.com", u.host)
        assertEquals(8443, u.port); assertEquals("user:pw", u.userInfo); assertEquals("/a?b=1#c", u.rest)
    }

    @Test fun parsesIpv6AndRejectsBadPort() {
        assertEquals("::1", ParsedUrl.parse("http://[::1]:80/x")!!.host)
        assertNull(ParsedUrl.parse("http://example.com:99999/"))
        assertNull(ParsedUrl.parse("http://example.com:abc/"))
        assertNull(ParsedUrl.parse("not a url"))
    }

    @Test fun mailtoHasNoHost() = assertEquals("", ParsedUrl.parse("mailto:a@b.c")!!.host)

    @Test fun normalizeHost() {
        assertEquals("example.com", UrlUtils.normalizeHost("*.Example.com."))
        assertEquals("xn--e1afmkfd.xn--p1ai", UrlUtils.normalizeHost("пример.рф"))
        assertEquals("", UrlUtils.normalizeHost("  "))
    }

    @Test fun hostInSetMatchesParents() {
        val set = setOf("doubleclick.net")
        assertTrue(UrlUtils.hostInSet("ad.doubleclick.net", set))
        assertTrue(UrlUtils.hostInSet("doubleclick.net", set))
        assertFalse(UrlUtils.hostInSet("notdoubleclick.net", set))
        assertFalse(UrlUtils.hostInSet("net", set))
    }

    @Test fun localHosts() {
        assertTrue(UrlUtils.isLocalOrPrivateHost("localhost"))
        assertTrue(UrlUtils.isLocalOrPrivateHost("192.168.1.5"))
        assertTrue(UrlUtils.isLocalOrPrivateHost("printer.local"))
        assertTrue(UrlUtils.isLocalOrPrivateHost("intranet"))
        assertFalse(UrlUtils.isLocalOrPrivateHost("example.com"))
    }

    @Test fun securityLevels() {
        assertEquals(SecurityLevel.Secure, UrlUtils.securityLevel("https://example.com"))
        assertEquals(SecurityLevel.NotSecure, UrlUtils.securityLevel("http://example.com"))
        assertEquals(SecurityLevel.Local, UrlUtils.securityLevel("http://192.168.0.1/"))
        assertEquals(SecurityLevel.Internal, UrlUtils.securityLevel("about:blank"))
    }

    @Test fun searchTemplateValidation() {
        assertTrue(UrlUtils.isValidSearchTemplate("https://duckduckgo.com/?q={query}"))
        assertFalse(UrlUtils.isValidSearchTemplate("http://duckduckgo.com/?q={query}"))
        assertFalse(UrlUtils.isValidSearchTemplate("https://x.com/?q={query}&r={query}"))
        assertFalse(UrlUtils.isValidSearchTemplate("https://x.com/?q="))
        assertFalse(UrlUtils.isValidSearchTemplate("https://u:p@x.com/?q={query}"))
    }

    @Test fun userInput() {
        assertEquals("https://example.com", UrlUtils.fromUserInput("example.com", google))
        assertEquals("http://localhost:8080", UrlUtils.fromUserInput("localhost:8080", google))
        assertEquals("http://192.168.0.1/admin", UrlUtils.fromUserInput("192.168.0.1/admin", google))
        assertEquals("https://www.google.com.ua/search?q=example.com%2Fa%20b", UrlUtils.fromUserInput("example.com/a b", google))
        assertEquals("https://www.google.com.ua/search?q=%D0%BA%D0%BE%D1%82%D0%B8", UrlUtils.fromUserInput("коти", google))
        assertEquals("https://duckduckgo.com/?q=hello%20world", UrlUtils.fromUserInput("ddg: hello world", google))
        assertEquals("https://example.com/x", UrlUtils.fromUserInput("https://example.com/x", google))
        assertTrue(UrlUtils.fromUserInput("javascript:alert(1)", google).startsWith("https://www.google.com.ua/search"))
        assertTrue(UrlUtils.fromUserInput("file:///etc/passwd", google).startsWith("https://www.google.com.ua/search"))
        assertEquals("", UrlUtils.fromUserInput("   ", google))
    }

    @Test fun schemes() {
        assertTrue(UrlUtils.isMainFrameSchemeAllowed("https://a.b"))
        assertFalse(UrlUtils.isMainFrameSchemeAllowed("intent://scan/#Intent;end"))
        assertFalse(UrlUtils.isMainFrameSchemeAllowed("file:///sdcard/x"))
        assertFalse(UrlUtils.isMainFrameSchemeAllowed("javascript:alert(1)"))
        assertTrue(UrlUtils.isExternalScheme("tel:+380123"))
        assertFalse(UrlUtils.isExternalScheme("intent://x"))
    }

    @Test fun idnShownAsPunycode() {
        assertEquals("https://xn--e1afmkfd.xn--p1ai/path", UrlUtils.displayText("https://пример.рф/path"))
        assertEquals("https://example.com/", UrlUtils.displayText("https://example.com/"))
        assertEquals("", UrlUtils.displayText("about:blank"))
    }

    @Test fun parsedUrlRoundTripAndUpgrade() {
        val up = ParsedUrl.parse("http://example.com:80/a?b")!!.withScheme("https")
        assertEquals("https://example.com/a?b", up.toString())
        assertNotNull(ParsedUrl.parse("http://[::1]:8080/"))
    }

    @Test fun hostPort() {
        assertEquals("127.0.0.1" to 9050, UrlUtils.parseHostPort("127.0.0.1:9050"))
        assertEquals("localhost" to 9150, UrlUtils.parseHostPort("localhost:9150"))
        assertEquals("::1" to 9050, UrlUtils.parseHostPort("[::1]:9050"))
        assertNull(UrlUtils.parseHostPort("127.0.0.1"))
        assertNull(UrlUtils.parseHostPort("127.0.0.1:0"))
        assertNull(UrlUtils.parseHostPort("a b:80"))
        assertNull(UrlUtils.parseHostPort("host:80/path"))
        assertNull(UrlUtils.parseHostPort("u@host:80"))
    }
}
