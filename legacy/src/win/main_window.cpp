#include "win/main_window.h"
#include <shellapi.h>
#include <cmath>
#include <cstdio>
#include "core/text_utils.h"
#include "core/url_utils.h"
#include "win/app_state.h"
#include "win/compat.h"
#include "win/util.h"
#include "include/cef_cookie.h"
#include "include/cef_app.h"

#ifndef DMU_VERSION_STR
#define DMU_VERSION_STR "dev"
#endif

namespace dmu {
namespace {

MainWindow* g_instance = NULL;
const wchar_t kClassName[] = L"DmuLegacyMainWindow";

enum Ids {
  IDC_TABS = 100, IDC_BACK, IDC_FWD, IDC_RELOAD, IDC_HOME, IDC_ADDR, IDC_NEWTAB, IDC_CLOSE, IDC_MENU, IDC_STATUS,
  IDC_FIND_EDIT, IDC_FIND_PREV, IDC_FIND_NEXT, IDC_FIND_CLOSE, IDC_FIND_COUNT,
  IDM_NEWTAB = 200, IDM_CLOSETAB, IDM_BACK, IDM_FORWARD, IDM_RELOAD, IDM_RELOAD_HARD, IDM_HOME, IDM_FOCUS_ADDR,
  IDM_ADDR_GO, IDM_ADDR_ESC, IDM_FIND, IDM_FIND_NEXT, IDM_FIND_PREV, IDM_FIND_CLOSE, IDM_BOOKMARK_ADD, IDM_PRINT,
  IDM_ZOOM_IN, IDM_ZOOM_OUT, IDM_ZOOM_RESET, IDM_NEXT_TAB, IDM_PREV_TAB, IDM_DOWNLOADS, IDM_ADBLOCK, IDM_CLEAR_DATA,
  IDM_OPEN_SETTINGS, IDM_OPEN_FILTERS, IDM_ABOUT, IDM_EXIT,
  IDM_TAB_BASE = 1000,   // +0..9
  IDM_BM_BASE = 2000,    // +0..49
  IDM_HIST_BASE = 3000   // +0..49
};

const UINT WM_APP_OPENTAB = WM_APP + 1;
const UINT WM_APP_CLOSETAB = WM_APP + 2;
const UINT_PTR kTimerClose = 1, kTimerStats = 2;

struct OpenReq { std::string url; bool activate; };

std::wstring Ellipsize(const std::wstring& s, size_t n) {
  return s.size() <= n ? s : s.substr(0, n) + L"...";
}

std::wstring MenuLabel(const std::string& utf8, size_t n) {
  std::wstring in = Ellipsize(Widen(utf8), n), out;
  for (size_t i = 0; i < in.size(); ++i) {
    out += in[i];
    if (in[i] == L'&') out += L'&';
  }
  return out;
}

HWND MakeChild(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, DWORD ex, int id, HFONT font) {
  HWND h = CreateWindowExW(ex, cls, text, WS_CHILD | style, 0, 0, 10, 10, parent,
                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(NULL), NULL);
  if (h && font) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
  return h;
}

}  // namespace

MainWindow* MainWindow::Instance() { return g_instance; }

bool MainWindow::Create(HINSTANCE inst, int showCmd, CefRefPtr<CefClient> client,
                        const std::vector<std::string>& extraUrls) {
  MainWindow* w = new MainWindow();
  g_instance = w;
  if (!w->Init(inst, showCmd, client, extraUrls)) {
    g_instance = NULL;
    delete w;
    return false;
  }
  return true;
}

int MainWindow::S(int v) const { return MulDiv(v, dpi_, 96); }

bool MainWindow::Init(HINSTANCE inst, int showCmd, CefRefPtr<CefClient> client,
                      const std::vector<std::string>& extra) {
  client_ = client;
  HDC dc = GetDC(NULL);
  dpi_ = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
  if (dc) ReleaseDC(NULL, dc);
  if (dpi_ < 96) dpi_ = 96;

  INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_TAB_CLASSES | ICC_BAR_CLASSES};
  InitCommonControlsEx(&icc);

  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = WndProc;
  wc.hInstance = inst;
  wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
  wc.hIconSm = wc.hIcon;
  wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
  wc.lpszClassName = kClassName;
  if (!RegisterClassExW(&wc)) return false;

  Config& cfg = State().config;
  int w = cfg.GetInt("win_w", 1100), h = cfg.GetInt("win_h", 720);
  int maxW = GetSystemMetrics(SM_CXSCREEN), maxH = GetSystemMetrics(SM_CYSCREEN);
  if (w < 480 || w > maxW) w = maxW * 4 / 5;
  if (h < 320 || h > maxH) h = maxH * 4 / 5;

  hwnd_ = CreateWindowExW(0, kClassName, L"DMU Legacy", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT,
                          CW_USEDEFAULT, w, h, NULL, NULL, inst, this);
  if (!hwnd_) return false;

  // Вкладки: сесія → домашня сторінка; додаткові адреси з командного рядка
  std::vector<std::string> urls;
  int active = 0;
  std::string sessionText;
  bool restored = false;
  if (!State().privateMode && cfg.GetBool("restore_session", true) &&
      ReadFileUtf8(PathInData(L"session.txt"), &sessionText))
    restored = ParseSession(sessionText, &urls, &active);
  if (!restored) {
    urls.clear();
    urls.push_back(State().homepage);
    active = 0;
  }
  for (size_t i = 0; i < urls.size(); ++i) OpenTab(urls[i], false);
  SwitchTo(active);
  for (size_t i = 0; i < extra.size(); ++i) OpenTab(extra[i], true);

