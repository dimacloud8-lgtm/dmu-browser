package com.dmmstudio.dmu.core

import kotlin.math.ln

class AuditEntry(val id: Long, val host: String, val username: String, val password: String, val timeMillis: Long)

enum class Strength { VeryWeak, Weak, Fair, Strong, VeryStrong }

class AuditReport(
    val reused: List<List<AuditEntry>>,
    val weak: List<AuditEntry>,
    val old: List<AuditEntry>,
    val empty: List<AuditEntry>,
) {
    val issueCount: Int get() = reused.sumOf { it.size } + weak.size + old.size + empty.size
}

/** Offline password hygiene checks: reuse across sites, weak, empty and long-unchanged passwords. */
object PasswordAudit {
    private val common = setOf(
        "password", "passw0rd", "123456", "1234567", "12345678", "123456789", "1234567890", "qwerty", "qwerty123",
        "qwertyuiop", "111111", "000000", "abc123", "iloveyou", "admin", "admin123", "welcome", "letmein", "monkey",
        "dragon", "football", "login", "master", "sunshine", "princess", "shadow", "trustno1", "654321", "password1",
        "pass1234", "zaq12wsx", "1q2w3e4r", "1qaz2wsx", "qazwsx", "asdfgh", "asdfghjkl", "zxcvbnm", "123123", "121212",
        "ukraine", "slavaukraini", "parol", "пароль", "йцукен",
    )
    private val sequences = listOf("0123456789", "abcdefghijklmnopqrstuvwxyz", "qwertyuiop", "asdfghjkl", "zxcvbnm")

    fun strength(password: String): Strength {
        if (password.isEmpty()) return Strength.VeryWeak
        val lower = password.lowercase()
        if (lower in common || password.toSet().size == 1) return Strength.VeryWeak
        var pool = 0
        if (password.any { it.isLowerCase() }) pool += 26
        if (password.any { it.isUpperCase() }) pool += 26
        if (password.any { it.isDigit() }) pool += 10
        if (password.any { !it.isLetterOrDigit() }) pool += 33
        var bits = password.length * ln(pool.coerceAtLeast(2).toDouble()) / ln(2.0)
        if (sequences.any { seq -> hasRun(lower, seq) || hasRun(lower, seq.reversed()) }) bits -= 18
        if (common.any { it.length >= 5 && lower.contains(it) }) bits -= 18
        if (Regex("(.)\\1{2,}").containsMatchIn(password)) bits -= 8
        return when {
            bits < 28 -> Strength.VeryWeak
            bits < 40 -> Strength.Weak
            bits < 60 -> Strength.Fair
            bits < 80 -> Strength.Strong
            else -> Strength.VeryStrong
        }
    }

    private fun hasRun(text: String, sequence: String, length: Int = 4): Boolean =
        (0..sequence.length - length).any { text.contains(sequence.substring(it, it + length)) }

    fun audit(entries: List<AuditEntry>, now: Long, oldDays: Int = 365): AuditReport {
        val reused = entries.filter { it.password.isNotEmpty() }
            .groupBy { it.password }.values
            .filter { group -> group.map { it.host }.distinct().size > 1 }
            .map { group -> group.sortedBy { it.host } }
            .sortedByDescending { it.size }
        val weak = entries.filter { it.password.isNotEmpty() && strength(it.password) <= Strength.Weak }
        val old = entries.filter { it.timeMillis in 1 until now - oldDays * PermissionLedger.DAY_MS }
        return AuditReport(reused, weak, old, entries.filter { it.password.isEmpty() })
    }
}
