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
#include <QTimer>
#include <QSaveFile>
#include <QPointer>
#include <QJsonObject>
#include <QDateTime>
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
    for (QWebEngineProfile *profile : allProfiles()) {
        QWebEngineScriptCollection *collection = profile->scripts();
        for (const QWebEngineScript &script : collection->toList()) {
            if (script.name() == VideoScriptName) collection->remove(script);
        }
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
    for (QWebEngineProfile *profile : allProfiles()) profile->scripts()->insert(script);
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

// Remembers where the playing video of the current page stands (history and smart resuming).
void BrowserWindow::sampleVideo()
{
    static int samples = 0;
    if (++samples % 6 == 0) saveVideoLibrary();  // about every 30 s: a crash loses little
    BrowserTab *tab = currentTab();
    if (!tab || tab->isInternal() || options_.isEphemeral() || !isActiveWindow()) return;
    const QUrl url = tab->url();
    QPointer<BrowserTab> guard(tab);
    tab->page()->runJavaScript(QStringLiteral("window.__dmuVideo ? window.__dmuVideo.snapshot() : ''"), QWebEngineScript::MainWorld,
        [this, guard, url](const QVariant &value) {
            if (!guard || guard != currentTab() || guard->url() != url) return;  // navigated away meanwhile
            const QJsonObject o = QJsonDocument::fromJson(value.toString().toUtf8()).object();
            if (o.isEmpty()) return;
            if (videoLibrary_.record(url, guard->title(), o.value("t").toDouble(-1), o.value("d").toDouble(-1),
                                     QDateTime::currentMSecsSinceEpoch())) {
                videoDirty_ = true;
            }
        });
}

// After a page has loaded: continue the video where it was left (not the very start, not a finished one).
void BrowserWindow::resumeVideo(BrowserTab *tab)
{
    if (!tab || tab->isInternal() || options_.isEphemeral()) return;
    const auto position = videoLibrary_.resumePosition(tab->url());
    if (!position) return;
    QPointer<BrowserTab> guard(tab);
    const double seconds = *position;
    QTimer::singleShot(1500, this, [this, guard, seconds] {  // players create their <video> a little after load
        if (!guard) return;
        guard->page()->runJavaScript(QStringLiteral("window.__dmuVideo ? window.__dmuVideo.resume(%1) : 'none'").arg(seconds, 0, 'f', 1),
            QWebEngineScript::MainWorld, [this, seconds](const QVariant &result) {
                if (result.toString() == QLatin1String("ok")) {
                    statusBar()->showMessage(QStringLiteral("Продовжуємо з %1").arg(video::formatPosition(seconds)), VideoStatusMs);
                }
            });
    });
}

void BrowserWindow::saveVideoLibrary()
{
    if (!videoDirty_ || options_.isEphemeral()) return;
    QSaveFile file(dataRoot_ + QStringLiteral("/video_library.json"));
    if (file.open(QIODevice::WriteOnly) && file.write(videoLibrary_.toJson()) >= 0 && file.commit()) videoDirty_ = false;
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

    // --- favourites and history of videos
    const auto elided = [](const video::VideoEntry &e) {
        const QString title = e.title.isEmpty() ? QUrl(e.url).host() : e.title;
        return title.size() > 60 ? title.left(57) + QStringLiteral("…") : title;
    };
    QMenu *favorites = menu->addMenu(QStringLiteral("Улюблені відео"));
    connect(favorites, &QMenu::aboutToShow, this, [this, favorites, elided] {
        favorites->clear();
        BrowserTab *tab = currentTab();
        const bool usable = tab && !options_.isEphemeral() && !video::VideoLibrary::normalizeUrl(tab->url()).isEmpty();
        QAction *toggle = favorites->addAction(usable && videoLibrary_.isFavorite(tab->url())
            ? QStringLiteral("Прибрати поточне з улюблених") : QStringLiteral("Додати поточне до улюблених"));
        toggle->setEnabled(usable);
        connect(toggle, &QAction::triggered, this, [this] {
            BrowserTab *t = currentTab();
            if (!t) return;
            const bool now = videoLibrary_.toggleFavorite(t->url(), t->title(), QDateTime::currentMSecsSinceEpoch());
            videoDirty_ = true;
            saveVideoLibrary();
            statusBar()->showMessage(now ? QStringLiteral("Додано до улюблених відео") : QStringLiteral("Прибрано з улюблених"), VideoStatusMs);
        });
        favorites->addSeparator();
        const auto list = videoLibrary_.favorites();
        if (list.isEmpty()) favorites->addAction(QStringLiteral("Поки порожньо"))->setEnabled(false);
        for (const video::VideoEntry &entry : list.mid(0, 30)) {
            connect(favorites->addAction(elided(entry)), &QAction::triggered, this, [this, url = entry.url] { openTab(QUrl(url)); });
        }
    });
    QMenu *historyMenu = menu->addMenu(QStringLiteral("Історія переглядів відео"));
    connect(historyMenu, &QMenu::aboutToShow, this, [this, historyMenu, elided] {
        historyMenu->clear();
        const auto list = videoLibrary_.recent(20);
        if (list.isEmpty()) historyMenu->addAction(QStringLiteral("Поки порожньо"))->setEnabled(false);
        for (const video::VideoEntry &entry : list) {
            const QString label = entry.finished ? QStringLiteral("%1 — переглянуто").arg(elided(entry))
                : QStringLiteral("%1 — %2 з %3").arg(elided(entry), video::formatPosition(entry.position), video::formatPosition(entry.duration));
            connect(historyMenu->addAction(label), &QAction::triggered, this, [this, url = entry.url] { openTab(QUrl(url)); });
        }
        historyMenu->addSeparator();
        QAction *clear = historyMenu->addAction(QStringLiteral("Очистити історію відео"));
        clear->setEnabled(!list.isEmpty());
        connect(clear, &QAction::triggered, this, [this] {
            videoLibrary_.clearHistory();
            videoDirty_ = true;
            saveVideoLibrary();
            statusBar()->showMessage(QStringLiteral("Історію відео очищено (улюблені лишилися)"), VideoStatusMs);
        });
    });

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
