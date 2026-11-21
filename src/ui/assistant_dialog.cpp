#include "ui/assistant_dialog.h"

#include "ui/browser_tab.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextCursor>
#include <QVBoxLayout>
#include <QWebEnginePage>
#include <QWebEngineScript>

namespace dmu {

namespace {

QString collectScript()
{
    QFile file(QStringLiteral(":/js/ai_collect.js"));
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(file.readAll())
        .replace(QStringLiteral("__MAX_CHARS__"), QString::number(ai::prompts::MaxPageChars))
        .replace(QStringLiteral("__MAX_SELECTION__"), QString::number(ai::prompts::MaxSelectionChars));
}

bool isWebUrl(const QUrl &url)
{
    const QString scheme = url.scheme().toLower();
    return scheme == QLatin1String("http") || scheme == QLatin1String("https");
}

// Адреса для моделі: без логіна/пароля й фрагмента.
QString publicUrl(const QUrl &url) { return url.toString(QUrl::RemoveUserInfo | QUrl::RemoveFragment); }

} // namespace

AssistantDialog::AssistantDialog(const QString &keyPath, bool readOnlyProfile, QWidget *parent)
    : QDialog(parent), keyStore_(keyPath), client_(this), readOnlyProfile_(readOnlyProfile),
      model_(QString::fromLatin1(ai::models::Default))
{
    setWindowTitle(QStringLiteral("AI-асистент"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    resize(640, 560);

    pageLabel_ = new QLabel(this);
    pageLabel_->setTextFormat(Qt::PlainText);
    pageLabel_->setWordWrap(true);

    summary_ = new QPushButton(ai::modeLabel(ai::Mode::Summary), this);
    facts_ = new QPushButton(ai::modeLabel(ai::Mode::KeyFacts), this);
    notes_ = new QPushButton(ai::modeLabel(ai::Mode::Notes), this);
    explain_ = new QPushButton(ai::modeLabel(ai::Mode::Explain), this);
    explain_->setToolTip(QStringLiteral("Пояснює виділений на сторінці фрагмент (або найскладнішу частину сторінки)"));
    auto *keyButton = new QPushButton(QStringLiteral("Ключ і модель…"), this);

    auto *modes = new QHBoxLayout;
    for (QPushButton *b : {summary_, facts_, notes_, explain_}) modes->addWidget(b);
    modes->addStretch(1);
    modes->addWidget(keyButton);

    output_ = new QPlainTextEdit(this);
    output_->setReadOnly(true);  // звичайний текст: розмітки з відповіді не виконуємо
    output_->setPlaceholderText(QStringLiteral("Оберіть дію або поставте запитання про поточну сторінку."));

    question_ = new QLineEdit(this);
    question_->setPlaceholderText(QStringLiteral("Запитання про сторінку…"));
    question_->setMaxLength(ai::prompts::MaxQuestionChars);
    send_ = new QPushButton(QStringLiteral("Надіслати"), this);
    stop_ = new QPushButton(QStringLiteral("Зупинити"), this);
    stop_->setVisible(false);

    auto *ask = new QHBoxLayout;
    ask->addWidget(question_, 1);
    ask->addWidget(send_);
    ask->addWidget(stop_);

    status_ = new QLabel(this);
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);

    auto *root = new QVBoxLayout(this);
    root->addWidget(pageLabel_);
    root->addLayout(modes);
    root->addWidget(output_, 1);
    root->addLayout(ask);
    root->addWidget(status_);

    connect(summary_, &QPushButton::clicked, this, [this] { this->ask(ai::Mode::Summary, {}); });
    connect(facts_, &QPushButton::clicked, this, [this] { this->ask(ai::Mode::KeyFacts, {}); });
    connect(notes_, &QPushButton::clicked, this, [this] { this->ask(ai::Mode::Notes, {}); });
    connect(explain_, &QPushButton::clicked, this, [this] { this->ask(ai::Mode::Explain, {}); });
    const auto sendQuestion = [this] {
        const QString q = question_->text().trimmed();
        if (q.isEmpty()) return;
        this->ask(ai::Mode::Ask, q);
    };
    connect(send_, &QPushButton::clicked, this, sendQuestion);
    connect(question_, &QLineEdit::returnPressed, this, sendQuestion);
    connect(stop_, &QPushButton::clicked, this, &AssistantDialog::stopRequest);
    connect(keyButton, &QPushButton::clicked, this, &AssistantDialog::openKeyDialog);

    connect(&client_, &ai::Client::text, this, [this](const QString &chunk) {
        answer_ += chunk;
        output_->moveCursor(QTextCursor::End);
        output_->insertPlainText(chunk);
        output_->ensureCursorVisible();
    });
    connect(&client_, &ai::Client::finished, this, &AssistantDialog::finish);
}

AssistantDialog::~AssistantDialog() { client_.cancel(); }

void AssistantDialog::setModel(const QString &model) { model_ = ai::models::normalize(model); }

void AssistantDialog::resetConversation()
{
    client_.cancel();
    setBusy(false);
    history_.clear();
    answer_.clear();
    output_->clear();
}

void AssistantDialog::showFor(BrowserTab *tab)
{
    if (tab != tab_ || (tab && tab->url() != pageUrl_)) resetConversation();
    tab_ = tab;
    pageUrl_ = tab ? tab->url() : QUrl();
    const bool usable = tab && !tab->isInternal() && isWebUrl(tab->url());
    pageLabel_->setText(usable ? tab->title() + QStringLiteral("\n") + publicUrl(tab->url())
                               : QStringLiteral("Асистент працює з веб-сторінками (http/https)."));
    setStatus(keyStore_.has() ? QString() : QStringLiteral("Спершу додайте API-ключ: «Ключ і модель…»."));
    show();
    raise();
    activateWindow();
}

void AssistantDialog::setBusy(bool busy)
{
    busy_ = busy;
    for (QPushButton *b : {summary_, facts_, notes_, explain_, send_}) b->setEnabled(!busy);
    stop_->setVisible(busy);
    question_->setEnabled(!busy);
}

void AssistantDialog::setStatus(const QString &text, bool error)
{
    status_->setText(text);
    status_->setStyleSheet(error ? QStringLiteral("color: #c0392b;") : QString());
}

bool AssistantDialog::ensureReady()
{
    if (!keyStore_.load()) {
        setStatus(QStringLiteral("Потрібен дійсний API-ключ Anthropic."), true);
        openKeyDialog();
        if (!keyStore_.load()) return false;
    }
    if (!consent_) {
        const auto answer = QMessageBox::question(
            this, QStringLiteral("Згода на надсилання тексту"),
            QStringLiteral("Для відповіді текст поточної сторінки (до %1 символів) та ваші запитання буде надіслано до API "
                           "Anthropic за вашим ключем. Не використовуйте асистента на сторінках із конфіденційними даними.\n\n"
                           "Дозволити?").arg(ai::prompts::MaxPageChars));
        if (answer != QMessageBox::Yes) return false;
        consent_ = true;
        emit consentChanged(true);
    }
    return true;
}

void AssistantDialog::ask(ai::Mode mode, const QString &question)
{
    if (busy_) return;
    BrowserTab *tab = tab_.data();
    if (!tab || tab->isInternal() || !isWebUrl(tab->url())) {
        setStatus(QStringLiteral("Асистент працює лише з веб-сторінками (http/https)."), true);
        return;
    }
    if (!ai::throttle::allowed(lastRequestMs_, QDateTime::currentMSecsSinceEpoch())) {
        setStatus(QStringLiteral("Зачекайте секунду перед наступним запитом."));
        return;
    }
    if (!ensureReady()) return;

    // Продовження розмови: те саме посилання й уже є діалог.
    if (mode == ai::Mode::Ask && !history_.isEmpty() && tab->url() == pageUrl_) {
        history_.append(ai::prompts::followUp(question));
        question_->clear();
        sendRequest(ai::modeLabel(mode) + QStringLiteral(": ") + question);
        return;
    }

    setStatus(QStringLiteral("Збираю текст сторінки…"));
    const QUrl requestedUrl = tab->url();
    QPointer<BrowserTab> guard(tab);
    QPointer<AssistantDialog> self(this);
    tab->page()->runJavaScript(collectScript(), QWebEngineScript::ApplicationWorld,
        [self, guard, requestedUrl, mode, question](const QVariant &value) {
            if (!self) return;
            self->onCollected(guard, requestedUrl, mode, question, value);
        });
}

void AssistantDialog::onCollected(const QPointer<BrowserTab> &guard, const QUrl &requestedUrl, ai::Mode mode,
                                  const QString &question, const QVariant &value)
{
    if (!guard || guard->url() != requestedUrl) {  // користувач уже пішов зі сторінки
        setStatus(QStringLiteral("Сторінку змінено, повторіть."), true);
        return;
    }
    const QJsonObject object = QJsonDocument::fromJson(value.toString().toUtf8()).object();
    const ai::Page page{object.value(QStringLiteral("title")).toString(), publicUrl(requestedUrl),
                        object.value(QStringLiteral("text")).toString(), object.value(QStringLiteral("selection")).toString()};
    if (page.text.trimmed().isEmpty() && page.selection.trimmed().isEmpty()) {
        setStatus(QStringLiteral("На сторінці немає тексту для аналізу."), true);
        return;
    }
    if (mode == ai::Mode::Ask) question_->clear();
    beginRequest(mode, question, page);
}

void AssistantDialog::beginRequest(ai::Mode mode, const QString &question, const ai::Page &page)
{
    history_.clear();
    answer_.clear();
    output_->clear();
    pageUrl_ = tab_ ? tab_->url() : QUrl();
    history_.append(ai::prompts::firstMessage(mode, page, question));
    const QString heading = mode == ai::Mode::Ask ? ai::modeLabel(mode) + QStringLiteral(": ") + question.trimmed().left(200)
                                                  : ai::modeLabel(mode);
    sendRequest(heading);
}

void AssistantDialog::sendRequest(const QString &heading)
{
    const auto key = keyStore_.load();
    if (!key) {
        if (!history_.isEmpty() && history_.last().role == QLatin1String("user")) history_.removeLast();
        setStatus(QStringLiteral("Не вдалося прочитати збережений ключ. Додайте його знову."), true);
        return;
    }
    lastRequestMs_ = QDateTime::currentMSecsSinceEpoch();
    answer_.clear();
    if (!output_->toPlainText().isEmpty()) output_->appendPlainText(QString());
    output_->appendPlainText(QStringLiteral("▸ ") + heading);
    output_->appendPlainText(QString());
    setBusy(true);
    setStatus(QStringLiteral("Отримую відповідь…"));
    client_.stream(*key, ai::prompts::requestJson(model_, ai::prompts::trimHistory(history_)));
}

void AssistantDialog::finish(bool ok, const QString &message, bool truncated)
{
    setBusy(false);
    if (ok && !answer_.isEmpty()) {
        history_.append({QStringLiteral("assistant"), answer_});
        if (truncated) output_->appendPlainText(QStringLiteral("\n[Відповідь обрізано через ліміт довжини. Попросіть продовжити.]"));
        setStatus(QString());
        return;
    }
    if (!history_.isEmpty() && history_.last().role == QLatin1String("user")) history_.removeLast();
    const QString text = ok ? QStringLiteral("Порожня відповідь") : message;
    output_->appendPlainText(QStringLiteral("\n⚠ ") + text);
    setStatus(text, true);
}

void AssistantDialog::stopRequest()
{
    client_.cancel();
    if (!history_.isEmpty() && history_.last().role == QLatin1String("user")) history_.removeLast();
    setBusy(false);
    output_->appendPlainText(QStringLiteral("\n[Зупинено]"));
    setStatus(QStringLiteral("Зупинено"));
}

void AssistantDialog::openKeyDialog()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("AI-асистент: ключ і модель"));
    auto *layout = new QVBoxLayout(&dialog);

