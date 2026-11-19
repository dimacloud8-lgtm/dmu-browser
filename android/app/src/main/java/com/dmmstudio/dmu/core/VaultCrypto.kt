package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asInt
import com.dmmstudio.dmu.core.Json.asList
import com.dmmstudio.dmu.core.Json.asLong
import com.dmmstudio.dmu.core.Json.asObject
import com.dmmstudio.dmu.core.Json.asString
import java.security.GeneralSecurityException
import java.security.SecureRandom
import java.util.Base64
import javax.crypto.Cipher
import javax.crypto.SecretKeyFactory
import javax.crypto.spec.GCMParameterSpec
import javax.crypto.spec.PBEKeySpec
import javax.crypto.spec.SecretKeySpec

class VaultItem(val host: String, val username: String, val password: String, val timeMillis: Long)

sealed interface VaultImport {
    class Ok(val items: List<VaultItem>) : VaultImport
    data object WrongPassphrase : VaultImport
    class Invalid(val message: String) : VaultImport
}

/**
 * Portable encrypted vault file shared by the Android and Windows builds:
 * {"format":"dmu-vault","v":1,"kdf":"PBKDF2-HMAC-SHA256","iter":N,"salt":b64,"iv":b64,"ct":b64}
 * Key = PBKDF2(passphrase UTF-8, salt, N) -> 32 bytes; cipher = AES-256-GCM, 12-byte IV, 16-byte tag appended to ct,
 * AAD = "dmu-vault-v1". Plaintext = {"items":[{"host","user","pass","time"}]}.
 */
object VaultCrypto {
    const val FORMAT = "dmu-vault"
    const val VERSION = 1
    const val DEFAULT_ITERATIONS = 210_000
    const val MIN_ITERATIONS = 100_000
    const val MAX_ITERATIONS = 2_000_000
    const val MIN_PASSPHRASE = 8
    const val MAX_FILE_BYTES = 8 * 1024 * 1024
    const val MAX_ITEMS = 20_000
    private val AAD = "dmu-vault-v1".toByteArray(Charsets.US_ASCII)

    fun export(
        items: List<VaultItem>,
        passphrase: String,
        random: SecureRandom = SecureRandom(),
        iterations: Int = DEFAULT_ITERATIONS,
    ): String {
        require(passphrase.length >= MIN_PASSPHRASE) { "Пароль експорту має містити щонайменше $MIN_PASSPHRASE символів" }
        require(iterations in MIN_ITERATIONS..MAX_ITERATIONS)
        val salt = ByteArray(16).also(random::nextBytes)
        val iv = ByteArray(12).also(random::nextBytes)
        val plain = Json.stringify(
            linkedMapOf("items" to items.map { linkedMapOf("host" to it.host, "user" to it.username, "pass" to it.password, "time" to it.timeMillis) })
        ).toByteArray(Charsets.UTF_8)
        val cipher = Cipher.getInstance("AES/GCM/NoPadding")
        cipher.init(Cipher.ENCRYPT_MODE, SecretKeySpec(deriveKey(passphrase, salt, iterations), "AES"), GCMParameterSpec(128, iv))
        cipher.updateAAD(AAD)
        val b64 = Base64.getEncoder()
        return Json.stringify(
            linkedMapOf(
                "format" to FORMAT, "v" to VERSION, "kdf" to "PBKDF2-HMAC-SHA256", "iter" to iterations,
                "salt" to b64.encodeToString(salt), "iv" to b64.encodeToString(iv), "ct" to b64.encodeToString(cipher.doFinal(plain)),
            )
        )
    }

    fun import(text: String, passphrase: String): VaultImport {
        if (text.length > MAX_FILE_BYTES) return VaultImport.Invalid("Файл завеликий")
        val o = Json.parseOrNull(text).asObject() ?: return VaultImport.Invalid("Це не файл сховища DMU")
        if (o["format"].asString() != FORMAT) return VaultImport.Invalid("Це не файл сховища DMU")
        if (o["v"].asInt() != VERSION) return VaultImport.Invalid("Непідтримувана версія файлу")
        val iterations = o["iter"].asInt()
        if (iterations !in MIN_ITERATIONS..MAX_ITERATIONS) return VaultImport.Invalid("Некоректні параметри ключа")
        val (salt, iv, ct) = try {
            val d = Base64.getDecoder()
            Triple(d.decode(o["salt"].asString()), d.decode(o["iv"].asString()), d.decode(o["ct"].asString()))
        } catch (_: IllegalArgumentException) {
            return VaultImport.Invalid("Пошкоджений файл")
        }
        if (salt.size != 16 || iv.size != 12 || ct.size < 16) return VaultImport.Invalid("Пошкоджений файл")
        val plain = try {
            val cipher = Cipher.getInstance("AES/GCM/NoPadding")
            cipher.init(Cipher.DECRYPT_MODE, SecretKeySpec(deriveKey(passphrase, salt, iterations), "AES"), GCMParameterSpec(128, iv))
            cipher.updateAAD(AAD)
            cipher.doFinal(ct)
        } catch (_: GeneralSecurityException) {
            return VaultImport.WrongPassphrase // GCM tag mismatch: wrong passphrase or tampered file
        }
        val list = Json.parseOrNull(String(plain, Charsets.UTF_8)).asObject()?.get("items").asList()
            ?: return VaultImport.Invalid("Порожній або пошкоджений вміст")
        if (list.size > MAX_ITEMS) return VaultImport.Invalid("Забагато записів")
        return VaultImport.Ok(list.mapNotNull { item ->
            val e = item.asObject() ?: return@mapNotNull null
            val host = UrlUtils.normalizeHost(e["host"].asString())
            if (host.isEmpty()) null else VaultItem(host, e["user"].asString(), e["pass"].asString(), e["time"].asLong())
        })
    }

    private fun deriveKey(passphrase: String, salt: ByteArray, iterations: Int): ByteArray {
        val spec = PBEKeySpec(passphrase.toCharArray(), salt, iterations, 256)
        try {
            return SecretKeyFactory.getInstance("PBKDF2WithHmacSHA256").generateSecret(spec).encoded
        } finally {
            spec.clearPassword()
        }
    }
}
