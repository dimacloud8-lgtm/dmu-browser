#include "browser_window.h"

#include "browser_tab.h"
#include "tab_widget.h"
#include "core/subtitles.h"
#include "core/video.h"

#include <QActionGroup>
#include <QMessageBox>
#include <QJsonDocument>
#include <QJsonArray>
#include <QInputDialog>
#include <QFileInfo>
#include <QFileDialog>
#include <QFile>
#include <QMenu>
#include <QStatusBar>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineScript>
#include <QWebEngineScriptCollection>

namespace dmu {

namespace {
constexpr int VideoStatusMs = 3000;
const QString VideoScriptName = QStringLiteral("dmu-video");
}

// Сценарій плеєра працює в усіх кадрах кожної сторінки (resources/js/video_player.js): запам'ятована швидкість,
// авто-повноекранний режим, жести колесом у повному екрані. Параметри підставляються з налаштувань.
void BrowserWindow::applyVideoScript()
{
    QWebEngineScriptCollection *collection = profile_->scripts();
    for (const QWebEngineScript &script : collection->toList()) {
        if (script.name() == VideoScriptName) collection->remove(script);
    }
    QFile file(QStringLiteral(":/js/video_player.js"));
    if (!file.open(QIODevice::ReadOnly)) return;
    QWebEngineScript script;
    script.setName(VideoScriptName);
    script.setSourceCode(video::buildScript(QString::fromUtf8(file.readAll()), settings_.videoRate,
                                            settings_.videoAutoFullscreen, settings_.videoGestures, subtitleStyle()));
    script.setInjectionPoint(QWebEngineScript::DocumentReady);
    script.setWorldId(QWebEngineScript::MainWorld);
    script.setRunsOnSubFrames(true);
    collection->insert(script);
}

// Нова конфігурація для вже відкритих сторінок (скрипт сам передає її вкладеним кадрам).
void BrowserWindow::pushVideoConfig()
{
    const QString call = QStringLiteral("window.__dmuVideo && window.__dmuVideo.configure(%1, %2, %3)")
                             .arg(settings_.videoAutoFullscreen ? QStringLiteral("true") : QStringLiteral("false"))
                             .arg(QString::number(video::clampRate(settings_.videoRate) / 100.0, 'f', 2))
                             .arg(settings_.videoGestures ? QStringLiteral("true") : QStringLiteral("false"));
    const QString subs = video::subtitleCall(subtitleStyle());
    for (int i = 0; i < tabs_->count(); ++i) {
        const BrowserTab *tab = tabAt(i);
        if (!tab || tab->isInternal()) continue;
        tab->page()->runJavaScript(call, QWebEngineScript::MainWorld);
        tab->page()->runJavaScript(subs, QWebEngineScript::MainWorld);
    }
}

video::SubtitleStyle BrowserWindow::subtitleStyle() const
{
    return {settings_.subtitleAuto, settings_.subtitleLang, settings_.subtitleSize, settings_.subtitleColor, settings_.subtitleBackground};
}

// Adds subtitles from an .srt / .vtt file to the video of the current page (optionally shifted in time).
void BrowserWindow::loadSubtitleFile()
{
    BrowserTab *tab = currentTab();
    if (!tab || tab->isInternal()) return;
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Субтитри"), {},
        QStringLiteral("Субтитри (*.srt *.vtt *.txt);;Усі файли (*.*)"));
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > subtitles::MaxFileBytes) {
        QMessageBox::warning(this, QStringLiteral("DMU"), QStringLiteral("Файл субтитрів не вдалося прочитати (до 4 МБ)."));
        return;
    }
    const auto cues = subtitles::parseSubtitles(file.readAll());
    if (!cues) {
        QMessageBox::warning(this, QStringLiteral("DMU"), QStringLiteral("У файлі немає розпізнаних субтитрів (потрібен .srt або .vtt)."));
        return;
    }
    bool ok = false;
    const double seconds = QInputDialog::getDouble(this, QStringLiteral("Зсув субтитрів"),
        QStringLiteral("Зсув у секундах (додатний — пізніше, від’ємний — раніше; 0 — без зсуву):"), 0.0, -3600.0, 3600.0, 1, &ok);
    if (!ok) return;
    const QString vtt = subtitles::toWebVtt(*cues, qRound64(seconds * 1000.0));
    const auto literal = [](const QString &text) {
        return QString::fromUtf8(QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact)).mid(1).chopped(1);  // "…" with escapes
    };
    const QString call = QStringLiteral("window.__dmuVideo ? window.__dmuVideo.addSubtitles(%1, %2, %3) : 'none'")
                             .arg(literal(vtt), literal(QFileInfo(path).completeBaseName().left(60)), literal(settings_.subtitleLang));
    const int count = static_cast<int>(cues->size());
    tab->page()->runJavaScript(call, QWebEngineScript::MainWorld, [this, count](const QVariant &result) {
        const QString value = result.toString();
        statusBar()->showMessage(value == QLatin1String("ok") ? QStringLiteral("Субтитри додано: %1 реплік").arg(count)
            : value == QLatin1String("none") ? QStringLiteral("На сторінці немає відео, до якого можна додати субтитри")
            : QStringLiteral("Сайт не дозволяє додати субтитри (політика безпеки сторінки)"), VideoStatusMs);
    });
}