  ShowWindow(hwnd_, cfg.GetBool("win_max", false) ? SW_SHOWMAXIMIZED : showCmd);
  UpdateWindow(hwnd_);
  SetTimer(hwnd_, kTimerStats, 1500, NULL);

  if (!cfg.GetBool("warned", false)) {
    MessageBoxW(hwnd_,
                L"Цей браузер працює на застарілому рушії Chromium для старих версій Windows. Він не отримує "
                L"виправлень безпеки, тому не вводьте паролі та дані банківських карток, а відкривайте лише "
                L"сайти, яким довіряєте.\n\nБлокувальник реклами (меню) зменшує ризик, але не усуває його.",
                L"DMU Legacy — попередження", MB_OK | MB_ICONWARNING);
    cfg.SetBool("warned", true);
    SaveConfig();
  }
  return true;
}

void MainWindow::CreateControls() {
  font_ = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
  tab_ = MakeChild(hwnd_, WC_TABCONTROLW, NULL, WS_VISIBLE | WS_CLIPSIBLINGS | TCS_FOCUSNEVER | TCS_FIXEDWIDTH, 0,
                   IDC_TABS, font_);
  TabCtrl_SetItemSize(tab_, S(170), S(22));
  SetWindowLongPtrW(tab_, GWLP_USERDATA, SetWindowLongPtrW(tab_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(TabProc)));

  btnBack_ = MakeChild(hwnd_, L"BUTTON", L"Назад", WS_VISIBLE | BS_PUSHBUTTON, 0, IDC_BACK, font_);
  btnFwd_ = MakeChild(hwnd_, L"BUTTON", L"Вперед", WS_VISIBLE | BS_PUSHBUTTON, 0, IDC_FWD, font_);
  btnReload_ = MakeChild(hwnd_, L"BUTTON", L"Оновити", WS_VISIBLE | BS_PUSHBUTTON, 0, IDC_RELOAD, font_);
  btnHome_ = MakeChild(hwnd_, L"BUTTON", L"Дім", WS_VISIBLE | BS_PUSHBUTTON, 0, IDC_HOME, font_);
  addr_ = MakeChild(hwnd_, L"EDIT", L"", WS_VISIBLE | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, IDC_ADDR, font_);
  btnNew_ = MakeChild(hwnd_, L"BUTTON", L"+", WS_VISIBLE | BS_PUSHBUTTON, 0, IDC_NEWTAB, font_);
  btnClose_ = MakeChild(hwnd_, L"BUTTON", L"\x00D7", WS_VISIBLE | BS_PUSHBUTTON, 0, IDC_CLOSE, font_);
  btnMenu_ = MakeChild(hwnd_, L"BUTTON", L"Меню", WS_VISIBLE | BS_PUSHBUTTON, 0, IDC_MENU, font_);
  SendMessageW(addr_, EM_SETLIMITTEXT, 2048, 0);
  SetWindowLongPtrW(addr_, GWLP_USERDATA, SetWindowLongPtrW(addr_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(EditProc)));

  findEdit_ = MakeChild(hwnd_, L"EDIT", L"", ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, IDC_FIND_EDIT, font_);
  SendMessageW(findEdit_, EM_SETLIMITTEXT, 200, 0);
  SetWindowLongPtrW(findEdit_, GWLP_USERDATA,
                    SetWindowLongPtrW(findEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(EditProc)));
  findPrev_ = MakeChild(hwnd_, L"BUTTON", L"Попередній", BS_PUSHBUTTON, 0, IDC_FIND_PREV, font_);
  findNext_ = MakeChild(hwnd_, L"BUTTON", L"Наступний", BS_PUSHBUTTON, 0, IDC_FIND_NEXT, font_);
  findClose_ = MakeChild(hwnd_, L"BUTTON", L"Закрити", BS_PUSHBUTTON, 0, IDC_FIND_CLOSE, font_);
  findCount_ = MakeChild(hwnd_, L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE, 0, IDC_FIND_COUNT, font_);

  status_ = CreateWindowExW(0, STATUSCLASSNAMEW, NULL, WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, hwnd_,
                            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUS)), GetModuleHandleW(NULL), NULL);
  if (status_) SendMessageW(status_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
}

RECT MainWindow::BrowserRect() const {
  RECT rc;
  GetClientRect(hwnd_, &rc);
  int top = S(26) + S(30) + (findVisible_ ? S(30) : 0);
  int sh = 0;
  if (status_) {
    RECT sr;
    GetWindowRect(status_, &sr);
    sh = sr.bottom - sr.top;
  }
  RECT r = {0, top, rc.right, rc.bottom - sh};
  if (r.bottom < r.top) r.bottom = r.top;
  return r;
}

