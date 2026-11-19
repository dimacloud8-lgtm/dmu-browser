package com.dmmstudio.dmu.core

enum class Grade { A, B, C, D, F }

class SiteSignals(
    val secure: Boolean,
    val trackersBlocked: Int = 0,
    val adsBlocked: Int = 0,
    val thirdPartyHosts: Int = 0,
    val thirdPartyCookies: Int = 0,
    val fingerprintAttempts: Int = 0,
    val sensitivePermissions: Int = 0,
)

class PrivacyScore(val value: Int, val grade: Grade, val reasons: List<String>)

/** Transparent 0-100 score: every deduction is listed in [PrivacyScore.reasons]. */
object PrivacyScoring {
    fun compute(s: SiteSignals): PrivacyScore {
        var score = 100
        val reasons = ArrayList<String>()
        fun deduct(points: Int, reason: String) {
            if (points <= 0) return
            score -= points
            reasons += "−$points: $reason"
        }
        if (!s.secure) deduct(30, "з'єднання без HTTPS")
        deduct(minOf(25, s.thirdPartyHosts * 2), "сторонні домени на сторінці: ${s.thirdPartyHosts}")
        deduct(minOf(10, (s.trackersBlocked + s.adsBlocked) / 2), "спроби трекінгу та реклами (заблоковано): ${s.trackersBlocked + s.adsBlocked}")
        deduct(minOf(20, s.thirdPartyCookies * 4), "сторонні cookie: ${s.thirdPartyCookies}")
        deduct(minOf(10, s.fingerprintAttempts * 3), "спроби fingerprinting: ${s.fingerprintAttempts}")
        deduct(minOf(10, s.sensitivePermissions * 5), "дозволи камери, мікрофона чи геолокації: ${s.sensitivePermissions}")
        val value = score.coerceIn(0, 100)
        val grade = when {
            value >= 90 -> Grade.A
            value >= 75 -> Grade.B
            value >= 60 -> Grade.C
            value >= 40 -> Grade.D
            else -> Grade.F
        }
        return PrivacyScore(value, grade, reasons)
    }
}