    auto *keyLabel = new QLabel(&dialog);
    keyLabel->setTextFormat(Qt::PlainText);
    auto *keyMessage = new QLabel(&dialog);
    keyMessage->setTextFormat(Qt::PlainText);
    keyMessage->setWordWrap(true);
    const auto refreshKey = [this, keyLabel] {
        const auto key = keyStore_.load();
        keyLabel->setText(key ? QStringLiteral("Ключ збережено: ") + ai::key::mask(*key) : QStringLiteral("Ключ не збережено"));
    };
    refreshKey();

    auto *edit = new QLineEdit(&dialog);
    edit->setEchoMode(QLineEdit::Password);
    edit->setPlaceholderText(QStringLiteral("sk-ant-…"));
    edit->setMaxLength(300);
    auto *save = new QPushButton(QStringLiteral("Зберегти ключ"), &dialog);
    auto *remove = new QPushButton(QStringLiteral("Видалити ключ"), &dialog);
    auto *keyRow = new QHBoxLayout;
    keyRow->addWidget(edit, 1);
    keyRow->addWidget(save);
    keyRow->addWidget(remove);

    layout->addWidget(new QLabel(QStringLiteral("API-ключ Anthropic зберігається зашифрованим (Windows DPAPI) і не показується повністю."), &dialog));
    layout->addWidget(keyLabel);
    layout->addLayout(keyRow);
    layout->addWidget(keyMessage);
    if (readOnlyProfile_) {
        edit->setEnabled(false);
        save->setEnabled(false);
        remove->setEnabled(false);
        keyMessage->setText(QStringLiteral("У приватному вікні ключ не змінюється: додайте його у звичайному вікні."));
    }

