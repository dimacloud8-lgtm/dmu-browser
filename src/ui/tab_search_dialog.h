#pragma once

#include <QDialog>
#include <QList>
#include <QUrl>

class QLineEdit;
class QListWidget;

namespace dmu {

// Quick switcher: type part of a title or address to find an open tab.
class TabSearchDialog final : public QDialog
{
    Q_OBJECT

public:
    struct Entry {
        int index{};
        QString title;
        QUrl url;
        bool sleeping{false};
    };

    TabSearchDialog(const QList<Entry> &entries, QWidget *parent = nullptr);

    // Index of the tab to switch to, -1 when cancelled.
    int chosenIndex() const { return chosen_; }

    static bool matches(const Entry &entry, const QString &text);

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    void applyFilter();
    void choose();

    QList<Entry> entries_;
    QLineEdit *input_{};
    QListWidget *list_{};
    int chosen_{-1};
};

} // namespace dmu
