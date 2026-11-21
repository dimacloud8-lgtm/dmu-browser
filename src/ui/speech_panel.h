#pragma once

#include "core/speech.h"

#include <QFrame>
#include <QPointer>

class QComboBox;
class QLabel;
class QToolButton;

namespace dmu {

class BrowserTab;

// Панель озвучення вебсторінки: збирає абзаци зі сторінки, керує читанням (пауза, абзаци,
// швидкість, голос) і підсвічує поточний абзац. Читання зупиняється при навігації та закритті вкладки.
class SpeechPanel final : public QFrame
{
    Q_OBJECT
public:
    explicit SpeechPanel(QWidget *parent = nullptr);

    // Чи зібрано збірку з синтезатором (Qt TextToSpeech).
    bool isAvailable() const { return backend_ != nullptr; }
    void setSettings(int rate, int pitch, const QString &voice);

    // Запускає озвучення поточної вкладки або перемикає паузу, якщо вона вже читається.
    void toggle(BrowserTab *tab);
    // Вкладку змінено/закрито: читання іншої вкладки припиняється.
    void tabChanged(BrowserTab *current);
    void stop();

signals:
    void message(const QString &text);
    void settingsChanged(int rate, int pitch, const QString &voice);

private:
    void start(BrowserTab *tab);
    void refresh();
    void fillVoices();
    void runInPage(const QString &script);

    speech::Backend *backend_{};
    speech::Controller *controller_{};
    QPointer<BrowserTab> tab_;
    QMetaObject::Connection loadConnection_;
    QLabel *label_{};
    QToolButton *playPause_{};
    QComboBox *rate_{};
    QComboBox *voice_{};
    bool fillingVoices_{false};
    bool voicesFilled_{false};
};

} // namespace dmu
