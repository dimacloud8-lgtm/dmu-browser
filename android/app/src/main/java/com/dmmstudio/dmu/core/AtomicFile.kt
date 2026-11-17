package com.dmmstudio.dmu.core

import java.io.File
import java.io.IOException

/** Crash-safe text persistence: write to a temp file, then atomically replace the target. */
object AtomicFile {
    fun read(file: File, maxBytes: Long = 8L * 1024 * 1024): String? = try {
        if (file.isFile && file.length() <= maxBytes) file.readText(Charsets.UTF_8) else null
    } catch (_: IOException) {
        null
    }

    fun write(file: File, text: String): Boolean = try {
        file.parentFile?.mkdirs()
        val temp = File(file.parentFile, file.name + ".tmp")
        temp.writeText(text, Charsets.UTF_8)
        java.nio.file.Files.move(
            temp.toPath(), file.toPath(),
            java.nio.file.StandardCopyOption.REPLACE_EXISTING,
            java.nio.file.StandardCopyOption.ATOMIC_MOVE,
        )
        true
    } catch (_: Exception) {
        false
    }
}
