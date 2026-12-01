#pragma once
#include <windows.h>
#include <string>
#include "core/blocklist.h"
#include "core/config.h"
#include "core/entry_list.h"

namespace dmu {

// Глобальний стан застосунку. Blocklist після Init лише читається (потік мережі CEF).
struct AppState {
  std::wstring dataDir;
  std::wstring downloadsDir;
  Config config;
  Blocklist blocklist;
  EntryList bookmarks;
  EntryList history;
  bool privateMode;
  volatile LONG adblock;   // 1 — увімкнено (змінюється з UI-потоку, читається з мережевого)
  volatile LONG blocked;   // лічильник заблокованих запитів
  std::string searchUrl;
  std::string defaultScheme;
  std::string homepage;    // URL або "start"
  AppState() : privateMode(false), adblock(1), blocked(0) {}
};

AppState& State();

// Визначає папку даних (portable: <exe>\data, інакше %APPDATA%\DMU-Legacy), завантажує конфіг, списки,
// закладки, історію; створює стартову сторінку. Повертає false, якщо папку даних створити неможливо.
bool InitState(bool privateMode);
void SaveConfig();
void SaveBookmarks();
void SaveHistory();
void SaveStartPage();
std::wstring StartPageUrl();
std::wstring PathInData(const wchar_t* name);

}  // namespace dmu
