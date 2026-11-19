package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class VaultCryptoTest {
    // Produced independently by Python (cryptography / hashlib.pbkdf2_hmac): proves the format is portable.
    private val pythonVector = """{"format":"dmu-vault","v":1,"kdf":"PBKDF2-HMAC-SHA256","iter":100000,"salt":"AAECAwQFBgcICQoLDA0ODw==","iv":"ZGVmZ2hpamtsbW5v","ct":"on8XBMV5n5FCtAliOz6ROsr+DI4Fy+457nW5dBG5ZHWxRQvxZVFP4PMUGiosy0d01wSa39ySPoNC4bBb9tjaLt0jRxeq89TnwOZ72LolBvJuI0vedzRbgjrZAbeg6sHTkjWyvlKxcKErVsWWyFLtI2Mz"}"""

    @Test
    fun decryptsFileProducedByAnotherImplementation() {
        val r = VaultCrypto.import(pythonVector, "correct horse battery") as VaultImport.Ok
        val item = r.items.single()
        assertEquals("example.com", item.host); assertEquals("anna", item.username)
        assertEquals("S3cret!Пароль", item.password); assertEquals(1_700_000_000_000L, item.timeMillis)
    }

    @Test
    fun wrongPassphraseAndTamperingAreRejected() {
        assertTrue(VaultCrypto.import(pythonVector, "wrong passphrase") is VaultImport.WrongPassphrase)
        val tampered = pythonVector.replace("on8XBMV5", "on8XBMV6")
        assertTrue(VaultCrypto.import(tampered, "correct horse battery") is VaultImport.WrongPassphrase)
    }

    @Test
    fun roundTripWithFreshSaltAndIv() {
        val items = listOf(VaultItem("a.com", "u", "p@ss", 1L), VaultItem("b.org", "", "x", 2L))
        val a = VaultCrypto.export(items, "long enough pass", iterations = VaultCrypto.MIN_ITERATIONS)
        val b = VaultCrypto.export(items, "long enough pass", iterations = VaultCrypto.MIN_ITERATIONS)
        assertFalse(a == b) // random salt/IV
        assertFalse(a.contains("p@ss"))
        val back = (VaultCrypto.import(a, "long enough pass") as VaultImport.Ok).items
        assertEquals(listOf("a.com", "b.org"), back.map { it.host })
        assertEquals("p@ss", back[0].password)
    }

    @Test
    fun invalidFilesNeverThrow() {
        for (bad in listOf("", "{", "[]", """{"format":"other","v":1}""", """{"format":"dmu-vault","v":2}""",
            """{"format":"dmu-vault","v":1,"iter":5,"salt":"","iv":"","ct":""}""",
            """{"format":"dmu-vault","v":1,"iter":100000,"salt":"!!","iv":"x","ct":"y"}""",
            """{"format":"dmu-vault","v":1,"iter":999999999,"salt":"AA==","iv":"AA==","ct":"AA=="}""")) {
            assertTrue(bad, VaultCrypto.import(bad, "whatever pass") is VaultImport.Invalid)
        }
    }

    @Test
    fun shortPassphraseIsRefused() {
        val refused = try { VaultCrypto.export(emptyList(), "short"); false } catch (_: IllegalArgumentException) { true }
        assertTrue(refused)
    }
}