    auto *models = new QComboBox(&dialog);
    for (const auto &choice : ai::models::choices()) models->addItem(choice.second, choice.first);
    const int index = models->findData(model_);
    models->setCurrentIndex(index >= 0 ? index : 0);
    layout->addWidget(new QLabel(QStringLiteral("Модель:"), &dialog));
    layout->addWidget(models);

    auto *consent = new QCheckBox(QStringLiteral("Дозволяю надсилати текст сторінок до API Anthropic"), &dialog);
    consent->setChecked(consent_);
    layout->addWidget(consent);

    auto *close = new QPushButton(QStringLiteral("Закрити"), &dialog);
    layout->addWidget(close, 0, Qt::AlignRight);

    connect(save, &QPushButton::clicked, &dialog, [&, this] {
        const QString key = ai::key::normalize(edit->text());
        if (!ai::key::looksValid(key)) {
            keyMessage->setText(QStringLiteral("Це не схоже на ключ Anthropic (має починатися з sk-ant-)."));
        } else if (!keyStore_.save(key)) {
            keyMessage->setText(QStringLiteral("Не вдалося зберегти ключ (потрібен Windows DPAPI)."));
        } else {
            edit->clear();
            keyMessage->setText(QStringLiteral("Ключ збережено."));
        }
        refreshKey();
    });
    connect(remove, &QPushButton::clicked, &dialog, [&, this] {
        keyMessage->setText(keyStore_.remove() ? QStringLiteral("Ключ видалено.") : QStringLiteral("Не вдалося видалити файл ключа."));
        refreshKey();
    });
    connect(models, &QComboBox::currentIndexChanged, &dialog, [this, models] {
        model_ = ai::models::normalize(models->currentData().toString());
        emit modelChanged(model_);
    });
    connect(consent, &QCheckBox::toggled, &dialog, [this](bool on) {
        consent_ = on;
        emit consentChanged(on);
    });
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.exec();
    setStatus(keyStore_.has() ? QString() : QStringLiteral("Спершу додайте API-ключ: «Ключ і модель…»."));
}

} // namespace dmu
