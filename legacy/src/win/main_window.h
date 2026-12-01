#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include "include/cef_client.h"

namespace dmu {

// Головне вікно: вкладки (SysTabControl32), панель інструментів, адресний рядок, пошук на сторінці,
// рядок стану. Усі методи викликаються з UI-потоку CEF (він же головний потік).
class MainWindow {
 public:
  static MainWindow* Instance();
  static bool Create(HINSTANCE inst, int showCmd, CefRefPtr<CefClient> client,
                     const std::vector<std::string>& extraUrls);

  // Зворотні виклики обробників CEF
  void OnTitle(int browserId, const std::wstring& title);
  void OnAddress(int browserId, const std::string& url);
  void OnStatus(const std::wstring& text);
  void OnLoadingState(int browserId, bool loading, bool canBack, bool canFwd);
  void OnBrowserClosed(int browserId);
  void OnFindResult(int count, int ordinal);
  // Безпечно викликати з будь-якого обробника: відкриття вкладки відбувається через чергу повідомлень.
  void PostOpenTab(const std::string& url, bool activate);
  // Гарячі клавіші; true — клавішу оброблено (не передавати сторінці).
  bool HandleShortcut(int vk, bool ctrl, bool shift, bool alt);

 private:
  struct Tab {
    int id;
    CefRefPtr<CefBrowser> browser;
    std::wstring title;
    std::string url;
    bool loading, canBack, canFwd;
    Tab() : id(0), loading(false), canBack(false), canFwd(false) {}
  };

  MainWindow() {}
  static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK EditProc(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK TabProc(HWND, UINT, WPARAM, LPARAM);
  LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);

  bool Init(HINSTANCE inst, int showCmd, CefRefPtr<CefClient> client, const std::vector<std::string>& extra);
  void CreateControls();
  void Layout();
  RECT BrowserRect() const;
  int S(int v) const;
  Tab* Active();
  int IndexOf(int browserId) const;
  void OpenTab(const std::string& url, bool activate);
  void CloseTab(int index);
  void SwitchTo(int index);
  void PositionBrowser(Tab& t, bool show);
  void Navigate(const std::string& url);
  void NavigateFromAddress();
  void UpdateToolbar();
  void UpdateTabText(int index);
  void UpdateWindowTitle();
  void SetAddressText(const std::string& url);
  void UpdateStatusParts();
  void SetStatusPart(int part, const std::wstring& text);
  void ShowMainMenu();
  void OnCommand(int id);
  void ShowFindBar(bool show);
  void DoFind(bool forward, bool next);
  void Zoom(int dir);
  void ToggleBookmark();
  void SaveSession();
  void SaveWindowPlacement();
  void ClearBrowsingData();
  void ShowAbout();
  std::string ResolveUrl(const std::string& url) const;

  HWND hwnd_ = NULL;
  HWND tab_ = NULL, btnBack_ = NULL, btnFwd_ = NULL, btnReload_ = NULL, btnHome_ = NULL, addr_ = NULL;
  HWND btnNew_ = NULL, btnClose_ = NULL, btnMenu_ = NULL, status_ = NULL;
  HWND findEdit_ = NULL, findPrev_ = NULL, findNext_ = NULL, findClose_ = NULL, findCount_ = NULL;
  HFONT font_ = NULL;
  int dpi_ = 96;
  bool findVisible_ = false;
  bool closing_ = false;
  int findId_ = 0;
  int cur_ = -1;
  int historyDirty_ = 0;
  CefRefPtr<CefClient> client_;
  std::vector<Tab> tabs_;
  std::vector<int> pending_;
};

}  // namespace dmu
