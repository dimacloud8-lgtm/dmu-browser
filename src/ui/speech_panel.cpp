#include "ui/speech_panel.h"

#include "ui/browser_tab.h"
#include "ui/qt_speech_backend.h"

#include <QComboBox>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QToolButton>
#include <QWebEnginePage>
#include <QWebEngineScript>

namespace dmu {

namespace {
QString collectScript()
{
    QFile file(QStringLiteral(":/js/tts_collect.js"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(file.readAll())
        .replace(QStringLiteral("__MAX_PARAS__"), QString::number(speech::Plan::MaxParagraphs))
        .replace(QStringLiteral("__MAX_CHARS__"), QString::number(speech::Plan::MaxChars));
}

QToolButton *iconButton(const QString &text, const QString &tip, QWidget *parent)
{
    auto *b = new QToolButton(parent);
    b->setText(text);
    b->setToolTip(tip);
    b->setAutoRaise(true);
    return b;
}
} // namespace

SpeechPanel::SpeechPanel(QWidget *parent) : QFrame(parent)
{
    setFrameShape(QFrame::StyledPanel);
    hide();
#ifdef DMU_HAS_TTS
    backend_ = new QtSpeechBackend(this);
    controller_ = new speech::Controller(backend_, this);
#endif

    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(10, 4, 10, 4);
    label_ = new QLabel(this);
    label_->setTextInteractionFlags(Qt::NoTextInteraction);
    auto *previous = iconButton(QStringLiteral("⏮"), QStringLiteral("Попередній абзац"), this);
    playPause_ = iconButton(QStringLiteral("⏸"), QStringLiteral("Пауза / продовжити"), this);
    auto *next = iconButton(QStringLiteral("⏭"), QStringLiteral("Наступний абзац"), this);
    auto *stopButton = iconButton(QStringLiteral("⏹"), QStringLiteral("Зупинити"), this);

    rate_ = new QComboBox(this);
    for (const int step : speech::Rate::steps())
        rate_->addItem(QStringLiteral("%1%").arg(step), step);
    rate_->setToolTip(QStringLiteral("Швидкість мовлення"));
    voice_ = new QComboBox(this);
    voice_->setToolTip(QStringLiteral("Голос"));
    voice_->setMinimumWidth(160);

    row->addWidget(label_, 1);
    row->addWidget(previous);
    row->addWidget(playPause_);
    row->addWidget(next);
    row->addWidget(stopButton);
    row->addWidget(rate_);
    row->addWidget(voice_);

    if (!controller_)
        return;

    connect(previous, &QToolButton::clicked, controller_, &speech::Controller::previous);
    connect(next, &QToolButton::clicked, controller_, &speech::Controller::next);
    connect(playPause_, &QToolButton::clicked, controller_, &speech::Controller::toggle);
    connect(stopButton, &QToolButton::clicked, this, &SpeechPanel::stop);
    connect(rate_, &QComboBox::activated, this, [this] {
        auto s = controller_->settings();
        s.rate = rate_->currentData().toInt();
        controller_->setSettings(s);
        controller_->applySettings();
        emit settingsChanged(s.rate, s.pitch, s.voice);
    });
    connect(voice_, &QComboBox::activated, this, [this] {
        if (fillingVoices_)
            return;
        auto s = controller_->settings();
        s.voice = voice_->currentData().toString();
        controller_->setSettings(s);
        controller_->applySettings();
        emit settingsChanged(s.rate, s.pitch, s.voice);
    });

    connect(controller_, &speech::Controller::modeChanged, this, &SpeechPanel::refresh);
    connect(controller_, &speech::Controller::paragraphStarted, this, [this](int para) {
        if (!voicesFilled_) {  // синтезатор уже ініціалізований: тепер відомий список голосів для мови сторінки
            voicesFilled_ = true;
            fillVoices();
        }
        runInPage(QStringLiteral("window.__dmuTts && window.__dmuTts.hl(%1)").arg(para));
        refresh();
    });
    connect(controller_, &speech::Controller::ended, this, [this] {
        const QString error = controller_->error();
        if (!error.isEmpty())
            emit message(error);
        runInPage(QStringLiteral("window.__dmuTts && window.__dmuTts.clear()"));
        QObject::disconnect(loadConnection_);
        tab_.clear();
        hide();
    });
}

void SpeechPanel::setSettings(int rate, int pitch, const QString &voice)
{
    if (!controller_)
        return;
    speech::Controller::Settings s;
    s.rate = qBound(speech::Rate::Min, rate, speech::Rate::Max);
    s.pitch = qBound(50, pitch, 200);
    s.voice = voice;
    controller_->setSettings(s);
    const int index = rate_->findData(s.rate);
    rate_->setCurrentIndex(index >= 0 ? index : rate_->findData(100));
}

void SpeechPanel::runInPage(const QString &script)
{
    if (tab_ && tab_->page())
        tab_->page()->runJavaScript(script, QWebEngineScript::ApplicationWorld);
}

void SpeechPanel::toggle(BrowserTab *tab)
{
    if (!controller_) {
        emit message(QStringLiteral("Озвучення недоступне: у збірці немає Qt TextToSpeech."));
        return;
    }
    if (controller_->isActive() && tab_ == tab) {  // повторний виклик на тій самій вкладці — пауза/продовження
        controller_->toggle();
        return;
    }
    start(tab);
}

void SpeechPanel::start(BrowserTab *tab)
{
    if (!tab || tab->isInternal()) {
        emit message(QStringLiteral("Озвучення доступне для веб-сторінок."));
        return;
    }
    const QString scheme = tab->url().scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https") && scheme != QLatin1String("file")) {
        emit message(QStringLiteral("Озвучення доступне для веб-сторінок."));
        return;
    }
    stop();

    const QUrl pageUrl = tab->url();
    QPointer<BrowserTab> guard(tab);
    tab->page()->runJavaScript(collectScript(), QWebEngineScript::ApplicationWorld,
        [this, guard, pageUrl](const QVariant &value) {
            if (!guard || guard->url() != pageUrl)  // користувач уже пішов зі сторінки
                return;
            const QJsonObject object = QJsonDocument::fromJson(value.toString().toUtf8()).object();
            QStringList paragraphs;
            for (const QJsonValue &item : object.value(QStringLiteral("paras")).toArray())
                paragraphs << item.toString();
            tab_ = guard;
            // Нова навігація або закриття вкладки зупиняють читання.
            loadConnection_ = connect(guard->page(), &QWebEnginePage::loadStarted, this, &SpeechPanel::stop);
            connect(guard, &QObject::destroyed, this, &SpeechPanel::stop, Qt::UniqueConnection);
            show();
            voicesFilled_ = false;
            controller_->start(object.value(QStringLiteral("title")).toString(),
                               object.value(QStringLiteral("lang")).toString(), paragraphs);
            if (!controller_->isActive()) {  // порожня сторінка або помилка ініціалізації
                emit message(controller_->error().isEmpty() ? QStringLiteral("На сторінці немає тексту для озвучення")
                                                            : controller_->error());
                QObject::disconnect(loadConnection_);
                tab_.clear();
                hide();
            }
        });
}

void SpeechPanel::stop()
{
    if (controller_ && controller_->isActive())
        controller_->stop();  // далі спрацює обробник ended()
}

void SpeechPanel::tabChanged(BrowserTab *current)
{
    if (controller_ && controller_->isActive() && tab_ != current)
        stop();
}

void SpeechPanel::fillVoices()
{
    fillingVoices_ = true;
    const QString wanted = controller_->settings().voice;
    voice_->clear();
    voice_->addItem(QStringLiteral("Голос за замовчуванням"), QString());
    for (const QString &name : controller_->voices())  // голоси, доречні для мови сторінки
        voice_->addItem(name, name);
    const int index = voice_->findData(wanted);
    voice_->setCurrentIndex(index >= 0 ? index : 0);
    fillingVoices_ = false;
}

void SpeechPanel::refresh()
{
    if (!controller_)
        return;
    const auto mode = controller_->mode();
    playPause_->setText(mode == speech::Controller::Mode::Playing ? QStringLiteral("⏸") : QStringLiteral("▶"));
    QString status;
    switch (mode) {
    case speech::Controller::Mode::Loading: status = QStringLiteral("Підготовка синтезатора…"); break;
    case speech::Controller::Mode::Paused: status = QStringLiteral("Пауза"); break;
    default: status = QStringLiteral("Озвучення"); break;
    }
    label_->setText(QStringLiteral("🔊 %1 — %2 (%3/%4)")
                        .arg(controller_->title().isEmpty() ? QStringLiteral("сторінка") : controller_->title().left(60),
                             status)
                        .arg(controller_->index() + 1)
                        .arg(controller_->count()));
}

} // namespace dmu
