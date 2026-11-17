package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class JsonTest {
    @Test fun roundTrip() {
        val src = """{"a":[1,2.5,"x\n\u0041",true,null],"b":{"c":-3}}"""
        val parsed = Json.parse(src)
        assertEquals(parsed, Json.parse(Json.stringify(parsed)))
        assertEquals(-3L, parsed.asObject()!!["b"].asObject()!!["c"])
    }

    @Test fun rejectsNonStrict() {
        for (bad in listOf("{'a':1}", "{\"a\":1,}", "[1,]", "// c\n{}", "{\"a\":01}", "\"x", "{} {}", "nul", "[\"a\tb\"]")) {
            assertNull("must fail: $bad", Json.parseOrNull(bad))
        }
    }

    @Test fun depthLimit() = assertNull(Json.parseOrNull("[".repeat(200) + "]".repeat(200)))

    @Test fun escapesForScriptEmbedding() {
        val s = Json.stringify("</script>\u2028\"q\"")
        assertTrue("<\\/script>" in s && "\\u2028" in s && "\\\"q\\\"" in s)
        assertEquals("</script>\u2028\"q\"", Json.parse(s))
    }
}
