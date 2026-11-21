#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <optional>

// Озвучення сторінок (порт android/.../core/Speech.kt та data/SpeechEngine.kt):
// розбиття тексту на фрагменти, навігація абзацами та автомат відтворення поверх
// абстрактного синтезатора (реальний — QTextToSpeech, у тестах — підставний).
namespace dmu::speech {

// Фрагмент для синтезатора; para — індекс абзацу на сторінці (для підсвічування).
struct Item {
    int para{0};
    QString text;
    bool operator==(const Item &o) const { return para == o.para && text == o.text; }
};

namespace Plan {
constexpr int MaxUtterance = 3500;
constexpr int MaxParagraphs = 800;
constexpr int MaxChars = 250'000;

QList<Item> build(const QStringList &paragraphs, int maxLen = MaxUtterance);
// Ділить за межами речень; задовге речення — за пробілами; у крайньому разі жорстко.
QStringList splitLong(const QString &text, int maxLen);
// Індекс першого фрагмента наступного абзацу або -1, якщо абзаци скінчилися.
int nextParagraph(const QList<Item> &items, int index);
// Початок поточного абзацу, якщо ми всередині нього; інакше початок попереднього.
int previousParagraph(const QList<Item> &items, int index);
// Індекс першого фрагмента абзацу з номером >= para (0, якщо такого немає).
int indexOfParagraph(const QList<Item> &items, int para);
} // namespace Plan

namespace Rate {
constexpr int Min = 50;
constexpr int Max = 300;
const QList<int> &steps();
// Наступне значення зі списку steps() у напрямку delta (±1).
int step(int current, int delta);
// Відсотки -> діапазон QTextToSpeech: 100% = 0, 50% = -1, 300% = +1.
double toQtRate(int percent);
// Висота 50..200% -> -0.5..+1.
double toQtPitch(int percent);
} // namespace Rate

// Абстрактний синтезатор. Токен ідентифікує фрагмент: застарілі відповіді (після паузи
// чи переходу) контролер відкидає сам.
class Backend : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    // Асинхронна ініціалізація; результат — сигнал initialized().
    virtual void initialize() = 0;
    virtual bool isReady() const = 0;
    // Озвучити текст, перериваючи поточний.
    virtual bool speak(const QString &text, int ratePercent, int pitchPercent, const QString &voice,
                       const QString &lang, quint64 token) = 0;
    virtual void stop() = 0;
    // Локальні голоси, доречні для мови (без мережевих: вони надсилають текст на сервери).
    virtual QStringList voices(const QString &lang) = 0;

signals:
    void initialized(bool ok);
    void finished(quint64 token);
    void failed(quint64 token);
};

class Controller : public QObject
{
    Q_OBJECT
public:
    enum class Mode { Idle, Loading, Playing, Paused };
    Q_ENUM(Mode)

    struct Settings {
        int rate{100};
        int pitch{100};
        QString voice;
    };

    explicit Controller(Backend *backend, QObject *parent = nullptr);

    void setSettings(const Settings &settings) { settings_ = settings; }
    Settings settings() const { return settings_; }

    void start(const QString &title, const QString &lang, const QStringList &paragraphs, int fromPara = 0);
    void pause();
    void resume();
    void toggle() { mode_ == Mode::Playing ? pause() : resume(); }
    void next();
    void previous();
    void stop();
    // Нова швидкість/висота/голос діють одразу: поточний фрагмент починається спочатку.
    void applySettings();
    QStringList voices() const { return backend_->voices(lang_); }

    Mode mode() const { return mode_; }
    bool isActive() const { return mode_ != Mode::Idle; }
    int index() const { return index_; }
    int count() const { return static_cast<int>(items_.size()); }
    int currentParagraph() const { return (index_ >= 0 && index_ < items_.size()) ? items_[index_].para : -1; }
    QString title() const { return title_; }
    QString error() const { return error_; }

signals:
    void modeChanged(dmu::speech::Controller::Mode mode);
    void activeChanged(bool active);
    // Починається читання нового абзацу сторінки (для підсвічування).
    void paragraphStarted(int para);
    // Читання завершилося або зупинене.
    void ended();

private:
    void jump(int target);
    void changeMode(Mode mode);
    void stopInternal(bool notify);
    void speakCurrent();
    void onInitialized(bool ok);
    void onFinished(quint64 token);
    void onFailed(quint64 token);
    quint64 tokenFor(int index) const { return (static_cast<quint64>(generation_) << 32) | static_cast<quint32>(index); }

    Backend *backend_;
    Settings settings_;
    Mode mode_{Mode::Idle};
    QList<Item> items_;
    QString title_;
    QString lang_;
    QString error_;
    int index_{0};
    int lastPara_{-1};
    quint32 generation_{0};
    bool wasActive_{false};
    bool initializing_{false};
};

} // namespace dmu::speech