void BrowserWindow::setVideoRate(int percent)
{
    userSettings_.videoRate = video::clampRate(percent);
    settings_ = applyPolicy(userSettings_, policy_);
    saveSettings(dataRoot_ + QStringLiteral("/settings.ini"), userSettings_);
    applyVideoScript();
    pushVideoConfig();
    statusBar()->showMessage(QStringLiteral("Швидкість відео: %1").arg(video::rateLabel(userSettings_.videoRate)), VideoStatusMs);
}

void BrowserWindow::toggleVideoPip()
{
    BrowserTab *tab = currentTab();
    if (!tab || tab->isInternal()) return;
    tab->page()->runJavaScript(QStringLiteral("window.__dmuVideo ? window.__dmuVideo.pip() : 'none'"), QWebEngineScript::MainWorld,
                               [this](const QVariant &result) {
        const QString text = video::pipMessage(result.toString());
        if (!text.isEmpty()) statusBar()->showMessage(text, VideoStatusMs);
    });
}

void BrowserWindow::buildVideoMenu(QMenu *parent)
{
    QMenu *menu = parent->addMenu(QStringLiteral("Відео"));
    auto *group = new QActionGroup(menu);
    group->setExclusive(true);
    QList<QAction *> rateActions;
    for (const int preset : video::ratePresets()) {
        QAction *action = menu->addAction(QStringLiteral("Швидкість %1").arg(video::rateLabel(preset)));
        action->setCheckable(true);
        action->setData(preset);
        group->addAction(action);
        connect(action, &QAction::triggered, this, [this, preset] { setVideoRate(preset); });
        rateActions.append(action);
    }
    menu->addSeparator();
    menu->addAction(createAction(QStringLiteral("Швидше"), QKeySequence(Qt::ALT | Qt::Key_BracketRight),
                                 [this] { setVideoRate(video::stepRate(settings_.videoRate, 1)); }));
    menu->addAction(createAction(QStringLiteral("Повільніше"), QKeySequence(Qt::ALT | Qt::Key_BracketLeft),
                                 [this] { setVideoRate(video::stepRate(settings_.videoRate, -1)); }));
    menu->addSeparator();

    QAction *autoFullscreen = menu->addAction(QStringLiteral("Повний екран при запуску відео"));
    autoFullscreen->setCheckable(true);
    connect(autoFullscreen, &QAction::triggered, this, [this](bool on) {
        userSettings_.videoAutoFullscreen = on;
        settings_ = applyPolicy(userSettings_, policy_);
        saveSettings(dataRoot_ + QStringLiteral("/settings.ini"), userSettings_);
        applyVideoScript();
        pushVideoConfig();
    });
    QAction *gestures = menu->addAction(QStringLiteral("Жести колесом у повному екрані (гучність · Shift: перемотування · Ctrl: яскравість)"));
    gestures->setCheckable(true);
    connect(gestures, &QAction::triggered, this, [this](bool on) {
        userSettings_.videoGestures = on;
        settings_ = applyPolicy(userSettings_, policy_);
        saveSettings(dataRoot_ + QStringLiteral("/settings.ini"), userSettings_);
        applyVideoScript();
        pushVideoConfig();
    });
    menu->addSeparator();

    // --- subtitles: automatic track by language, look of the cues, own subtitle files
    QMenu *subs = menu->addMenu(QStringLiteral("Субтитри"));
    const auto changeSubs = [this](const std::function<void(Settings &)> &change) {
        change(userSettings_);
        settings_ = applyPolicy(userSettings_, policy_);
        saveSettings(dataRoot_ + QStringLiteral("/settings.ini"), userSettings_);
        applyVideoScript();
        pushVideoConfig();
    };
    QAction *subAuto = subs->addAction(QStringLiteral("Вмикати автоматично за мовою"));
    subAuto->setCheckable(true);
    connect(subAuto, &QAction::triggered, this, [changeSubs](bool on) { changeSubs([on](Settings &s) { s.subtitleAuto = on; }); });
    const auto addChoices = [&](QMenu *submenu, const QString &title, const QList<QPair<QString, QVariant>> &items,
                                const std::function<void(Settings &, const QVariant &)> &apply) {
        QMenu *m = submenu->addMenu(title);
        auto *g = new QActionGroup(m);
        QList<QAction *> actions;
        for (const auto &item : items) {
            QAction *a = m->addAction(item.first);
            a->setCheckable(true);
            a->setData(item.second);
            g->addAction(a);
            connect(a, &QAction::triggered, this, [changeSubs, apply, value = item.second] { changeSubs([apply, value](Settings &s) { apply(s, value); }); });
            actions.append(a);
        }
        return actions;
    };
    const auto languages = addChoices(subs, QStringLiteral("Мова"),
        {{QStringLiteral("Українська"), "uk"}, {QStringLiteral("English"), "en"}, {QStringLiteral("Polski"), "pl"},
         {QStringLiteral("Deutsch"), "de"}, {QStringLiteral("Français"), "fr"}, {QStringLiteral("Español"), "es"}},
        [](Settings &s, const QVariant &v) { s.subtitleLang = v.toString(); });
    const auto sizes = addChoices(subs, QStringLiteral("Розмір"),
        {{QStringLiteral("75 %"), 75}, {QStringLiteral("100 %"), 100}, {QStringLiteral("125 %"), 125},
         {QStringLiteral("150 %"), 150}, {QStringLiteral("200 %"), 200}},
        [](Settings &s, const QVariant &v) { s.subtitleSize = v.toInt(); });
    const auto colors = addChoices(subs, QStringLiteral("Колір"),
        {{QStringLiteral("Білий"), "white"}, {QStringLiteral("Жовтий"), "yellow"}, {QStringLiteral("Блакитний"), "cyan"},
         {QStringLiteral("Зелений"), "green"}},
        [](Settings &s, const QVariant &v) { s.subtitleColor = v.toString(); });
    const auto backgrounds = addChoices(subs, QStringLiteral("Фон"),
        {{QStringLiteral("Без фону"), 0}, {QStringLiteral("Легкий"), 40}, {QStringLiteral("Середній"), 60}, {QStringLiteral("Щільний"), 85}},
        [](Settings &s, const QVariant &v) { s.subtitleBackground = v.toInt(); });
    subs->addSeparator();
    subs->addAction(createAction(QStringLiteral("Завантажити субтитри з файлу…"), {}, [this] { loadSubtitleFile(); }));
    connect(subs, &QMenu::aboutToShow, this, [this, subAuto, languages, sizes, colors, backgrounds] {
        subAuto->setChecked(settings_.subtitleAuto);
        for (QAction *a : languages) a->setChecked(a->data().toString() == settings_.subtitleLang);
        for (QAction *a : sizes) a->setChecked(a->data().toInt() == settings_.subtitleSize);
        for (QAction *a : colors) a->setChecked(a->data().toString() == settings_.subtitleColor);
        for (QAction *a : backgrounds) a->setChecked(a->data().toInt() == settings_.subtitleBackground);
    });
    menu->addSeparator();
    menu->addAction(createAction(QStringLiteral("Відео поверх інших вікон"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V),
                                 [this] { toggleVideoPip(); }));

    connect(menu, &QMenu::aboutToShow, this, [this, rateActions, autoFullscreen, gestures] {
        for (QAction *action : rateActions) action->setChecked(action->data().toInt() == settings_.videoRate);
        autoFullscreen->setChecked(settings_.videoAutoFullscreen);
        gestures->setChecked(settings_.videoGestures);
    });
}

} // namespace dmu
