#include "settings_dialog.h"

#include "core/translate.h"
#include "core/url_utils.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>

namespace dmu {

namespace {
struct Engine { const char *name; const char *templateUrl; };
constexpr Engine Engines[] = {
    {"Google (Україна)", "https://www.google.com.ua/search?q={query}"},
    {"DuckDuckGo", "https://duckduckgo.com/?q={query}"},
    {"Startpage", "https://www.startpage.com/do/search?q={query}"},
    {"Brave Search", "https://search.brave.com/search?q={query}"},
    {"Google (міжнародний)", "https://www.google.com/search?q={query}"},
    {"Bing", "https://www.bing.com/search?q={query}"},
};
constexpr int CustomIndex = static_cast<int>(std::size(Engines));

int engineIndexFor(const QString &templateUrl)
{
    for (int i = 0; i < CustomIndex; ++i) {
        if (templateUrl == QLatin1String(Engines[i].templateUrl)) return i;
    }
    return CustomIndex;
}
} // namespace

SettingsDialog::SettingsDialog(const Settings &current, const Policy &policy,
                               QWidget *parent)
    : QDialog(parent), original_(current)
{
    setWindowTitle(QStringLiteral("Налаштування DMU"));
    resize(560, 0);

    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout;

    homepage_ = new QLineEdit(current.homepage, this);
    homepage_->setPlaceholderText(QStringLiteral("порожньо — стартова сторінка DMU"));
    form->addRow(QStringLiteral("Домашня сторінка"), homepage_);

    searchEngine_ = new QComboBox(this);
    for (const Engine &engine : Engines) searchEngine_->addItem(QString::fromLatin1(engine.name));
    searchEngine_->addItem(QStringLiteral("Інший…"));
    searchEngine_->setCurrentIndex(engineIndexFor(current.searchEngine));
    customSearch_ = new QLineEdit(current.searchEngine, this);
    customSearch_->setPlaceholderText(QStringLiteral("https://example.com/?q={query}"));
    customSearch_->setEnabled(searchEngine_->currentIndex() == CustomIndex);
    form->addRow(QStringLiteral("Пошукова система"), searchEngine_);
    form->addRow(QString(), customSearch_);
    connect(searchEngine_, &QComboBox::currentIndexChanged, this, [this](int index) {
        customSearch_->setEnabled(index == CustomIndex);
        if (index < CustomIndex) customSearch_->setText(QString::fromLatin1(Engines[index].templateUrl));
    });

    translateTarget_ = new QComboBox(this);
    for (const translate::Language &language : translate::languages()) {
        translateTarget_->addItem(language.name, language.code);
    }
    translateTarget_->setCurrentIndex(std::max(0, translateTarget_->findData(current.translateTarget)));
    form->addRow(QStringLiteral("Мова перекладу сторінок"), translateTarget_);

    const auto check = [this](const QString &text, bool value) {
        auto *box = new QCheckBox(text, this);
        box->setChecked(value);
        return box;
    };
    httpsOnly_ = check(QStringLiteral("Лише HTTPS (автоматично оновлювати http → https)"), current.httpsOnly);
    httpsExceptions_ = new QLineEdit(current.httpsExceptions.join(QStringLiteral(", ")), this);
    httpsExceptions_->setPlaceholderText(QStringLiteral("винятки для HTTP: intranet.corp, device.lan"));
    sendGpc_ = check(QStringLiteral("Надсилати Global Privacy Control та Do-Not-Track"), current.sendGpc);
    blockTrackers_ = check(QStringLiteral("Блокувати трекери та рекламні домени"), current.blockTrackers);
    blockThirdPartyCookies_ = check(QStringLiteral("Блокувати сторонні cookies"), current.blockThirdPartyCookies);
    restoreSession_ = check(QStringLiteral("Відновлювати вкладки при запуску"), current.restoreSession);
    askDownload_ = check(QStringLiteral("Питати, куди зберігати файли"), current.askDownloadLocation);
    advancedDownloads_ = check(QStringLiteral("Розширений менеджер завантажень (частини, пауза, черга, ліміт; не діє в Tor-вікнах)"),
                               current.advancedDownloads);
    downloadAutoSort_ = check(QStringLiteral("Розкладати завантажені файли за типом (Завантаження/DMU/Зображення, Відео…)"),
                              current.downloadAutoSort);
    const auto spin = [this](int min, int max, int value, const QString &suffix) {
        auto *box = new QSpinBox(this);
        box->setRange(min, max);
        box->setSuffix(suffix);
        box->setValue(value);
        return box;
    };
    downloadParts_ = spin(1, 8, current.downloadParts, QStringLiteral(" част."));
    downloadConcurrent_ = spin(1, 5, current.downloadConcurrent, QStringLiteral(" файл."));
    downloadLimit_ = spin(0, 100000, current.downloadLimitKbps, QStringLiteral(" КБ/с"));
    downloadLimit_->setSpecialValueText(QStringLiteral("без обмеження"));
    const auto syncDownloadControls = [this] {
        const bool on = advancedDownloads_->isChecked() && advancedDownloads_->isEnabled();
        for (QWidget *w : {static_cast<QWidget *>(downloadParts_), static_cast<QWidget *>(downloadConcurrent_),
                           static_cast<QWidget *>(downloadLimit_), static_cast<QWidget *>(downloadAutoSort_)})
            w->setEnabled(on);
    };
    connect(advancedDownloads_, &QCheckBox::toggled, this, syncDownloadControls);
    clearOnExit_ = check(QStringLiteral("Очищати cookies і кеш при виході"), current.clearDataOnExit);
    webgl_ = check(QStringLiteral("WebGL (вимкніть для менш унікального відбитка)"), current.webglEnabled);
    fingerprint_ = check(QStringLiteral("Захист від fingerprinting (шум у canvas/audio/WebGL, узагальнені параметри; діє для нових сторінок)"),
                         current.fingerprintProtection);
    approxLocation_ = check(QStringLiteral("Наближена геолокація (сайти бачать координати з точністю ~1,5 км)"),
                            current.approximateLocation);
    autoRevoke_ = new QSpinBox(this);
    autoRevoke_->setRange(0, 365);
    autoRevoke_->setSpecialValueText(QStringLiteral("вимкнено"));
    autoRevoke_->setSuffix(QStringLiteral(" дн."));
    autoRevoke_->setValue(current.permissionAutoRevokeDays);
    translateOffer_ = check(QStringLiteral("Пропонувати переклад сторінок іншою мовою (текст сторінки йде в Google Translate)"),
                            current.translateOffer);
    sleepingTabs_ = check(QStringLiteral("Сплячі вкладки: заморожувати фонові вкладки (економія пам'яті й батареї)"),
                          current.sleepingTabs);
    sleepAfter_ = new QSpinBox(this);
    sleepAfter_->setRange(1, 240);
    sleepAfter_->setSuffix(QStringLiteral(" хв"));
    sleepAfter_->setValue(current.sleepAfterMinutes);
    form->addRow(QStringLiteral("Присипляти вкладку після"), sleepAfter_);
    sleepAfter_->setEnabled(current.sleepingTabs);
    connect(sleepingTabs_, &QCheckBox::toggled, sleepAfter_, &QWidget::setEnabled);
    mouseGestures_ = check(QStringLiteral("Жести миші: права кнопка + рух (← назад, → вперед, ↑ оновити, ↓ нова вкладка, ↓→ закрити)"),
                           current.mouseGestures);
    extensionsEnabled_ = check(QStringLiteral("Дозволити розширення (скрипти на сторінках; лише звичайні вікна)"),
                               current.extensionsEnabled);

    for (auto *box : {httpsOnly_, sendGpc_, blockTrackers_, blockThirdPartyCookies_,
                      restoreSession_, askDownload_, clearOnExit_, webgl_, fingerprint_, approxLocation_,
                      translateOffer_, extensionsEnabled_, sleepingTabs_, mouseGestures_}) {
        form->addRow(box);
        if (box == httpsOnly_) form->addRow(httpsExceptions_);
    }
    form->addRow(advancedDownloads_);
    form->addRow(QStringLiteral("Частин на один файл"), downloadParts_);
    form->addRow(QStringLiteral("Файлів одночасно"), downloadConcurrent_);
    form->addRow(QStringLiteral("Загальний ліміт швидкості"), downloadLimit_);
    form->addRow(downloadAutoSort_);
    form->addRow(QStringLiteral("Скидати невикористані дозволи сайтів через"), autoRevoke_);
    layout->addLayout(form);

    // Policy-locked values are shown but cannot be changed.
    const auto lock = [](QWidget *widget) {
        widget->setEnabled(false);
        widget->setToolTip(QStringLiteral("Керується політикою організації"));
    };
    if (policy.homepage) lock(homepage_);
    if (policy.searchEngine) { lock(searchEngine_); lock(customSearch_); }
    if (policy.httpsOnly) { lock(httpsOnly_); lock(httpsExceptions_); }
    if (policy.clearDataOnExit) lock(clearOnExit_);
    if (!policy.allowDownloads) {
        lock(askDownload_);
        lock(advancedDownloads_);
    }
    syncDownloadControls();
    if (!policy.allowHistory) lock(restoreSession_);

    auto *clearNow = new QPushButton(QStringLiteral("Очистити дані перегляду зараз…"), this);
    layout->addWidget(clearNow);
    connect(clearNow, &QPushButton::clicked, this, [this] {
        const auto answer = QMessageBox::question(
            this, windowTitle(),
            QStringLiteral("Видалити cookies, кеш та історію?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer == QMessageBox::Yes) emit clearBrowsingDataRequested();
    });

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void SettingsDialog::accept()
{
    const QString engine = customSearch_->text().trimmed();
    if (!url::isValidSearchTemplate(engine)) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral(
            "Пошуковий URL має бути https і містити {query}."));
        return;
    }
    const QString home = homepage_->text().trimmed();
    if (!home.isEmpty() && url::fromUserInput(home, engine).host().isEmpty()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Некоректна домашня сторінка."));
        return;
    }
    QDialog::accept();
}

Settings SettingsDialog::result() const
{
    Settings s = original_;
    // Normalise to a fully-qualified URL so the stored value is unambiguous.
    const QString home = homepage_->text().trimmed();
    s.homepage = home.isEmpty() ? QString()
        : url::fromUserInput(home, customSearch_->text()).toString();
    s.searchEngine = customSearch_->text().trimmed();
    s.httpsOnly = httpsOnly_->isChecked();
    s.httpsExceptions = httpsExceptions_->text().split(QRegularExpression("[,;\\s]+"), Qt::SkipEmptyParts);
    s.sendGpc = sendGpc_->isChecked();
    s.blockTrackers = blockTrackers_->isChecked();
    s.blockThirdPartyCookies = blockThirdPartyCookies_->isChecked();
    s.restoreSession = restoreSession_->isChecked();
    s.askDownloadLocation = askDownload_->isChecked();
    s.advancedDownloads = advancedDownloads_->isChecked();
    s.downloadParts = downloadParts_->value();
    s.downloadConcurrent = downloadConcurrent_->value();
    s.downloadLimitKbps = downloadLimit_->value();
    s.downloadAutoSort = downloadAutoSort_->isChecked();
    s.clearDataOnExit = clearOnExit_->isChecked();
    s.webglEnabled = webgl_->isChecked();
    s.fingerprintProtection = fingerprint_->isChecked();
    s.approximateLocation = approxLocation_->isChecked();
    s.permissionAutoRevokeDays = autoRevoke_->value();
    s.translateTarget = translateTarget_->currentData().toString();
    s.translateOffer = translateOffer_->isChecked();
    s.extensionsEnabled = extensionsEnabled_->isChecked();
    s.sleepingTabs = sleepingTabs_->isChecked();
    s.mouseGestures = mouseGestures_->isChecked();
    s.sleepAfterMinutes = sleepAfter_->value();
    return s;
}

} // namespace dmu
