#include "dpapi.h"

#ifdef _WIN32
#include <windows.h>
#include <dpapi.h>
#endif

namespace dmu::dpapi {

#ifdef _WIN32

namespace {
DATA_BLOB makeBlob(const std::string &data)
{
    DATA_BLOB blob{};
    blob.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(data.data()));
    blob.cbData = static_cast<DWORD>(data.size());
    return blob;
}

std::string takeBlob(DATA_BLOB &blob, bool wipe)
{
    std::string result(reinterpret_cast<const char *>(blob.pbData), blob.cbData);
    if (wipe) SecureZeroMemory(blob.pbData, blob.cbData);
    LocalFree(blob.pbData);
    return result;
}
} // namespace

bool isAvailable() { return true; }

bool protect(const std::string &plain, const std::string &entropy,
             std::string &encrypted)
{
    DATA_BLOB input = makeBlob(plain);
    DATA_BLOB salt = makeBlob(entropy);
    DATA_BLOB output{};
    if (!CryptProtectData(&input, L"DMU Password Vault", entropy.empty() ? nullptr : &salt,
                          nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) {
        return false;
    }
    encrypted = takeBlob(output, false);
    return true;
}

bool unprotect(const std::string &encrypted, const std::string &entropy,
               std::string &plain)
{
    DATA_BLOB input = makeBlob(encrypted);
    DATA_BLOB salt = makeBlob(entropy);
    DATA_BLOB output{};
    if (!CryptUnprotectData(&input, nullptr, entropy.empty() ? nullptr : &salt,
                            nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) {
        return false;
    }
    plain = takeBlob(output, true);
    return true;
}

#else

bool isAvailable() { return false; }
bool protect(const std::string &, const std::string &, std::string &) { return false; }
bool unprotect(const std::string &, const std::string &, std::string &) { return false; }

#endif

} // namespace dmu::dpapi
