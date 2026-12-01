#include "win/dmu_client.h"
#include <cstdio>
#include "core/start_page.h"
#include "core/url_utils.h"
#include "win/app_state.h"
#include "win/main_window.h"
#include "win/util.h"

namespace dmu {

namespace {
enum { kMenuOpenLinkInTab = MENU_ID_USER_FIRST + 1, kMenuOpenImageInTab = MENU_ID_USER_FIRST + 2 };
}

// ---- CefDisplayHandler ----
void DmuClient::OnTitleChange(CefRefPtr<CefBrowser> browser, const CefString& title) {
  if (MainWindow* w = MainWindow::Instance()) w->OnTitle(browser->GetIdentifier(), title.ToWString());
}

void DmuClient::OnAddressChange(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, const CefString& url) {
  if (!frame->IsMain()) return;
  if (MainWindow* w = MainWindow::Instance()) w->OnAddress(browser->GetIdentifier(), url.ToString());
}

void DmuClient::OnStatusMessage(CefRefPtr<CefBrowser> browser, const CefString& value) {
  (void)browser;
  if (MainWindow* w = MainWindow::Instance()) w->OnStatus(value.ToWString());
}

// ---- CefLifeSpanHandler ----
#if DMU_CEF_MODERN
bool DmuClient::OnBeforePopup(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                              const CefString& target_url, const CefString& target_frame_name,
                              cef_window_open_disposition_t target_disposition, bool user_gesture,
                              const CefPopupFeatures& popupFeatures, CefWindowInfo& windowInfo,
                              CefRefPtr<CefClient>& client, CefBrowserSettings& settings,
                              CefRefPtr<CefDictionaryValue>& extra_info, bool* no_javascript_access) {
#else
bool DmuClient::OnBeforePopup(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                              const CefString& target_url, const CefString& target_frame_name,
                              cef_window_open_disposition_t target_disposition, bool user_gesture,
                              const CefPopupFeatures& popupFeatures, CefWindowInfo& windowInfo,
                              CefRefPtr<CefClient>& client, CefBrowserSettings& settings,
                              bool* no_javascript_access) {
#endif
  (void)browser; (void)frame; (void)target_frame_name; (void)user_gesture; (void)popupFeatures;
  (void)windowInfo; (void)client; (void)settings; (void)no_javascript_access;
  // Усі спливаючі вікна відкриваються як вкладки (запит у чергу повідомлень — без реентрантності).
  if (MainWindow* w = MainWindow::Instance()) {
    std::string url = target_url.ToString();
    if (!url.empty()) w->PostOpenTab(url, target_disposition != WOD_NEW_BACKGROUND_TAB);
  }
  return true;
}

void DmuClient::OnBeforeClose(CefRefPtr<CefBrowser> browser) {
  if (MainWindow* w = MainWindow::Instance()) w->OnBrowserClosed(browser->GetIdentifier());
}

// ---- CefLoadHandler ----
void DmuClient::OnLoadingStateChange(CefRefPtr<CefBrowser> browser, bool isLoading, bool canGoBack,
                                     bool canGoForward) {
  if (MainWindow* w = MainWindow::Instance())
    w->OnLoadingState(browser->GetIdentifier(), isLoading, canGoBack, canGoForward);
}

void DmuClient::OnLoadError(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, ErrorCode errorCode,
                            const CefString& errorText, const CefString& failedUrl) {
  (void)browser;
  if (errorCode == ERR_ABORTED || !frame->IsMain()) return;
  LoadHtmlCompat(frame, BuildErrorPage(failedUrl.ToString(), errorText.ToString(), static_cast<int>(errorCode)),
                 failedUrl);
}

// ---- CefDownloadHandler ----
void DmuClient::OnBeforeDownload(CefRefPtr<CefBrowser> browser, CefRefPtr<CefDownloadItem> item,
                                 const CefString& suggested_name, CefRefPtr<CefBeforeDownloadCallback> callback) {
  (void)browser; (void)item;
  std::wstring name = SanitizeFileName(suggested_name.ToWString());
  // Небезпечні типи файлів — лише через діалог вибору (користувач бачить ім'я й може скасувати).
  bool dialog = IsDangerousExtension(name);
  std::wstring path = UniquePath(State().downloadsDir, name);
  callback->Continue(path, dialog);
  if (MainWindow* w = MainWindow::Instance()) w->OnStatus(L"Завантаження: " + name);
}

void DmuClient::OnDownloadUpdated(CefRefPtr<CefBrowser> browser, CefRefPtr<CefDownloadItem> item,
                                  CefRefPtr<CefDownloadItemCallback> callback) {
  (void)browser; (void)callback;
  MainWindow* w = MainWindow::Instance();
  if (!w) return;
  if (item->IsComplete()) {
    w->OnStatus(L"Завантажено: " + item->GetFullPath().ToWString());
  } else if (item->IsCanceled()) {
    w->OnStatus(L"Завантаження скасовано");
  } else if (item->IsInProgress() && item->GetPercentComplete() >= 0) {
    wchar_t buf[64];
    swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"Завантаження: %d%%", item->GetPercentComplete());
    w->OnStatus(buf);
  }
}

// ---- CefKeyboardHandler ----
bool DmuClient::OnPreKeyEvent(CefRefPtr<CefBrowser> browser, const CefKeyEvent& event, CefEventHandle os_event,
                              bool* is_keyboard_shortcut) {
  (void)browser; (void)os_event; (void)is_keyboard_shortcut;
  if (event.type != KEYEVENT_RAWKEYDOWN) return false;
  MainWindow* w = MainWindow::Instance();
  if (!w) return false;
  return w->HandleShortcut(event.windows_key_code, (event.modifiers & EVENTFLAG_CONTROL_DOWN) != 0,
                           (event.modifiers & EVENTFLAG_SHIFT_DOWN) != 0, (event.modifiers & EVENTFLAG_ALT_DOWN) != 0);
}

// ---- CefContextMenuHandler ----
void DmuClient::OnBeforeContextMenu(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                    CefRefPtr<CefContextMenuParams> params, CefRefPtr<CefMenuModel> model) {
  (void)browser; (void)frame;
  if (!params->GetLinkUrl().empty()) {
    model->InsertItemAt(0, kMenuOpenLinkInTab, L"Відкрити посилання в новій вкладці");
    model->InsertSeparatorAt(1);
  }
  if (params->GetMediaType() == CM_MEDIATYPE_IMAGE && !params->GetSourceUrl().empty())
    model->AddItem(kMenuOpenImageInTab, L"Відкрити зображення в новій вкладці");
}

bool DmuClient::OnContextMenuCommand(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
                                     CefRefPtr<CefContextMenuParams> params, int command_id,
                                     EventFlags event_flags) {
  (void)browser; (void)frame; (void)event_flags;
  MainWindow* w = MainWindow::Instance();
  if (!w) return false;
  if (command_id == kMenuOpenLinkInTab) {
    w->PostOpenTab(params->GetLinkUrl().ToString(), true);
    return true;
  }
  if (command_id == kMenuOpenImageInTab) {
    w->PostOpenTab(params->GetSourceUrl().ToString(), true);
    return true;
  }
  return false;
}

// ---- CefRequestHandler ----
void DmuClient::OnRenderProcessTerminated(CefRefPtr<CefBrowser> browser, TerminationStatus status) {
  (void)browser; (void)status;
  if (MainWindow* w = MainWindow::Instance()) w->OnStatus(L"Процес вкладки аварійно завершився. Оновіть сторінку (F5).");
}

bool DmuClient::ShouldBlock(CefRefPtr<CefRequest> request) {
  AppState& s = State();
  if (!s.adblock) return false;
  if (request->GetResourceType() == RT_MAIN_FRAME) return false;
  std::string reqHost = HostOf(request->GetURL().ToString());
  std::string pageHost = HostOf(request->GetReferrerURL().ToString());
  if (!s.blocklist.ShouldBlock(reqHost, pageHost)) return false;
  InterlockedIncrement(&s.blocked);
  return true;
}

#if DMU_CEF_MODERN
CefResourceRequestHandler::ReturnValue DmuClient::OnBeforeResourceLoad(CefRefPtr<CefBrowser> browser,
                                                                      CefRefPtr<CefFrame> frame,
                                                                      CefRefPtr<CefRequest> request,
                                                                      CefRefPtr<CefCallback> callback) {
#else
CefRequestHandler::ReturnValue DmuClient::OnBeforeResourceLoad(CefRefPtr<CefBrowser> browser,
                                                              CefRefPtr<CefFrame> frame,
                                                              CefRefPtr<CefRequest> request,
                                                              CefRefPtr<CefRequestCallback> callback) {
#endif
  (void)browser; (void)frame; (void)callback;
  return ShouldBlock(request) ? RV_CANCEL : RV_CONTINUE;
}

// ---- CefFindHandler ----
void DmuClient::OnFindResult(CefRefPtr<CefBrowser> browser, int identifier, int count,
                             const CefRect& selectionRect, int activeMatchOrdinal, bool finalUpdate) {
  (void)browser; (void)identifier; (void)selectionRect;
  if (!finalUpdate) return;
  if (MainWindow* w = MainWindow::Instance()) w->OnFindResult(count, activeMatchOrdinal);
}

}  // namespace dmu
