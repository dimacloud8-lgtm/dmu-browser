#pragma once
#include <string>

namespace dmu {

std::string PercentEncode(const std::string& s);
// Хост із URL (нижній регістр, без порту й облікових даних); порожній, якщо URL без "://".
std::string HostOf(const std::string& url);
// Прибирає user:password@ з URL для показу.
std::string StripCredentials(const std::string& url);
// Лише http/https потрапляють в історію.
bool IsHistoryUrl(const std::string& url);
// Перетворює введення в адресному рядку на URL або пошуковий запит.
// Порожній результат означає «нічого не робити» (порожнє введення, javascript:).
std::string NormalizeInput(const std::string& input, const std::string& searchTemplate,
                           const std::string& defaultScheme);

}  // namespace dmu
