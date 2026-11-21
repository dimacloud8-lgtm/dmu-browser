#include "ui/qt_speech_backend.h"

#ifdef DMU_HAS_TTS

#include <QLocale>
#include <QTimer>
#include <QVoice>

namespace dmu {

QtSpeechBackend::QtSpeechBackend(QObject *parent) : speech::Backend(parent) {}

void QtSpeechBackend::initialize()
{
    if (!tts_) {
        if (QTextToSpeech::availableEngines().isEmpty()) {
            QTimer::singleShot(0, this, [this] { emit initialized(false); });
            return;
        }
        tts_ = new QTextToSpeech(this);
        connect(tts_, &QTextToSpeech::stateChanged, this, &QtSpeechBackend::onStateChanged);
    }
    const bool ok = tts_->state() != QTextToSpeech::Error;
    QTimer::singleShot(0, this, [this, ok] { emit initialized(ok); });
}

// Підбирає локаль синтезатора під мову сторінки: точний збіг, інакше будь-яка з тією ж мовою.
void QtSpeechBackend::applyLocale(const QString &lang)
{
    if (!tts_ || lang.isEmpty())
        return;
    const QLocale wanted(lang);
    const QList<QLocale> available = tts_->availableLocales();
    if (available.contains(wanted)) {
        tts_->setLocale(wanted);
        return;
    }
    for (const QLocale &candidate : available) {
        if (candidate.language() == wanted.language()) {
            tts_->setLocale(candidate);
            return;
        }
    }
}

bool QtSpeechBackend::speak(const QString &text, int ratePercent, int pitchPercent, const QString &voice,
                            const QString &lang, quint64 token)
{
    if (!tts_ || tts_->state() == QTextToSpeech::Error)
        return false;
    applyLocale(lang);
    if (!voice.isEmpty()) {
        for (const QVoice &candidate : tts_->availableVoices()) {
            if (candidate.name() == voice) {
                tts_->setVoice(candidate);
                break;
            }
        }
    }
    tts_->setRate(speech::Rate::toQtRate(ratePercent));
    tts_->setPitch(speech::Rate::toQtPitch(pitchPercent));
    token_ = token;
    sawSpeaking_ = false;  // завершенням вважається лише перехід Speaking → Ready для цього токена
    tts_->say(text);
    return tts_->state() != QTextToSpeech::Error;
}

void QtSpeechBackend::stop()
{
    token_ = 0;
    if (tts_)
        tts_->stop();
}

QStringList QtSpeechBackend::voices(const QString &lang)
{
    if (!tts_)
        return {};
    applyLocale(lang);
    QStringList names;
    for (const QVoice &v : tts_->availableVoices())
        names << v.name();
    names.removeDuplicates();
    names.sort();
    return names;
}

void QtSpeechBackend::onStateChanged(QTextToSpeech::State state)
{
    if (!token_)
        return;
    if (state == QTextToSpeech::Speaking) {
        sawSpeaking_ = true;
    } else if (state == QTextToSpeech::Ready && sawSpeaking_) {
        const quint64 done = token_;
        token_ = 0;
        emit finished(done);
    } else if (state == QTextToSpeech::Error) {
        const quint64 bad = token_;
        token_ = 0;
        emit failed(bad);
    }
}

} // namespace dmu

#endif // DMU_HAS_TTS