void MainWindow::Layout() {
  if (!tab_ || !status_) return;
  RECT rc;
  GetClientRect(hwnd_, &rc);
  int w = rc.right;
  SendMessageW(status_, WM_SIZE, 0, 0);
  UpdateStatusParts();

  int y = 0;
  MoveWindow(tab_, 0, y, w, S(26), TRUE);
  y += S(26);
  int bh = S(30) - S(4), by = y + S(2), x = S(4), bw = S(64);
  MoveWindow(btnBack_, x, by, bw, bh, TRUE); x += bw + S(2);
  MoveWindow(btnFwd_, x, by, bw, bh, TRUE); x += bw + S(2);
  MoveWindow(btnReload_, x, by, bw + S(6), bh, TRUE); x += bw + S(6) + S(2);
  MoveWindow(btnHome_, x, by, S(44), bh, TRUE); x += S(44) + S(6);
  int right = w - S(4);
  MoveWindow(btnMenu_, right - S(60), by, S(60), bh, TRUE); right -= S(60) + S(2);
  MoveWindow(btnClose_, right - S(28), by, S(28), bh, TRUE); right -= S(28) + S(2);
  MoveWindow(btnNew_, right - S(28), by, S(28), bh, TRUE); right -= S(28) + S(6);
  MoveWindow(addr_, x, by, right > x ? right - x : 10, bh, TRUE);
  y += S(30);

  if (findVisible_) {
    int fy = y + S(2), fh = S(30) - S(4), fx = S(4);
    MoveWindow(findEdit_, fx, fy, S(260), fh, TRUE); fx += S(260) + S(4);
    MoveWindow(findPrev_, fx, fy, S(90), fh, TRUE); fx += S(90) + S(2);
    MoveWindow(findNext_, fx, fy, S(90), fh, TRUE); fx += S(90) + S(2);
    MoveWindow(findClose_, fx, fy, S(70), fh, TRUE); fx += S(70) + S(8);
    MoveWindow(findCount_, fx, fy, S(120), fh, TRUE);
  }
  if (Tab* t = Active()) PositionBrowser(*t, true);
}

MainWindow::Tab* MainWindow::Active() {
  return (cur_ >= 0 && cur_ < static_cast<int>(tabs_.size())) ? &tabs_[static_cast<size_t>(cur_)] : NULL;
}

int MainWindow::IndexOf(int id) const {
  for (size_t i = 0; i < tabs_.size(); ++i)
    if (tabs_[i].id == id) return static_cast<int>(i);
  return -1;
}

void MainWindow::PositionBrowser(Tab& t, bool show) {
  HWND hb = t.browser->GetHost()->GetWindowHandle();
  if (!hb) return;
  RECT r = BrowserRect();
  SetWindowPos(hb, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top,
               SWP_NOZORDER | SWP_NOACTIVATE | (show ? SWP_SHOWWINDOW : 0));
}

std::string MainWindow::ResolveUrl(const std::string& url) const {
  if (url == "start") return Narrow(StartPageUrl());
  return url.empty() ? Narrow(StartPageUrl()) : url;
}

// ---------- вкладки ----------
void MainWindow::OpenTab(const std::string& url, bool activate) {
  if (closing_ || !client_) return;
  std::string target = ResolveUrl(url);
  RECT r = BrowserRect();
  CefBrowserSettings bs;
  CefWindowInfo wi;
  SetChildWindowInfo(wi, hwnd_, r);
  CefRefPtr<CefBrowser> b = CreateBrowserCompat(wi, client_, CefString(target), bs);
  if (!b) {
    OnStatus(L"Не вдалося створити вкладку");
    return;
  }
  Tab t;
  t.id = b->GetIdentifier();
  t.browser = b;
  t.url = target;
  tabs_.push_back(t);
  TCITEMW item = {};
  item.mask = TCIF_TEXT;
  item.pszText = const_cast<LPWSTR>(L"Нова вкладка");
  SendMessageW(tab_, TCM_INSERTITEMW, tabs_.size() - 1, reinterpret_cast<LPARAM>(&item));
  if (activate || tabs_.size() == 1) {
    SwitchTo(static_cast<int>(tabs_.size()) - 1);
  } else if (HWND hb = b->GetHost()->GetWindowHandle()) {
    ShowWindow(hb, SW_HIDE);
  }
}

void MainWindow::SwitchTo(int index) {
  if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
  if (Tab* old = Active()) {
    if (cur_ != index)
      if (HWND hb = old->browser->GetHost()->GetWindowHandle()) ShowWindow(hb, SW_HIDE);
  }
  cur_ = index;
  TabCtrl_SetCurSel(tab_, index);
  Tab& t = tabs_[static_cast<size_t>(index)];
  PositionBrowser(t, true);
  UpdateToolbar();
  SetAddressText(t.url);
  UpdateWindowTitle();
  std::string startUrl = Narrow(StartPageUrl());
  if (t.url.empty() || t.url == startUrl) {
    SetFocus(addr_);
    SendMessageW(addr_, EM_SETSEL, 0, -1);
  } else {
    t.browser->GetHost()->SetFocus(true);
  }
}

void MainWindow::CloseTab(int index) {
  if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
  Tab t = tabs_[static_cast<size_t>(index)];
  tabs_.erase(tabs_.begin() + index);
  SendMessageW(tab_, TCM_DELETEITEM, static_cast<WPARAM>(index), 0);
  pending_.push_back(t.id);
  if (HWND hb = t.browser->GetHost()->GetWindowHandle()) ShowWindow(hb, SW_HIDE);
  t.browser->GetHost()->CloseBrowser(true);
  if (tabs_.empty()) {
    cur_ = -1;
    PostMessageW(hwnd_, WM_CLOSE, 0, 0);
    return;
  }
  int next = index < static_cast<int>(tabs_.size()) ? index : static_cast<int>(tabs_.size()) - 1;
  cur_ = -1;
  SwitchTo(next);
}

