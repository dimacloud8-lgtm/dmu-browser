#include "core/start_page.h"
#include "core/text_utils.h"
#include <cstdio>

namespace dmu {
namespace {
const char* kStyle =
    "<style>body{font-family:Tahoma,Arial,sans-serif;background:#f4f6f8;color:#222;margin:0;padding:0}"
    ".w{max-width:760px;margin:0 auto;padding:40px 20px}h1{font-weight:normal;color:#1a5fb4}"
    "input.q{width:100%;box-sizing:border-box;padding:12px;font-size:16px;border:1px solid #9aa;border-radius:4px}"
    ".g{margin-top:24px}.g a{display:inline-block;margin:0 8px 8px 0;padding:8px 12px;background:#fff;"
    "border:1px solid #cdd;border-radius:4px;color:#1a5fb4;text-decoration:none;max-width:220px;overflow:hidden;"
    "text-overflow:ellipsis;white-space:nowrap;vertical-align:top}.n{margin-top:32px;font-size:12px;color:#665;"
    "background:#fff8dc;border:1px solid #e6d9a8;padding:8px 12px;border-radius:4px}</style>";
}  // namespace

std::string BuildStartPage(const EntryList& bookmarks, const std::string& searchTemplate,
                           const std::string& engineNote) {
  std::string h = "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>DMU Legacy</title>";
  h += kStyle;
  h += "</head><body><div class=\"w\"><h1>DMU Legacy</h1>";
  h += "<form id=\"f\"><input class=\"q\" id=\"q\" type=\"text\" autofocus placeholder=\"Пошук або адреса\"></form>";
  h += "<div class=\"g\">";
  size_t n = bookmarks.size() < 24 ? bookmarks.size() : 24;
  for (size_t i = 0; i < n; ++i) {
    const Entry& e = bookmarks.at(i);
    h += "<a href=\"" + EscapeHtml(e.url) + "\" title=\"" + EscapeHtml(e.url) + "\">" +
         EscapeHtml(TruncateUtf8(e.title, 28)) + "</a>";
  }
  h += "</div><div class=\"n\">" + EscapeHtml(engineNote) + "</div></div>";
  h += "<script>var T='" + EscapeJs(searchTemplate) + "';";
  h += "document.getElementById('f').onsubmit=function(){var v=document.getElementById('q').value;"
       "if(!v)return false;var u=/^[a-z]+:\\/\\//i.test(v)?v:(/^[^\\s]+\\.[^\\s]+$/.test(v)?'http://'+v:"
       "T.replace('%s',encodeURIComponent(v)));location.href=u;return false;};</script></body></html>";
  return h;
}

std::string BuildErrorPage(const std::string& failedUrl, const std::string& errorText, int errorCode) {
  char code[16];
  snprintf(code, sizeof(code), "%d", errorCode);
  std::string h = "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Помилка завантаження</title>";
  h += kStyle;
  h += "</head><body><div class=\"w\"><h1>Не вдалося відкрити сторінку</h1><p><b>" + EscapeHtml(failedUrl) +
       "</b></p><p>" + EscapeHtml(errorText) + " (код " + code + ")</p>";
  if (errorCode <= -200 && errorCode >= -299) {
    h += "<div class=\"n\">Помилка сертифіката. На старих версіях Windows відсутні сучасні кореневі сертифікати "
         "(наприклад, ISRG Root X1 від Let's Encrypt) та неправильна дата/час також призводять до цієї помилки. "
         "Встановіть кореневі сертифікати (скрипт scripts\\Install-Roots.cmd) і перевірте годинник.</div>";
  } else if (errorCode == -105 || errorCode == -106 || errorCode == -118 || errorCode == -109) {
    h += "<div class=\"n\">Перевірте підключення до мережі та адресу сайту.</div>";
  }
  h += "<p><a href=\"" + EscapeHtml(failedUrl) + "\">Спробувати ще раз</a></p></div></body></html>";
  return h;
}

}  // namespace dmu
