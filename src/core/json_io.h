#pragma once

#include <QJsonDocument>
#include <QString>
#include <optional>

namespace dmu {

// Reads a JSON file; returns nullopt when missing, oversized or malformed.
std::optional<QJsonDocument> readJsonFile(const QString &path,
                                          qint64 maxBytes = 8 * 1024 * 1024);

// Atomic write (temp file + rename). Creates parent directories.
bool writeJsonAtomic(const QString &path, const QJsonDocument &document);

} // namespace dmu