void MainWindow::OnBrowserClosed(int id) {
  for (size_t i = 0; i < pending_.size(); ++i) {
    if (pending_[i] == id) {
      pending_.erase(pending_.begin() + static_cast<long>(i));
      id = -1;
      break;
    }
  }
  if (id != -1) {  // вкладку закрито зі сторінки (window.close) або збоєм
    int idx = IndexOf(id);
    if (idx >= 0 && !closing_) {
      tabs_.erase(tabs_.begin() + idx);
      SendMessageW(tab_, TCM_DELETEITEM, static_cast<WPARAM>(idx), 0);
      if (tabs_.empty()) {
        cur_ = -1;
        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
      } else {
        cur_ = -1;
        SwitchTo(idx < static_cast<int>(tabs_.size()) ? idx : static_cast<int>(tabs_.size()) - 1);
      }
    }
  }
  if (closing_ && pending_.empty()) DestroyWindow(hwnd_);
}

void MainWindow::PostOpenTab(const std::string& url, bool activate) {
  if (!hwnd_) return;
  OpenReq* req = new OpenReq();
  req->url = url;
  req->activate = activate;
  if (!PostMessageW(hwnd_, WM_APP_OPENTAB, 0, reinterpret_cast<LPARAM>(req))) delete req;
}

// ---------- зворотні виклики CEF ----------
void MainWindow::OnTitle(int id, const std::wstring& title) {
  int i = IndexOf(id);
  if (i < 0) return;
  tabs_[static_cast<size_t>(i)].title = title;
  UpdateTabText(i);
  if (i == cur_) UpdateWindowTitle();
}

void MainWindow::OnAddress(int id, const std::string& url) {
  int i = IndexOf(id);
  if (i < 0) return;
  tabs_[static_cast<size_t>(i)].url = url;
  if (i == cur_ && GetFocus() != addr_) SetAddressText(url);
}

void MainWindow::OnStatus(const std::wstring& text) { SetStatusPart(0, text); }

void MainWindow::OnLoadingState(int id, bool loading, bool canBack, bool canFwd) {
  int i = IndexOf(id);
  if (i < 0) return;
  Tab& t = tabs_[static_cast<size_t>(i)];
  bool wasLoading = t.loading;
  t.loading = loading;
  t.canBack = canBack;
  t.canFwd = canFwd;
  if (i == cur_) UpdateToolbar();
  if (wasLoading && !loading && !State().privateMode && IsHistoryUrl(t.url)) {
    State().history.Add(Narrow(t.title), StripCredentials(t.url), UnixTimeNow(), 3000);
    if (++historyDirty_ >= 25) {
      SaveHistory();
      historyDirty_ = 0;
    }
  }
}

void MainWindow::OnFindResult(int count, int ordinal) {
  wchar_t buf[48];
  if (count <= 0) swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"Не знайдено");
  else swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%d з %d", ordinal, count);
  SetWindowTextW(findCount_, buf);
}

// ---------- оновлення інтерфейсу ----------
void MainWindow::UpdateToolbar() {
  Tab* t = Active();
  EnableWindow(btnBack_, t && t->canBack);
  EnableWindow(btnFwd_, t && t->canFwd);
  SetWindowTextW(btnReload_, t && t->loading ? L"Стоп" : L"Оновити");
}

void MainWindow::UpdateTabText(int index) {
  const Tab& t = tabs_[static_cast<size_t>(index)];
  std::wstring text = t.title.empty() ? L"Нова вкладка" : Ellipsize(t.title, 22);
  TCITEMW item = {};
  item.mask = TCIF_TEXT;
  item.pszText = const_cast<LPWSTR>(text.c_str());
  SendMessageW(tab_, TCM_SETITEMW, static_cast<WPARAM>(index), reinterpret_cast<LPARAM>(&item));
}

void MainWindow::UpdateWindowTitle() {
  Tab* t = Active();
  std::wstring title = (t && !t->title.empty()) ? t->title + L" — DMU Legacy" : L"DMU Legacy";
  SetWindowTextW(hwnd_, title.c_str());
}

void MainWindow::SetAddressText(const std::string& url) {
  bool hidden = url == Narrow(StartPageUrl()) || StartsWith(url, "data:text/html");
  std::string show = hidden ? std::string() : StripCredentials(url);
  SetWindowTextW(addr_, Widen(show).c_str());
}

void MainWindow::UpdateStatusParts() {
  RECT rc;
  GetClientRect(hwnd_, &rc);
  int a = S(260), b = S(140);
  int parts[3] = {rc.right - a - b, rc.right - a, -1};
  if (parts[0] < S(100)) parts[0] = S(100);
  SendMessageW(status_, SB_SETPARTS, 3, reinterpret_cast<LPARAM>(parts));
  SetStatusPart(2, L"Chromium " DMU_WSTR(CHROME_VERSION_MAJOR) L" (застарілий)");
}

