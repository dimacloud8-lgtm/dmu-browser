#include "core/speech.h"

#include <QRegularExpression>
#include <algorithm>

namespace dmu::speech {

// --- План -------------------------------------------------------------------

QList<Item> Plan::build(const QStringList &paragraphs, int maxLen)
{
    static const QRegularExpression spaces(QStringLiteral("\\s+"));
    QList<Item> out;
    int budget = MaxChars;
    const qsizetype limit = std::min<qsizetype>(paragraphs.size(), MaxParagraphs);
    for (qsizetype index = 0; index < limit; ++index) {
        QString text = paragraphs[index];
        text.replace(spaces, QStringLiteral(" "));
        text = text.trimmed();
        const bool hasWord = std::any_of(text.cbegin(), text.cend(), [](QChar c) { return c.isLetterOrNumber(); });
        if (text.isEmpty() || budget <= 0 || !hasWord)
            continue;
        budget -= static_cast<int>(text.size());
        for (const QString &part : splitLong(text, maxLen))
            out.append(Item{static_cast<int>(index), part});
    }
    return out;
}

QStringList Plan::splitLong(const QString &text, int maxLen)
{
    if (text.size() <= maxLen)
        return {text};
    static const QRegularExpression sentenceEnd(QStringLiteral("[.!?…]\\s"));
    QStringList parts;
    QString rest = text;
    while (rest.size() > maxLen) {
        const QString window = rest.left(maxLen);
        int cut = -1;
        auto it = sentenceEnd.globalMatch(window);
        while (it.hasNext())
            cut = static_cast<int>(it.next().capturedEnd() - 1);  // індекс пробілу після розділового знака
        if (cut < maxLen / 3)
            cut = static_cast<int>(window.lastIndexOf(QLatin1Char(' ')));
        if (cut < maxLen / 3)
            cut = maxLen - 1;
        parts.append(rest.left(cut + 1).trimmed());
        rest = rest.mid(cut + 1).trimmed();
    }
    if (!rest.isEmpty())
        parts.append(rest);
    parts.removeAll(QString());
    return parts;
}

int Plan::nextParagraph(const QList<Item> &items, int index)
{
    if (index < 0 || index >= items.size())
        return -1;
    const int para = items[index].para;
    for (int i = 0; i < items.size(); ++i)
        if (items[i].para > para)
            return i;
    return -1;
}

int Plan::previousParagraph(const QList<Item> &items, int index)
{
    if (index < 0 || index >= items.size())
        return 0;
    const int para = items[index].para;
    int start = 0;
    while (start < items.size() && items[start].para != para)
        ++start;
    if (index > start)
        return start;
    if (start - 1 < 0)
        return 0;
    const int prev = items[start - 1].para;
    for (int i = 0; i < items.size(); ++i)
        if (items[i].para == prev)
            return i;
    return 0;
}

int Plan::indexOfParagraph(const QList<Item> &items, int para)
{
    for (int i = 0; i < items.size(); ++i)
        if (items[i].para >= para)
            return i;
    return 0;
}

// --- Швидкість --------------------------------------------------------------

const QList<int> &Rate::steps()
{
    static const QList<int> list{50, 75, 100, 125, 150, 175, 200, 250, 300};
    return list;
}

int Rate::step(int current, int delta)
{
    const QList<int> &s = steps();
    int i = -1;
    for (int k = 0; k < s.size(); ++k) {
        if (s[k] >= current) {
            i = k;
            break;
        }
    }
    if (i < 0)
        i = static_cast<int>(s.size()) - 1;
    const int base = s[i] == current ? i : (delta > 0 ? i - 1 : i);
    return s[std::clamp(base + delta, 0, static_cast<int>(s.size()) - 1)];
}

double Rate::toQtRate(int percent)
{
    const int p = std::clamp(percent, Min, Max);
    return p <= 100 ? (p - 100) / 50.0 : (p - 100) / 200.0;
}

double Rate::toQtPitch(int percent)
{
    return (std::clamp(percent, 50, 200) - 100) / 100.0;
}

// --- Автомат ----------------------------------------------------------------

Controller::Controller(Backend *backend, QObject *parent) : QObject(parent), backend_(backend)
{
    connect(backend_, &Backend::initialized, this, &Controller::onInitialized);
    connect(backend_, &Backend::finished, this, &Controller::onFinished);
    connect(backend_, &Backend::failed, this, &Controller::onFailed);
}

void Controller::start(const QString &title, const QString &lang, const QStringList &paragraphs, int fromPara)
{
    stopInternal(false);
    items_ = Plan::build(paragraphs);
    if (items_.isEmpty()) {
        error_ = QStringLiteral("На сторінці немає тексту для озвучення");
        changeMode(Mode::Idle);
        return;
    }
    title_ = title;
    lang_ = lang;
    index_ = Plan::indexOfParagraph(items_, fromPara);
    lastPara_ = -1;
    error_.clear();
    ++generation_;
    changeMode(Mode::Loading);
    if (backend_->isReady()) {
        speakCurrent();
    } else if (!initializing_) {
        initializing_ = true;
        backend_->initialize();
    }
    // Якщо ініціалізація вже триває, читання почнеться з її завершення: стан Loading зберігається.
}

void Controller::onInitialized(bool ok)
{
    initializing_ = false;
    if (!ok) {
        error_ = QStringLiteral("Синтезатор мовлення недоступний");
        stopInternal(true);
        return;
    }
    if (mode_ == Mode::Loading)  // зупинено, поки синтезатор ініціалізувався — нічого не читаємо
        speakCurrent();
}

void Controller::pause()
{
    if (mode_ != Mode::Playing)
        return;
    ++generation_;
    backend_->stop();
    changeMode(Mode::Paused);
}

void Controller::resume()
{
    if (mode_ != Mode::Paused)
        return;
    ++generation_;
    changeMode(Mode::Playing);
    speakCurrent();
}

void Controller::next()
{
    const int target = Plan::nextParagraph(items_, index_);
    if (target < 0)
        stop();
    else
        jump(target);
}

void Controller::previous()
{
    if (!items_.isEmpty())
        jump(Plan::previousParagraph(items_, index_));
}

void Controller::stop() { stopInternal(true); }

void Controller::applySettings()
{
    if (mode_ == Mode::Playing) {
        ++generation_;
        speakCurrent();
    }
}

void Controller::jump(int target)
{
    index_ = std::clamp(target, 0, std::max(0, static_cast<int>(items_.size()) - 1));
    lastPara_ = -1;
    ++generation_;
    if (mode_ == Mode::Playing)
        speakCurrent();
    else
        emit paragraphStarted(currentParagraph());
}

void Controller::changeMode(Mode mode)
{
    mode_ = mode;
    emit modeChanged(mode);
    const bool active = mode != Mode::Idle;
    if (active != wasActive_) {
        wasActive_ = active;
        emit activeChanged(active);
    }
}

void Controller::stopInternal(bool notify)
{
    ++generation_;
    backend_->stop();
    const bool had = mode_ != Mode::Idle;
    changeMode(Mode::Idle);
    if (notify && had)
        emit ended();
}

void Controller::speakCurrent()
{
    if (index_ < 0 || index_ >= items_.size()) {
        stopInternal(true);
        return;
    }
    const Item item = items_[index_];
    changeMode(Mode::Playing);
    if (item.para != lastPara_) {
        lastPara_ = item.para;
        emit paragraphStarted(item.para);
        if (mode_ != Mode::Playing)  // обробник міг зупинити читання
            return;
    }
    if (!backend_->speak(item.text, settings_.rate, settings_.pitch, settings_.voice, lang_, tokenFor(index_))) {
        error_ = QStringLiteral("Не вдалося озвучити текст");
        stopInternal(true);
    }
}

void Controller::onFinished(quint64 token)
{
    // Відповіді застарілих фрагментів (після паузи чи переходу) ігноруються.
    if (token != tokenFor(index_) || mode_ != Mode::Playing)
        return;
    ++index_;
    if (index_ >= items_.size())
        stopInternal(true);
    else
        speakCurrent();
}

void Controller::onFailed(quint64 token)
{
    if (token != tokenFor(index_))
        return;
    error_ = QStringLiteral("Помилка синтезатора мовлення");
    stopInternal(true);
}

} // namespace dmu::speech
