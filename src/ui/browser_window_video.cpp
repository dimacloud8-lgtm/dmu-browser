#include "browser_window.h"

#include "browser_tab.h"
#include "tab_widget.h"
#include "core/video.h"

#include <QActionGroup>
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
                                            settings_.videoAutoFullscreen, settings_.videoGestures));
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
    for (int i = 0; i < tabs_->count(); ++i) {
        const BrowserTab *tab = tabAt(i);
        if (tab && !tab->isInternal()) tab->page()->runJavaScript(call, QWebEngineScript::MainWorld);
    }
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
    menu->addAction(createAction(QStringLiteral("Відео поверх інших вікон"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V),
                                 [this] { toggleVideoPip(); }));

    connect(menu, &QMenu::aboutToShow, this, [this, rateActions, autoFullscreen, gestures] {
        for (QAction *action : rateActions) action->setChecked(action->data().toInt() == settings_.videoRate);
        autoFullscreen->setChecked(settings_.videoAutoFullscreen);
        gestures->setChecked(settings_.videoGestures);
    });
}

} // namespace dmu
