package com.dmmstudio.dmu.data

import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import com.dmmstudio.dmu.core.AtomicFile
import java.io.File
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

/** Секрет користувача (API-ключ, парольна фраза синхронізації): AES-256-GCM, ключ шифрування не експортується з Android Keystore; у файлі лише IV + шифротекст. */
class AiKeyStore(private val file: File, private val alias: String = "dmu_ai_key") {
    @Volatile private var cache: String? = null

    @Synchronized
    fun get(): String? {
        cache?.let { return it }
        val text = AtomicFile.read(file)?.takeIf { it.isNotBlank() } ?: return null
        return try {
            val raw = Base64.decode(text, Base64.NO_WRAP)
            val cipher = Cipher.getInstance(TRANSFORMATION)
            cipher.init(Cipher.DECRYPT_MODE, key(), GCMParameterSpec(128, raw, 0, IV_BYTES))
            String(cipher.doFinal(raw, IV_BYTES, raw.size - IV_BYTES), Charsets.UTF_8).also { cache = it }
        } catch (_: Exception) {
            null   // ключ Keystore втрачено (наприклад, після відновлення з копії): користувач введе ключ знову
        }
    }

    val has: Boolean get() = get() != null

    @Synchronized
    fun set(value: String) {
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.ENCRYPT_MODE, key())
        val encrypted = cipher.doFinal(value.toByteArray(Charsets.UTF_8))
        AtomicFile.write(file, Base64.encodeToString(cipher.iv + encrypted, Base64.NO_WRAP))
        cache = value
    }

    @Synchronized
    fun clear() {
        cache = null
        file.delete()
    }

    private fun key(): SecretKey {
        val store = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (store.getKey(alias, null) as? SecretKey)?.let { return it }
        val generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore")
        generator.init(
            KeyGenParameterSpec.Builder(alias, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build()
        )
        return generator.generateKey()
    }

    private companion object {
        const val TRANSFORMATION = "AES/GCM/NoPadding"
        const val IV_BYTES = 12
    }
}
