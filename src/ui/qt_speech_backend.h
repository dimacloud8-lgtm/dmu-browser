#pragma once

#include "core/speech.h"

#ifdef DMU_HAS_TTS

#include <QPointer>
#include <QTextToSpeech>

namespace dmu {

// Синтезатор мовлення на QTextToSpeech (Windows: SAPI/WinRT). Лише локальні голоси.
class QtSpeechBackend final : public speech::Backend
{
    Q_OBJECT
public:
    explicit QtSpeechBackend(QObject *parent = nullptr);

    void initialize() override;
    bool isReady() const override { return tts_ && tts_->state() != QTextToSpeech::Error; }
    bool speak(const QString &text, int ratePercent, int pitchPercent, const QString &voice, const QString &lang,
               quint64 token) override;
    void stop() override;
    QStringList voices(const QString &lang) override;

private:
    void onStateChanged(QTextToSpeech::State state);
    void applyLocale(const QString &lang);

    QPointer<QTextToSpeech> tts_;
    quint64 token_{0};
    bool sawSpeaking_{false};
};

} // namespace dmu

#endif // DMU_HAS_TTS