void MainWindow::SetStatusPart(int part, const std::wstring& text) {
  if (status_) SendMessageW(status_, SB_SETTEXTW, static_cast<WPARAM>(part), reinterpret_cast<LPARAM>(text.c_str()));
}

// ---------- навігація ----------
void MainWindow::Navigate(const std::string& url) {
  Tab* t = Active();
  if (!t || url.empty()) return;
  t->browser->GetMainFrame()->LoadURL(CefString(ResolveUrl(url)));
}

void MainWindow::NavigateFromAddress() {
  wchar_t buf[2100];
  GetWindowTextW(addr_, buf, sizeof(buf) / sizeof(buf[0]));
  std::string url = NormalizeInput(Narrow(buf), State().searchUrl, State().defaultScheme);
  if (url.empty()) return;
  Navigate(url);
  if (Tab* t = Active()) t->browser->GetHost()->SetFocus(true);
}

void MainWindow::ShowFindBar(bool show) {
  if (findVisible_ == show) {
    if (show) { SetFocus(findEdit_); SendMessageW(findEdit_, EM_SETSEL, 0, -1); }
    return;
  }
  findVisible_ = show;
  int cmd = show ? SW_SHOW : SW_HIDE;
  HWND ctl[] = {findEdit_, findPrev_, findNext_, findClose_, findCount_};
  for (size_t i = 0; i < sizeof(ctl) / sizeof(ctl[0]); ++i) ShowWindow(ctl[i], cmd);
  if (show) {
    SetFocus(findEdit_);
    SendMessageW(findEdit_, EM_SETSEL, 0, -1);
  } else if (Tab* t = Active()) {
    t->browser->GetHost()->StopFinding(true);
    t->browser->GetHost()->SetFocus(true);
    SetWindowTextW(findCount_, L"");
  }
  Layout();
}

void MainWindow::DoFind(bool forward, bool next) {
  Tab* t = Active();
  if (!t) return;
  wchar_t buf[256];
  GetWindowTextW(findEdit_, buf, sizeof(buf) / sizeof(buf[0]));
  if (!buf[0]) {
    t->browser->GetHost()->StopFinding(true);
    SetWindowTextW(findCount_, L"");
    return;
  }
  FindCompat(t->browser->GetHost(), ++findId_, CefString(std::wstring(buf)), forward, false, next);
}

void MainWindow::Zoom(int dir) {
  Tab* t = Active();
  if (!t) return;
  CefRefPtr<CefBrowserHost> host = t->browser->GetHost();
  double z = dir == 0 ? 0.0 : host->GetZoomLevel() + 0.5 * dir;
  if (z < -4.0) z = -4.0;
  if (z > 6.0) z = 6.0;
  host->SetZoomLevel(z);
  wchar_t buf[48];
  swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"Масштаб: %d%%", static_cast<int>(std::pow(1.2, z) * 100.0 + 0.5));
  OnStatus(buf);
}

void MainWindow::ToggleBookmark() {
  Tab* t = Active();
  if (!t || !IsHistoryUrl(t->url)) {
    OnStatus(L"Цю сторінку не можна додати в закладки");
    return;
  }
  AppState& s = State();
  std::string url = StripCredentials(t->url);
  if (s.bookmarks.Contains(url)) {
    s.bookmarks.Remove(url);
    OnStatus(L"Закладку видалено");
  } else {
    s.bookmarks.Add(Narrow(t->title), url, UnixTimeNow(), 2000);
    OnStatus(L"Закладку додано");
  }
  SaveBookmarks();
  SaveStartPage();
}

// ---------- меню ----------
void MainWindow::ShowMainMenu() {
  AppState& s = State();
  HMENU m = CreatePopupMenu();
  AppendMenuW(m, MF_STRING, IDM_NEWTAB, L"Нова вкладка\tCtrl+T");
  AppendMenuW(m, MF_STRING, IDM_CLOSETAB, L"Закрити вкладку\tCtrl+W");
  AppendMenuW(m, MF_SEPARATOR, 0, NULL);

  HMENU bm = CreatePopupMenu();
  AppendMenuW(bm, MF_STRING, IDM_BOOKMARK_ADD, L"Додати/видалити закладку\tCtrl+D");
  if (s.bookmarks.size() > 0) AppendMenuW(bm, MF_SEPARATOR, 0, NULL);
  for (size_t i = 0; i < s.bookmarks.size() && i < 50; ++i)
    AppendMenuW(bm, MF_STRING, static_cast<UINT_PTR>(IDM_BM_BASE + i), MenuLabel(s.bookmarks.at(i).title, 50).c_str());
  AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(bm), L"Закладки");

  HMENU hm = CreatePopupMenu();
  if (s.history.size() == 0) AppendMenuW(hm, MF_STRING | MF_GRAYED, 0, L"(порожньо)");
  for (size_t i = 0; i < s.history.size() && i < 50; ++i)
    AppendMenuW(hm, MF_STRING, static_cast<UINT_PTR>(IDM_HIST_BASE + i), MenuLabel(s.history.at(i).title, 50).c_str());
  AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(hm), L"Історія");

  AppendMenuW(m, MF_STRING, IDM_DOWNLOADS, L"Папка завантажень");
  AppendMenuW(m, MF_SEPARATOR, 0, NULL);
  AppendMenuW(m, MF_STRING, IDM_FIND, L"Пошук на сторінці\tCtrl+F");
  AppendMenuW(m, MF_STRING, IDM_PRINT, L"Друк\tCtrl+P");
  AppendMenuW(m, MF_STRING, IDM_ZOOM_IN, L"Збільшити\tCtrl++");
  AppendMenuW(m, MF_STRING, IDM_ZOOM_OUT, L"Зменшити\tCtrl+-");
  AppendMenuW(m, MF_STRING, IDM_ZOOM_RESET, L"Масштаб 100%\tCtrl+0");
  AppendMenuW(m, MF_SEPARATOR, 0, NULL);
  AppendMenuW(m, MF_STRING | (s.adblock ? MF_CHECKED : 0), IDM_ADBLOCK, L"Блокувальник реклами");
  AppendMenuW(m, MF_STRING, IDM_CLEAR_DATA, L"Очистити історію та cookie...");
  AppendMenuW(m, MF_STRING, IDM_OPEN_FILTERS, L"Папка списків фільтрів");
  AppendMenuW(m, MF_STRING, IDM_OPEN_SETTINGS, L"Налаштування (settings.ini)");
  AppendMenuW(m, MF_SEPARATOR, 0, NULL);
  AppendMenuW(m, MF_STRING, IDM_ABOUT, L"Про програму");
  AppendMenuW(m, MF_STRING, IDM_EXIT, L"Вихід");

  RECT r;
  GetWindowRect(btnMenu_, &r);
  SetForegroundWindow(hwnd_);
  TrackPopupMenu(m, TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_LEFTBUTTON, r.right, r.bottom, 0, hwnd_, NULL);
  PostMessageW(hwnd_, WM_NULL, 0, 0);
  DestroyMenu(m);
}

