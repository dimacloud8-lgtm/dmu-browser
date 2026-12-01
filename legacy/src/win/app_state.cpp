#include "win/app_state.h"
#include <shlobj.h>
#include "core/start_page.h"
#include "core/text_utils.h"
#include "win/compat.h"
#include "win/util.h"

namespace dmu {
namespace {
AppState g_state;

bool IsWritableDir(const std::wstring& dir) {
  if (!EnsureDirectory(dir)) return false;
  std::wstring probe = dir + L"\\.write_test";
  HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
  if (h == INVALID_HANDLE_VALUE) return false;
  CloseHandle(h);
  return true;
}

std::wstring FolderPath(int csidl) {
  wchar_t buf[MAX_PATH];
  if (SUCCEEDED(SHGetFolderPathW(NULL, csidl | CSIDL_FLAG_CREATE, NULL, 0, buf))) return buf;
  return std::wstring();
}

void LoadText(const wchar_t* name, std::string* out) {
  out->clear();
  ReadFileUtf8(PathInData(name), out);
}

const char* kDefaultSearch = "https://www.google.com/search?q=%s";
}  // namespace

AppState& State() { return g_state; }

std::wstring PathInData(const wchar_t* name) { return g_state.dataDir + L"\\" + name; }

bool InitState(bool privateMode) {
  AppState& s = g_state;
  s.privateMode = privateMode;

  std::wstring portable = ExeDir() + L"\\data";
  if (IsWritableDir(portable)) {
    s.dataDir = portable;
  } else {
    std::wstring appdata = FolderPath(CSIDL_APPDATA);
    if (appdata.empty()) return false;
    s.dataDir = appdata + L"\\DMU-Legacy";
    if (!IsWritableDir(s.dataDir)) return false;
  }
  EnsureDirectory(s.dataDir + L"\\filters");

  std::wstring profile = FolderPath(CSIDL_PROFILE);
  s.downloadsDir = profile.empty() ? std::wstring() : profile + L"\\Downloads";
  if (s.downloadsDir.empty() || !EnsureDirectory(s.downloadsDir)) s.downloadsDir = FolderPath(CSIDL_DESKTOPDIRECTORY);

  std::string text;
  LoadText(L"settings.ini", &text);
  s.config.Parse(text);
  s.searchUrl = s.config.Get("search_url", kDefaultSearch);
  if (s.searchUrl.find("%s") == std::string::npos) s.searchUrl = kDefaultSearch;
  s.defaultScheme = s.config.Get("default_scheme", "https");
  s.homepage = s.config.Get("homepage", "start");
  s.adblock = s.config.GetBool("adblock", true) ? 1 : 0;

  s.blocklist.AddList(Blocklist::BuiltinList());
  // Додаткові списки: усі *.txt у data\filters (hosts або ABP, лише доменні правила).
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((s.dataDir + L"\\filters\\*.txt").c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      std::string list;
      if (ReadFileUtf8(s.dataDir + L"\\filters\\" + fd.cFileName, &list)) s.blocklist.AddList(list);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }

  if (!privateMode) {
    LoadText(L"bookmarks.txt", &text);
    s.bookmarks.Parse(text);
    LoadText(L"history.txt", &text);
    s.history.Parse(text);
  }
  SaveStartPage();
  return true;
}

void SaveConfig() { WriteFileAtomic(PathInData(L"settings.ini"), g_state.config.Serialize()); }

void SaveBookmarks() {
  if (!g_state.privateMode) WriteFileAtomic(PathInData(L"bookmarks.txt"), g_state.bookmarks.Serialize());
}

void SaveHistory() {
  if (!g_state.privateMode) WriteFileAtomic(PathInData(L"history.txt"), g_state.history.Serialize());
}

void SaveStartPage() {
  std::string note = "Рушій Chromium " + std::string(DMU_CEF_MODERN ? "109" : "49") +
                     " — застарілий і не отримує виправлень безпеки. Не вводьте паролі та дані банківських карток; "
                     "використовуйте цей браузер лише там, де сучасний недоступний.";
  WriteFileAtomic(PathInData(L"start.html"), BuildStartPage(g_state.bookmarks, g_state.searchUrl, note));
}

std::wstring StartPageUrl() { return FileUrlFromPath(PathInData(L"start.html")); }

}  // namespace dmu
