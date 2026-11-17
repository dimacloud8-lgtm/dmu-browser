package com.dmmstudio.dmu.core

/** Built-in interstitial pages (errors, blocked navigation, HTTPS-only fallback). Pure HTML builders. */
object Pages {
    const val ACTION_PREFIX = "dmu-action:"
    const val ACTION_RELOAD = ACTION_PREFIX + "reload"
    const val ACTION_ALLOW_HTTP = ACTION_PREFIX + "allow-http/"

    data class Action(val label: String, val href: String, val primary: Boolean = false)

    fun page(title: String, message: String, detail: String = "", actions: List<Action> = emptyList()): String {
        val buttons = actions.joinToString("") {
            "<a class=\"btn${if (it.primary) " primary" else ""}\" href=\"${Reader.escape(it.href)}\">${Reader.escape(it.label)}</a>"
        }
        return """<!doctype html><html lang="uk"><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>${Reader.escape(title)}</title>
<style>
:root{color-scheme:light dark;--bg:#fff;--fg:#1b1d21;--muted:#6b7280;--accent:#2f6df6}
@media(prefers-color-scheme:dark){:root{--bg:#16181c;--fg:#e1e3e6;--muted:#8c9199}}
body{margin:0;padding:28px 22px;background:var(--bg);color:var(--fg);font:16px/1.5 system-ui,sans-serif}
main{max-width:520px;margin:12vh auto 0}
h1{font-size:1.4em;margin:0 0 .6em}p{margin:.4em 0}.detail{color:var(--muted);font-size:.9em;overflow-wrap:anywhere}
.btn{display:inline-block;margin:18px 10px 0 0;padding:10px 16px;border:1px solid var(--muted);border-radius:8px;color:var(--fg);text-decoration:none}
.btn.primary{background:var(--accent);border-color:var(--accent);color:#fff}
</style><main><h1>${Reader.escape(title)}</h1><p>${Reader.escape(message)}</p>
${if (detail.isEmpty()) "" else "<p class=\"detail\">${Reader.escape(detail)}</p>"}$buttons</main></html>"""
    }

    fun error(description: String, url: String): String =
        page("Сторінку не вдалося відкрити", description, url, listOf(Action("Повторити", ACTION_RELOAD, true)))

    fun insecureConnection(url: String): String =
        page(
            "Небезпечне з'єднання",
            "Сертифікат сайту недійсний, тому DMU не відкриває сторінку, щоб захистити ваші дані.",
            url,
        )

    fun blockedByPolicy(url: String): String =
        page("Заборонено політикою організації", "Цей сайт заблоковано адміністратором.", url)

    fun blockedByFilter(url: String): String =
        page("Заблоковано блокувальником", "Адресу внесено до списку трекерів і реклами.", url)

    fun policyInvalid(message: String): String =
        page("Політику організації пошкоджено", "Перегляд вебсторінок вимкнено, доки адміністратор не виправить політику.", message)

    fun httpsOnlyFailed(host: String, token: String): String =
        page(
            "Сайт не підтримує HTTPS",
            "Не вдалося встановити захищене з'єднання з $host. Відкриття через HTTP дозволяє іншим бачити й змінювати дані.",
            host,
            listOf(Action("Продовжити через HTTP (небезпечно)", ACTION_ALLOW_HTTP + token)),
        )
}
