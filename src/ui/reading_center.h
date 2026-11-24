#pragma once

#include <QFrame>

class QLabel;
class QToolButton;

namespace dmu {

// One place for everything about reading a page: reader view, listening, AI summary and the offline copy, plus an
// estimate of the reading time. The panel only shows state and emits requests; the window does the work.
class ReadingCenter final : public QFrame
{
    Q_OBJECT

public:
    explicit ReadingCenter(QWidget *parent = nullptr);

    void setInfo(const QString &text);              // "≈ 1 200 слів · читати 7 хв · слухати 9 хв"
    void setReaderActive(bool active);              // reader view is on: the button leaves it
    void setOfflineSaved(bool saved);               // an offline copy exists
    void setListenAvailable(bool available);        // the build has a speech synthesizer
    void setAiAvailable(bool available);

signals:
    void readRequested();
    void listenRequested();
    void summaryRequested();
    void offlineRequested();
    void closeRequested();

private:
    QLabel *info_{};
    QToolButton *read_{};
    QToolButton *listen_{};
    QToolButton *summary_{};
    QToolButton *offline_{};
};

} // namespace dmu
