package com.dmmstudio.dmu.core

object FileUtils {
    private const val MAX_NAME_LENGTH = 180
    private val illegal = Regex("[<>:\"/\\\\|?*\\u0000-\\u001F]")
    private val reserved = Regex("^(?:CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])$", RegexOption.IGNORE_CASE)
    private val dangerous = setOf(
        "exe", "msi", "bat", "cmd", "com", "scr", "pif", "ps1", "psm1", "vbs", "vbe", "js", "jse",
        "wsf", "wsh", "hta", "jar", "lnk", "reg", "dll", "cpl", "msc", "msp", "appx", "msix",
        "apk", "apks", "xapk", "aab", "dex", "sh", "appimage", "iso",
    )

    private fun suffixOf(name: String): String {
        val dot = name.lastIndexOf('.')
        return if (dot <= 0 || dot == name.lastIndex) "" else name.substring(dot + 1)
    }

    /** Keeps only the last path component and strips characters that are illegal on common file systems. */
    fun sanitizeFileName(name: String): String {
        var value = name.substringAfterLast('/').substringAfterLast('\\')
        value = value.replace(illegal, "_").trim()
        value = value.trimEnd('.').trim()
        if (value.isEmpty() || value == "..") return "download"

        val suffix = suffixOf(value)
        var base = if (suffix.isEmpty()) value else value.substring(0, value.length - suffix.length - 1)
        if (reserved.matches(base)) base = "_$base"

        val budget = MAX_NAME_LENGTH - if (suffix.isEmpty()) 0 else suffix.length + 1
        base = base.take(maxOf(1, budget)).ifEmpty { "download" }
        return if (suffix.isEmpty()) base else "$base.${suffix.take(32)}"
    }

    /** "name (1).ext" style name not accepted by [exists]. */
    fun uniqueFileName(fileName: String, exists: (String) -> Boolean): String {
        if (!exists(fileName)) return fileName
        val suffix = suffixOf(fileName)
        val base = if (suffix.isEmpty()) fileName else fileName.substring(0, fileName.length - suffix.length - 1)
        val ext = if (suffix.isEmpty()) "" else ".$suffix"
        for (index in 1 until 10_000) {
            val candidate = "$base ($index)$ext"
            if (!exists(candidate)) return candidate
        }
        return fileName
    }

    fun isDangerousFileName(fileName: String): Boolean = suffixOf(fileName).lowercase() in dangerous
}
