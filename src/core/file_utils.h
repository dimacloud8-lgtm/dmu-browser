#pragma once

#include <QString>

namespace dmu {

// Strips directories and characters illegal on Windows, avoids reserved
// device names, limits length. Never returns an empty string.
QString sanitizeFileName(const QString &name);

// "name.ext" -> "name (1).ext" when the path already exists.
QString uniqueFilePath(const QString &directory, const QString &fileName);

// Executable / script types that require explicit confirmation to download.
bool isDangerousFileName(const QString &fileName);

} // namespace dmu
