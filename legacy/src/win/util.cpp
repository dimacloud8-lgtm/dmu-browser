#include "win/util.h"
#include <ctime>
#include <cstdio>

namespace dmu {

std::wstring Widen(const std::string& s) {
  if (s.empty()) return std::wstring();
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), NULL, 0);
  if (n <= 0) return std::wstring();
  std::wstring w(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
  return w;
}

std::string Narrow(const std::wstring& w) {
  if (w.empty()) return std::string();
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), NULL, 0, NULL, NULL);
  if (n <= 0) return std::string();
  std::string s(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &s[0], n, NULL, NULL);
  return s;
}

std::wstring ExeDir() {
  wchar_t buf[MAX_PATH * 2];
  DWORD n = GetModuleFileNameW(NULL, buf, sizeof(buf) / sizeof(buf[0]));
  std::wstring p(buf, n);
  size_t slash = p.find_last_of(L"\\/");
  return slash == std::wstring::npos ? p : p.substr(0, slash);
}

bool DirectoryExists(const std::wstring& path) {
  DWORD a = GetFileAttributesW(path.c_str());
  return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool EnsureDirectory(const std::wstring& path) {
  if (DirectoryExists(path)) return true;
  size_t slash = path.find_last_of(L"\\/");
  if (slash != std::wstring::npos && slash > 2) EnsureDirectory(path.substr(0, slash));
  return CreateDirectoryW(path.c_str(), NULL) != 0 || DirectoryExists(path);
}

bool ReadFileUtf8(const std::wstring& path, std::string* out) {
  FILE* f = _wfopen(path.c_str(), L"rb");
  if (!f) return false;
  out->clear();
  char buf[8192];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out->append(buf, n);
  fclose(f);
  return true;
}

bool WriteFileAtomic(const std::wstring& path, const std::string& data) {
  std::wstring tmp = path + L".tmp";
  FILE* f = _wfopen(tmp.c_str(), L"wb");
  if (!f) return false;
  bool ok = data.empty() || fwrite(data.data(), 1, data.size(), f) == data.size();
  ok = (fclose(f) == 0) && ok;
  if (!ok) {
    DeleteFileW(tmp.c_str());
    return false;
  }
  if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
    DeleteFileW(tmp.c_str());
    return false;
  }
  return true;
}

std::wstring FileUrlFromPath(const std::wstring& path) {
  std::wstring u = L"file:///";
  for (size_t i = 0; i < path.size(); ++i) {
    wchar_t c = path[i];
    if (c == L'\\') u += L'/';
    else if (c == L' ') u += L"%20";
    else if (c == L'#') u += L"%23";
    else if (c == L'%') u += L"%25";
    else u += c;
  }
  return u;
}

std::wstring SanitizeFileName(const std::wstring& name) {
  size_t slash = name.find_last_of(L"\\/");
  std::wstring n = slash == std::wstring::npos ? name : name.substr(slash + 1);
  std::wstring o;
  for (size_t i = 0; i < n.size(); ++i) {
    wchar_t c = n[i];
    if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) c = L'_';
    o += c;
  }
  while (!o.empty() && (o[o.size() - 1] == L'.' || o[o.size() - 1] == L' ')) o.erase(o.size() - 1);
  if (o.empty()) o = L"download";
  if (o.size() > 120) o.resize(120);
  return o;
}

std::wstring UniquePath(const std::wstring& dir, const std::wstring& name) {
  std::wstring base = dir + L"\\" + name;
  if (GetFileAttributesW(base.c_str()) == INVALID_FILE_ATTRIBUTES) return base;
  size_t dot = name.find_last_of(L'.');
  std::wstring stem = dot == std::wstring::npos ? name : name.substr(0, dot);
  std::wstring ext = dot == std::wstring::npos ? L"" : name.substr(dot);
  for (int i = 1; i < 1000; ++i) {
    wchar_t num[24];
    swprintf(num, sizeof(num) / sizeof(num[0]), L" (%d)", i);
    std::wstring p = dir + L"\\" + stem + num + ext;
    if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) return p;
  }
  return base;
}

bool IsDangerousExtension(const std::wstring& name) {
  static const wchar_t* kExt[] = {L".exe", L".msi", L".bat", L".cmd", L".com", L".scr", L".pif", L".js", L".jse",
                                  L".vbs", L".vbe", L".wsf", L".ps1", L".jar", L".lnk", L".reg", L".hta", L".dll"};
  size_t dot = name.find_last_of(L'.');
  if (dot == std::wstring::npos) return false;
  std::wstring e = name.substr(dot);
  for (size_t i = 0; i < e.size(); ++i) e[i] = static_cast<wchar_t>(towlower(e[i]));
  for (size_t i = 0; i < sizeof(kExt) / sizeof(kExt[0]); ++i)
    if (e == kExt[i]) return true;
  return false;
}

long long UnixTimeNow() { return static_cast<long long>(time(NULL)); }

}  // namespace dmu
