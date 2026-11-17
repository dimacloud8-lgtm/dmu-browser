package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asList
import com.dmmstudio.dmu.core.Json.asObject

/**
 * Enterprise policy. Optional values override (and lock) user settings;
 * boolean `allow*` flags default to permissive.
 * On Android it is delivered through managed configuration (key `policy_json`).
 */
data class Policy(
    val homepage: String? = null,
    val searchEngine: String? = null,
    val httpsOnly: Boolean? = null,
    val clearDataOnExit: Boolean? = null,
    val allowTor: Boolean = true,
    val allowPrivateTabs: Boolean = true,
    val allowPasswordSaving: Boolean = true,
    val allowDownloads: Boolean = true,
    val allowFilterImport: Boolean = true,
    val allowHistory: Boolean = true,
    val blockedDomains: Set<String> = emptySet(),
    val allowOnlyDomains: Set<String> = emptySet(),
) {
    val isRestrictedNavigation: Boolean get() = allowOnlyDomains.isNotEmpty()

    sealed interface Result {
        data class Ok(val policy: Policy) : Result
        data class Invalid(val message: String) : Result
    }

    companion object {
        const val MAX_BYTES = 1024 * 1024
        val NONE = Policy()

        fun parse(json: String): Result {
            if (json.length > MAX_BYTES) return Result.Invalid("Політика завелика.")
            val root = try {
                Json.parse(json).asObject() ?: return Result.Invalid("Корінь політики має бути об'єктом")
            } catch (e: Json.ParseException) {
                return Result.Invalid("Некоректний JSON: ${e.message}")
            }

            fun bool(key: String, default: Boolean): Boolean? {
                if (!root.containsKey(key)) return default
                return root[key] as? Boolean
            }

            fun optBool(key: String): Pair<Boolean, Boolean?> {
                if (!root.containsKey(key)) return true to null
                val v = root[key] as? Boolean ?: return false to null
                return true to v
            }

            fun domains(key: String): Set<String>? {
                if (!root.containsKey(key)) return emptySet()
                val list = root[key].asList() ?: return null
                val out = HashSet<String>()
                for (item in list) {
                    val host = UrlUtils.normalizeHost(item as? String ?: return null)
                    if (host.isEmpty()) return null
                    out += host
                }
                return out
            }

            val homepage = if (root.containsKey("homepage")) {
                val url = (root["homepage"] as? String)?.let(ParsedUrl::parse)
                if (url == null || !url.isHttp || url.host.isEmpty()) {
                    return Result.Invalid("«homepage» має бути http(s) URL")
                }
                root["homepage"] as String
            } else null

            val engine = if (root.containsKey("searchEngine")) {
                val v = root["searchEngine"] as? String
                if (v == null || !UrlUtils.isValidSearchTemplate(v)) {
                    return Result.Invalid("«searchEngine» має бути https URL з {query}")
                }
                v
            } else null

            val (httpsOk, httpsOnly) = optBool("httpsOnly")
            if (!httpsOk) return Result.Invalid("«httpsOnly» має бути boolean")
            val (clearOk, clear) = optBool("clearDataOnExit")
            if (!clearOk) return Result.Invalid("«clearDataOnExit» має бути boolean")

            val flags = listOf("allowTor", "allowPrivateTabs", "allowPasswordSaving", "allowDownloads",
                "allowFilterImport", "allowHistory")
            val values = HashMap<String, Boolean>()
            for (key in flags) {
                values[key] = bool(key, true) ?: return Result.Invalid("«$key» має бути boolean")
            }
            val blocked = domains("blockedDomains") ?: return Result.Invalid("«blockedDomains» має бути масивом коректних доменів")
            val allowOnly = domains("allowOnlyDomains") ?: return Result.Invalid("«allowOnlyDomains» має бути масивом коректних доменів")

            return Result.Ok(
                Policy(
                    homepage = homepage, searchEngine = engine, httpsOnly = httpsOnly, clearDataOnExit = clear,
                    allowTor = values.getValue("allowTor"),
                    allowPrivateTabs = values.getValue("allowPrivateTabs"),
                    allowPasswordSaving = values.getValue("allowPasswordSaving"),
                    allowDownloads = values.getValue("allowDownloads"),
                    allowFilterImport = values.getValue("allowFilterImport"),
                    allowHistory = values.getValue("allowHistory"),
                    blockedDomains = blocked, allowOnlyDomains = allowOnly,
                )
            )
        }
    }
}

/** Main-frame navigation decision (blocked list + optional allow-list). */
fun Policy.isNavigationAllowed(url: String): Boolean {
    val parsed = ParsedUrl.parse(url) ?: return true
    if (!parsed.isHttp) return true // scheme rules are enforced elsewhere
    val host = UrlUtils.normalizeHost(parsed.host)
    if (UrlUtils.hostInSet(host, blockedDomains)) return false
    return allowOnlyDomains.isEmpty() || UrlUtils.hostInSet(host, allowOnlyDomains)
}
