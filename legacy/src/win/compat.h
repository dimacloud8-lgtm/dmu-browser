#pragma once
// Шар сумісності між CEF 109 (Windows 7/8.1) і CEF 49 (Windows XP).
#include <windows.h>
#include <string>
#include "include/cef_browser.h"
#include "include/cef_client.h"
#include "include/cef_parser.h"
#include "include/cef_version.h"

#if CHROME_VERSION_MAJOR >= 100
#define DMU_CEF_MODERN 1
#else
#define DMU_CEF_MODERN 0
#endif

#define DMU_WSTR2(x) L## #x
#define DMU_WSTR(x) DMU_WSTR2(x)

namespace dmu {

// CefWindowInfo у CEF 109 не копіюється, тому заповнюємо через вихідний параметр.
inline void SetChildWindowInfo(CefWindowInfo& info, HWND parent, const RECT& r) {
#if DMU_CEF_MODERN
  info.SetAsChild(parent, CefRect(r.left, r.top, r.right - r.left, r.bottom - r.top));
#else
  info.SetAsChild(parent, r);
#endif
}

// Пошук на сторінці: у CEF 109 параметр identifier прибрано.
inline void FindCompat(CefRefPtr<CefBrowserHost> host, int id, const CefString& text, bool forward, bool matchCase,
                       bool findNext) {
#if DMU_CEF_MODERN
  (void)id;
  host->Find(text, forward, matchCase, findNext);
#else
  host->Find(id, text, forward, matchCase, findNext);
#endif
}

inline CefRefPtr<CefBrowser> CreateBrowserCompat(const CefWindowInfo& wi, CefRefPtr<CefClient> client,
                                                 const CefString& url, const CefBrowserSettings& bs) {
#if DMU_CEF_MODERN
  return CefBrowserHost::CreateBrowserSync(wi, client, url, bs, nullptr, nullptr);
#else
  return CefBrowserHost::CreateBrowserSync(wi, client, url, bs, nullptr);
#endif
}

// Показ HTML у кадрі. У CEF 109 CefFrame::LoadString прибрано — використовуємо data:-адресу.
inline void LoadHtmlCompat(CefRefPtr<CefFrame> frame, const std::string& html, const CefString& url) {
#if DMU_CEF_MODERN
  (void)url;
  frame->LoadURL(CefString("data:text/html;charset=utf-8," + CefURIEncode(CefString(html), false).ToString()));
#else
  frame->LoadString(CefString(html), url);  // windows.h перейменовує метод у LoadStringW — так само й у заголовку CEF
#endif
}

}  // namespace dmu
