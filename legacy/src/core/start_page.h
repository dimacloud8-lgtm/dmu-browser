#pragma once
#include <string>
#include "core/entry_list.h"

namespace dmu {

// Локальна стартова сторінка: пошук + закладки + попередження про застарілий рушій.
// Сумісна з Chrome 49 (лише ES5).
std::string BuildStartPage(const EntryList& bookmarks, const std::string& searchTemplate,
                           const std::string& engineNote);

// Сторінка помилки завантаження.
std::string BuildErrorPage(const std::string& failedUrl, const std::string& errorText, int errorCode);

}  // namespace dmu
