#pragma once

#include "extension.h"

#include <QObject>
#include <QTemporaryDir>

namespace dmu {

// Installed extensions live in <root>/<id>/ (a private copy), their on/off state
// in <root>/state.json. Nothing is ever executed from outside <root>.
class ExtensionStore final : public QObject
{
    Q_OBJECT

public:
    explicit ExtensionStore(QString rootDirectory, QObject *parent = nullptr);

    const QList<Extension> &extensions() const { return extensions_; }
    const QString &rootDirectory() const { return root_; }

    // Validates a folder without installing it (used to ask for consent first).
    static std::optional<Extension> inspectFolder(const QString &folder, QString *error);

    bool installFolder(const QString &folder, QString *error);
    bool installUserScript(const QString &file, QString *error);
    // .zip via the system tool (tar on Windows 10+, unzip elsewhere).
    bool installArchive(const QString &archive, QString *error);
    // Unpacks a .zip into `into` and returns the folder that holds manifest.json.
    static std::optional<QString> extractArchive(const QString &archive, QTemporaryDir *into,
                                                 QString *error);

    bool remove(const QString &id);
    void setEnabled(const QString &id, bool enabled);

    // Scripts of all enabled extensions.
    QList<InjectableScript> injectableScripts(QStringList *warnings = nullptr) const;

signals:
    void changed();

private:
    void load();
    void saveState() const;
    static bool copyTree(const QString &from, const QString &to, QString *error);

    QString root_;
    QList<Extension> extensions_;
    QStringList disabled_;
};

} // namespace dmu
