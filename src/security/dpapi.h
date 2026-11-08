#pragma once

#include <string>

// Thin, Qt-free wrapper over Windows DPAPI. Buffers are raw bytes.
// On non-Windows platforms every call reports failure.
namespace dmu::dpapi {

bool isAvailable();
bool protect(const std::string &plain, const std::string &entropy,
             std::string &encrypted);
bool unprotect(const std::string &encrypted, const std::string &entropy,
               std::string &plain);

} // namespace dmu::dpapi