void MainWindow::ShowAbout() {
  std::wstring text = L"DMU Legacy " + Widen(DMU_VERSION_STR) + L"\nРушій: Chromium " DMU_WSTR(CHROME_VERSION_MAJOR) L" (CEF)" +
                      L"\n\nДані: " + State().dataDir +
                      L"\n\nУвага: рушій застарілий і не отримує виправлень безпеки. Не використовуйте для банків і "
                      L"введення паролів.";
  MessageBoxW(hwnd_, text.c_str(), L"Про програму", MB_OK | MB_ICONINFORMATION);
}

void MainWindow::ClearBrowsingData() {
  if (MessageBoxW(hwnd_, L"Видалити історію перегляду та всі cookie?", L"Очищення даних",
                  MB_YESNO | MB_ICONQUESTION) != IDYES)
    return;
  State().history.Clear();
  SaveHistory();
  CefRefPtr<CefCookieManager> cm = CefCookieManager::GetGlobalManager(nullptr);
  if (cm) cm->DeleteCookies(CefString(), CefString(), nullptr);
  OnStatus(L"Історію та cookie очищено");
}

void MainWindow::OnCommand(int id) {
  Tab* t = Active();
  AppState& s = State();
  if (id >= IDM_TAB_BASE && id < IDM_TAB_BASE + 10) {
    int n = id - IDM_TAB_BASE;
    SwitchTo(n == 9 ? static_cast<int>(tabs_.size()) - 1 : n);
    return;
  }
  if (id >= IDM_BM_BASE && id < IDM_BM_BASE + 50) {
    size_t i = static_cast<size_t>(id - IDM_BM_BASE);
    if (i < s.bookmarks.size()) Navigate(s.bookmarks.at(i).url);
    return;
  }
  if (id >= IDM_HIST_BASE && id < IDM_HIST_BASE + 50) {
    size_t i = static_cast<size_t>(id - IDM_HIST_BASE);
    if (i < s.history.size()) Navigate(s.history.at(i).url);
    return;
  }
  switch (id) {
    case IDC_NEWTAB: case IDM_NEWTAB: OpenTab("start", true); break;
    case IDC_CLOSE: case IDM_CLOSETAB: CloseTab(cur_); break;
    case IDC_BACK: case IDM_BACK: if (t && t->canBack) t->browser->GoBack(); break;
    case IDC_FWD: case IDM_FORWARD: if (t && t->canFwd) t->browser->GoForward(); break;
    case IDC_RELOAD: case IDM_RELOAD:
      if (t) { if (t->loading) t->browser->StopLoad(); else t->browser->Reload(); }
      break;
    case IDM_RELOAD_HARD: if (t) t->browser->ReloadIgnoreCache(); break;
    case IDC_HOME: case IDM_HOME: Navigate(s.homepage); break;
    case IDM_FOCUS_ADDR: SetFocus(addr_); SendMessageW(addr_, EM_SETSEL, 0, -1); break;
    case IDM_ADDR_GO: NavigateFromAddress(); break;
    case IDM_ADDR_ESC: if (t) { SetAddressText(t->url); t->browser->GetHost()->SetFocus(true); } break;
    case IDM_FIND: ShowFindBar(true); break;
    case IDM_FIND_NEXT: case IDC_FIND_NEXT: DoFind(true, true); break;
    case IDM_FIND_PREV: case IDC_FIND_PREV: DoFind(false, true); break;
    case IDM_FIND_CLOSE: case IDC_FIND_CLOSE: ShowFindBar(false); break;
    case IDM_BOOKMARK_ADD: ToggleBookmark(); break;
    case IDM_PRINT: if (t) t->browser->GetHost()->Print(); break;
    case IDM_ZOOM_IN: Zoom(1); break;
    case IDM_ZOOM_OUT: Zoom(-1); break;
    case IDM_ZOOM_RESET: Zoom(0); break;
    case IDM_NEXT_TAB: if (!tabs_.empty()) SwitchTo((cur_ + 1) % static_cast<int>(tabs_.size())); break;
    case IDM_PREV_TAB:
      if (!tabs_.empty()) SwitchTo((cur_ + static_cast<int>(tabs_.size()) - 1) % static_cast<int>(tabs_.size()));
      break;
    case IDM_DOWNLOADS: ShellExecuteW(hwnd_, L"open", s.downloadsDir.c_str(), NULL, NULL, SW_SHOWNORMAL); break;
    case IDM_ADBLOCK:
      s.adblock = s.adblock ? 0 : 1;
      s.config.SetBool("adblock", s.adblock != 0);
      SaveConfig();
      OnStatus(s.adblock ? L"Блокувальник увімкнено" : L"Блокувальник вимкнено");
      if (t) t->browser->Reload();
      break;
    case IDM_CLEAR_DATA: ClearBrowsingData(); break;
    case IDM_OPEN_FILTERS:
      ShellExecuteW(hwnd_, L"open", (s.dataDir + L"\\filters").c_str(), NULL, NULL, SW_SHOWNORMAL);
      break;
    case IDM_OPEN_SETTINGS:
      SaveConfig();
      ShellExecuteW(hwnd_, L"open", L"notepad.exe", PathInData(L"settings.ini").c_str(), NULL, SW_SHOWNORMAL);
      break;
    case IDM_ABOUT: ShowAbout(); break;
    case IDM_EXIT: PostMessageW(hwnd_, WM_CLOSE, 0, 0); break;
    case IDC_MENU: ShowMainMenu(); break;
    case IDC_FIND_EDIT: break;
    default: break;
  }
}

