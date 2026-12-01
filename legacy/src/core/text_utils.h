#pragma once
#include <string>
#include <vector>

namespace dmu {

std::string Trim(const std::string& s);
std::string ToLowerAscii(std::string s);
bool StartsWith(const std::string& s, const std::string& prefix);
bool EndsWith(const std::string& s, const std::string& suffix);
std::string ReplaceAll(std::string s, const std::string& from, const std::string& to);
std::vector<std::string> SplitLines(const std::string& text);
std::string EscapeHtml(const std::string& s);
// Екранування для вставки в JS-рядок у лапках.
std::string EscapeJs(const std::string& s);
// Обрізає UTF-8 рядок до max кодових точок (додає "..." при обрізанні).
std::string TruncateUtf8(const std::string& s, size_t maxCodePoints);

}  // namespace dmu
