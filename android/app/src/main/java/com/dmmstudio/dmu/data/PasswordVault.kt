package com.dmmstudio.dmu.data

import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import com.dmmstudio.dmu.core.AtomicFile
import com.dmmstudio.dmu.core.Json
import com.dmmstudio.dmu.core.Json.asList
import com.dmmstudio.dmu.core.Json.asLong
import com.dmmstudio.dmu.core.Json.asObject
import com.dmmstudio.dmu.core.Json.asString
import java.io.File
import java.security.KeyStore
import java.security.SecureRandom
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

data class Credential(val id: Long, val host: String, val username: String, val password: String, val timeMillis: Long)

/**
 * Password storage: AES-256-GCM with a non-exportable Android Keystore key. The file holds only IV + ciphertext.
 * Access control (device credential) is enforced by the ViewModel before any call that reveals secrets.
 */
class PasswordVault(private val file: File) {
    private var cache: MutableList<Credential>? = null

    @Synchronized
    fun all(): List<Credential> = load().toList()

    @Synchronized
    fun forHost(host: String): List<Credential> = load().filter { it.host == host }

    @Synchronized
    fun hasHost(host: String): Boolean = load().any { it.host == host }

    @Synchronized
    fun contains(host: String, username: String, password: String): Boolean =
        load().any { it.host == host && it.username == username && it.password == password }

    /** Adds or updates (same host + username) an entry. */
    @Synchronized
    fun save(host: String, username: String, password: String) {
        val list = load()
        val index = list.indexOfFirst { it.host == host && it.username == username }
        val now = System.currentTimeMillis()
        if (index >= 0) list[index] = list[index].copy(password = password, timeMillis = now)
        else list += Credential(now xor RANDOM.nextLong().and(0xFFFF), host, username, password, now)
        persist(list)
    }

    @Synchronized
    fun remove(id: Long) {
        val list = load()
        if (list.removeAll { it.id == id }) persist(list)
    }

    @Synchronized
    fun clear() {
        persist(mutableListOf())
    }

    /** Drops decrypted data from memory (called when the vault locks). */
    @Synchronized
    fun forget() {
        cache = null
    }

    private fun load(): MutableList<Credential> {
        cache?.let { return it }
        val parsed = try {
            val text = AtomicFile.read(file)
            if (text.isNullOrBlank()) mutableListOf() else decode(text)
        } catch (_: Exception) {
            mutableListOf() // unreadable (key lost after a restore): start empty rather than crash
        }
        cache = parsed
        return parsed
    }

    private fun persist(list: MutableList<Credential>) {
        cache = list
        AtomicFile.write(file, encode(list))
    }

    private fun encode(list: List<Credential>): String {
        val json = Json.stringify(list.map {
            linkedMapOf("id" to it.id, "host" to it.host, "user" to it.username, "pass" to it.password, "time" to it.timeMillis)
        })
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.ENCRYPT_MODE, key())
        val encrypted = cipher.doFinal(json.toByteArray(Charsets.UTF_8))
        return Base64.encodeToString(cipher.iv + encrypted, Base64.NO_WRAP)
    }

    private fun decode(text: String): MutableList<Credential> {
        val raw = Base64.decode(text, Base64.NO_WRAP)
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.DECRYPT_MODE, key(), GCMParameterSpec(128, raw, 0, IV_BYTES))
        val json = String(cipher.doFinal(raw, IV_BYTES, raw.size - IV_BYTES), Charsets.UTF_8)
        return Json.parseOrNull(json).asList().orEmpty().mapNotNull { item ->
            val o = item.asObject() ?: return@mapNotNull null
            val host = o["host"].asString()
            if (host.isEmpty()) null
            else Credential(o["id"].asLong(), host, o["user"].asString(), o["pass"].asString(), o["time"].asLong())
        }.toMutableList()
    }

    private fun key(): SecretKey {
        val store = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (store.getKey(ALIAS, null) as? SecretKey)?.let { return it }
        val generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore")
        generator.init(
            KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build()
        )
        return generator.generateKey()
    }

    companion object {
        private const val ALIAS = "dmu_vault_key"
        private const val TRANSFORMATION = "AES/GCM/NoPadding"
        private const val IV_BYTES = 12
        private val RANDOM = SecureRandom()

        private const val LOWER = "abcdefghijkmnopqrstuvwxyz"
        private const val UPPER = "ABCDEFGHJKLMNPQRSTUVWXYZ"
        private const val DIGITS = "23456789"
        private const val SYMBOLS = "!@#\$%^&*-_=+?"

        /** Random password with at least one character of every class. */
        fun generate(length: Int = 20): String {
            val n = length.coerceIn(8, 64)
            val all = LOWER + UPPER + DIGITS + SYMBOLS
            val chars = mutableListOf(LOWER.random(), UPPER.random(), DIGITS.random(), SYMBOLS.random())
            while (chars.size < n) chars += all[RANDOM.nextInt(all.length)]
            chars.shuffle(RANDOM)
            return chars.joinToString("")
        }

        private fun String.random(): Char = this[RANDOM.nextInt(length)]
    }
}