bool MainWindow::HandleShortcut(int vk, bool ctrl, bool shift, bool alt) {
  int cmd = 0;
  if (ctrl && !alt) {
    switch (vk) {
      case 'T': case 'N': cmd = IDM_NEWTAB; break;
      case 'W': case VK_F4: cmd = IDM_CLOSETAB; break;
      case 'L': cmd = IDM_FOCUS_ADDR; break;
      case 'F': cmd = IDM_FIND; break;
      case 'R': cmd = shift ? IDM_RELOAD_HARD : IDM_RELOAD; break;
      case VK_F5: cmd = IDM_RELOAD_HARD; break;
      case 'D': cmd = IDM_BOOKMARK_ADD; break;
      case 'P': cmd = IDM_PRINT; break;
      case VK_TAB: cmd = shift ? IDM_PREV_TAB : IDM_NEXT_TAB; break;
      case VK_OEM_PLUS: case VK_ADD: cmd = IDM_ZOOM_IN; break;
      case VK_OEM_MINUS: case VK_SUBTRACT: cmd = IDM_ZOOM_OUT; break;
      case '0': case VK_NUMPAD0: cmd = IDM_ZOOM_RESET; break;
      default:
        if (vk >= '1' && vk <= '9') cmd = IDM_TAB_BASE + (vk - '1');
    }
  } else if (alt && !ctrl) {
    switch (vk) {
      case VK_LEFT: cmd = IDM_BACK; break;
      case VK_RIGHT: cmd = IDM_FORWARD; break;
      case VK_HOME: cmd = IDM_HOME; break;
      case 'D': cmd = IDM_FOCUS_ADDR; break;
    }
  } else if (!ctrl && !alt) {
    switch (vk) {
      case VK_F5: cmd = IDM_RELOAD; break;
      case VK_F6: cmd = IDM_FOCUS_ADDR; break;
      case VK_F3: cmd = shift ? IDM_FIND_PREV : IDM_FIND_NEXT; break;
      case VK_ESCAPE: if (findVisible_) cmd = IDM_FIND_CLOSE; break;
    }
  }
  if (!cmd) return false;
  PostMessageW(hwnd_, WM_COMMAND, MAKEWPARAM(cmd, 0), 0);
  return true;
}

// ---------- збереження ----------
void MainWindow::SaveSession() {
  if (State().privateMode) return;
  std::vector<std::string> urls;
  std::string startUrl = Narrow(StartPageUrl());
  for (size_t i = 0; i < tabs_.size(); ++i) {
    const std::string& u = tabs_[i].url;
    if (u == startUrl) urls.push_back("start");
    else if (IsHistoryUrl(u)) urls.push_back(StripCredentials(u));
  }
  WriteFileAtomic(PathInData(L"session.txt"), SerializeSession(urls, cur_ < 0 ? 0 : cur_));
}

void MainWindow::SaveWindowPlacement() {
  WINDOWPLACEMENT wp = {sizeof(wp)};
  if (!GetWindowPlacement(hwnd_, &wp)) return;
  Config& c = State().config;
  c.SetBool("win_max", wp.showCmd == SW_SHOWMAXIMIZED);
  char buf[16];
  snprintf(buf, sizeof(buf), "%ld", wp.rcNormalPosition.right - wp.rcNormalPosition.left);
  c.Set("win_w", buf);
  snprintf(buf, sizeof(buf), "%ld", wp.rcNormalPosition.bottom - wp.rcNormalPosition.top);
  c.Set("win_h", buf);
  SaveConfig();
}

