#pragma once
#include <windows.h>
#include <string>

namespace dmu {

std::wstring Widen(const std::string& utf8);
std::string Narrow(const std::wstring& wide);
std::wstring ExeDir();
bool DirectoryExists(const std::wstring& path);
bool EnsureDirectory(const std::wstring& path);
bool ReadFileUtf8(const std::wstring& path, std::string* out);
// Запис через тимчасовий файл + заміну: у разі збою старий файл лишається цілим.
bool WriteFileAtomic(const std::wstring& path, const std::string& data);
std::wstring FileUrlFromPath(const std::wstring& path);
// Робить безпечне ім'я файлу (без шляху та заборонених символів).
std::wstring SanitizeFileName(const std::wstring& name);
// Повертає шлях, якого ще не існує: "a.zip" -> "a (1).zip".
std::wstring UniquePath(const std::wstring& dir, const std::wstring& name);
bool IsDangerousExtension(const std::wstring& name);
long long UnixTimeNow();

}  // namespace dmu