// ---------- віконні процедури ----------
LRESULT CALLBACK MainWindow::WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_NCCREATE) {
    MainWindow* self = static_cast<MainWindow*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
    self->hwnd_ = h;
    SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  MainWindow* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (!self) return DefWindowProcW(h, m, w, l);
  return self->HandleMessage(m, w, l);
}

LRESULT MainWindow::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_CREATE:
      CreateControls();
      return 0;
    case WM_SIZE:
      if (wp != SIZE_MINIMIZED) Layout();
      return 0;
    case WM_GETMINMAXINFO: {
      MINMAXINFO* mmi = reinterpret_cast<MINMAXINFO*>(lp);
      mmi->ptMinTrackSize.x = S(520);
      mmi->ptMinTrackSize.y = S(340);
      return 0;
    }
    case WM_SETFOCUS:
      if (Tab* t = Active()) t->browser->GetHost()->SetFocus(true);
      return 0;
    case WM_NOTIFY: {
      NMHDR* nm = reinterpret_cast<NMHDR*>(lp);
      if (nm->hwndFrom == tab_ && nm->code == TCN_SELCHANGE) SwitchTo(TabCtrl_GetCurSel(tab_));
      return 0;
    }
    case WM_COMMAND:
      if (HIWORD(wp) == EN_CHANGE && LOWORD(wp) == IDC_FIND_EDIT) {
        DoFind(true, false);
      } else if (HIWORD(wp) == EN_SETFOCUS && LOWORD(wp) == IDC_ADDR) {
        SendMessageW(addr_, EM_SETSEL, 0, -1);
      } else if (HIWORD(wp) == 0 || HIWORD(wp) == BN_CLICKED) {
        OnCommand(LOWORD(wp));
      }
      return 0;
    case WM_APP_OPENTAB: {
      OpenReq* req = reinterpret_cast<OpenReq*>(lp);
      if (req) {
        OpenTab(req->url, req->activate);
        delete req;
      }
      return 0;
    }
    case WM_APP_CLOSETAB:
      CloseTab(static_cast<int>(wp));
      return 0;
    case WM_TIMER:
      if (wp == kTimerClose) {  // аварійний вихід, якщо браузер не закрився вчасно
        KillTimer(hwnd_, kTimerClose);
        DestroyWindow(hwnd_);
      } else if (wp == kTimerStats && !closing_) {
        wchar_t buf[48];
        swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"Заблоковано: %ld", static_cast<long>(State().blocked));
        SetStatusPart(1, buf);
      }
      return 0;
    case WM_CLOSE:
      if (!closing_) {
        closing_ = true;
        SaveSession();
        SaveWindowPlacement();
        std::vector<Tab> all = tabs_;
        tabs_.clear();
        cur_ = -1;
        for (size_t i = 0; i < all.size(); ++i) {
          pending_.push_back(all[i].id);
          all[i].browser->GetHost()->CloseBrowser(true);
        }
        SetTimer(hwnd_, kTimerClose, 4000, NULL);
        if (pending_.empty()) DestroyWindow(hwnd_);
      }
      return 0;
    case WM_DESTROY:
      KillTimer(hwnd_, kTimerStats);
      SaveHistory();
      SaveBookmarks();
      CefQuitMessageLoop();
      return 0;
  }
  return DefWindowProcW(hwnd_, msg, wp, lp);
}

LRESULT CALLBACK MainWindow::EditProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  WNDPROC old = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(h, GWLP_USERDATA));
  HWND parent = GetParent(h);
  int id = GetDlgCtrlID(h);
  bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0, ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
  if (m == WM_KEYDOWN) {
    if (w == VK_RETURN) {
      int cmd = id == IDC_ADDR ? IDM_ADDR_GO : (shift ? IDM_FIND_PREV : IDM_FIND_NEXT);
      PostMessageW(parent, WM_COMMAND, MAKEWPARAM(cmd, 0), 0);
      return 0;
    }
    if (w == VK_ESCAPE) {
      PostMessageW(parent, WM_COMMAND, MAKEWPARAM(id == IDC_ADDR ? IDM_ADDR_ESC : IDM_FIND_CLOSE, 0), 0);
      return 0;
    }
    if (ctrl && w == 'A') {
      SendMessageW(h, EM_SETSEL, 0, -1);
      return 0;
    }
  } else if (m == WM_CHAR && (w == VK_RETURN || w == VK_ESCAPE || w == 1)) {
    return 0;  // без сигналу «біп»
  }
  return CallWindowProcW(old, h, m, w, l);
}

LRESULT CALLBACK MainWindow::TabProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  WNDPROC old = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (m == WM_MBUTTONUP) {  // закриття вкладки середньою кнопкою
    TCHITTESTINFO hti = {};
    hti.pt.x = static_cast<short>(LOWORD(l));
    hti.pt.y = static_cast<short>(HIWORD(l));
    int i = TabCtrl_HitTest(h, &hti);
    if (i >= 0) PostMessageW(GetParent(h), WM_APP_CLOSETAB, static_cast<WPARAM>(i), 0);
    return 0;
  }
  return CallWindowProcW(old, h, m, w, l);
}

}  // namespace dmu
