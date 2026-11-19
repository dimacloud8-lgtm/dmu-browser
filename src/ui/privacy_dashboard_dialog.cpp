#include "privacy_dashboard_dialog.h"

#include "data/permission_store.h"
#include "privacy/privacy_score.h"
#include "privacy/privacy_stats.h"
#include "privacy/site_utils.h"
#include "privacy/stats_store.h"

#include <QComboBox>
#include <QDate>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace dmu {

namespace {
using privacy::Counts;

QColor gradeColor(privacy::Grade grade)
{
    switch (grade) {
    case privacy::Grade::A: return QColor(0x2E, 0x9E, 0x5B);
    case privacy::Grade::B: return QColor(0x7C, 0xB3, 0x42);
    case privacy::Grade::C: return QColor(0xF2, 0xA9, 0x00);
    case privacy::Grade::D: return QColor(0xEF, 0x6C, 0x00);
    case privacy::Grade::F: return QColor(0xD3, 0x2F, 0x2F);
    }
    return Qt::gray;
}

privacy::PrivacyScore scoreOf(const privacy::SiteSummary &site, int sensitivePermissions = 0)
{
    privacy::SiteSignals s;
    s.secure = site.counts.insecurePages == 0;
    s.trackersBlocked = site.counts.trackers;
    s.adsBlocked = site.counts.ads;
    s.thirdPartyHosts = static_cast<int>(site.thirdParties.size());
    s.thirdPartyCookies = site.counts.cookies;
    s.fingerprintAttempts = site.counts.fingerprint;
    s.sensitivePermissions = sensitivePermissions;
    return privacy::computeScore(s);
}

class BarChart final : public QWidget
{
public:
    explicit BarChart(QWidget *parent = nullptr) : QWidget(parent) { setMinimumHeight(110); }

    void setSeries(QList<std::pair<QString, Counts>> series)
    {
        series_ = std::move(series);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (series_.isEmpty()) return;
        int maxValue = 1;
        for (const auto &entry : series_) maxValue = std::max(maxValue, entry.second.blocked());
        const QRect area = rect().adjusted(4, 4, -4, -18);
        const double slot = static_cast<double>(area.width()) / series_.size();
        const QColor track = palette().color(QPalette::Mid);
        const QColor bar = palette().color(QPalette::Highlight);
        for (int i = 0; i < series_.size(); ++i) {
            const double x = area.left() + i * slot + slot * 0.15;
            const double w = slot * 0.7;
            p.fillRect(QRectF(x, area.top(), w, area.height()), QColor(track.red(), track.green(), track.blue(), 40));
            const double h = area.height() * series_[i].second.blocked() / maxValue;
            p.fillRect(QRectF(x, area.bottom() - h, w, h), bar);
        }
        p.setPen(palette().color(QPalette::Text));
        p.drawText(QRect(area.left(), area.bottom() + 2, area.width(), 14), Qt::AlignLeft,
                   series_.first().first.right(5));
        p.drawText(QRect(area.left(), area.bottom() + 2, area.width(), 14), Qt::AlignRight,
                   series_.last().first.right(5));
    }

private:
    QList<std::pair<QString, Counts>> series_;
};
} // namespace

PrivacyDashboardDialog::PrivacyDashboardDialog(privacy::PrivacyStatsStore *stats, const PermissionStore *permissions,
                                               const QUrl &currentUrl, QWidget *parent)
    : QDialog(parent), stats_(stats), permissions_(permissions), currentUrl_(currentUrl)
{
    setWindowTitle(QStringLiteral("Панель приватності"));
    resize(640, 640);
    auto *layout = new QVBoxLayout(this);

    range_ = new QComboBox(this);
    range_->addItem(QStringLiteral("Сьогодні"));
    range_->addItem(QStringLiteral("Цей місяць"));
    layout->addWidget(range_);

    summary_ = new QLabel(this);
    summary_->setTextFormat(Qt::RichText);
    layout->addWidget(summary_);

    layout->addWidget(new QLabel(QStringLiteral("Заблоковано за 14 днів"), this));
    auto *chart = new BarChart(this);
    chart_ = chart;
    layout->addWidget(chart);

    current_ = new QLabel(this);
    current_->setWordWrap(true);
    current_->setTextFormat(Qt::RichText);
    layout->addWidget(current_);

    layout->addWidget(new QLabel(QStringLiteral("Сайти з найбільшою активністю"), this));
    table_ = new QTableWidget(0, 5, this);
    table_->setHorizontalHeaderLabels({QStringLiteral("Сайт"), QStringLiteral("Оцінка"), QStringLiteral("Заблоковано"),
                                       QStringLiteral("Сторонні вузли"), QStringLiteral("Cookie")});
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionMode(QAbstractItemView::NoSelection);
    table_->verticalHeader()->hide();
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout->addWidget(table_, 1);

    auto *note = new QLabel(QStringLiteral("Лічильники ведуться лише для звичайних вікон. Приватні та Tor-вікна не записуються."), this);
    note->setWordWrap(true);
    layout->addWidget(note);

    auto *clear = new QPushButton(QStringLiteral("Очистити статистику…"), this);
    layout->addWidget(clear);
    connect(clear, &QPushButton::clicked, this, [this] {
        if (stats_ && QMessageBox::question(this, windowTitle(), QStringLiteral("Очистити всю статистику?")) == QMessageBox::Yes) {
            stats_->clear();
            refresh();
        }
    });
    connect(range_, &QComboBox::currentIndexChanged, this, &PrivacyDashboardDialog::refresh);
    if (stats_) connect(stats_, &privacy::PrivacyStatsStore::changed, this, &PrivacyDashboardDialog::refresh);
    refresh();
}

void PrivacyDashboardDialog::refresh()
{
    if (!stats_) {
        summary_->setText(QStringLiteral("Статистика не ведеться у приватних вікнах, Tor і при очищенні даних на виході."));
        current_->clear();
        table_->setRowCount(0);
        return;
    }
    const bool month = range_->currentIndex() == 1;
    struct Snapshot {
        Counts totals;
        QList<std::pair<QString, Counts>> series;
        QList<privacy::SiteSummary> top;
        std::optional<privacy::SiteSummary> site;
    };
    const QString host = currentUrl_.host(QUrl::EncodeUnicode);
    const QString site = (currentUrl_.scheme() == QLatin1String("http") || currentUrl_.scheme() == QLatin1String("https"))
        ? privacy::siteOf(host) : QString();
    const Snapshot snap = stats_->read([&](const privacy::PrivacyStats &s, const QString &today) {
        const QString prefix = month ? today.left(7) : today;
        Snapshot r;
        r.totals = s.totalsFor(prefix);
        r.series = s.lastDays(today, 14);
        r.top = s.topSites(prefix, 15);
        if (!site.isEmpty()) r.site = s.siteSummary(site, QDate::fromString(today, Qt::ISODate).addDays(-30).toString(Qt::ISODate));
        return r;
    });

    summary_->setText(QStringLiteral(
        "<p style='font-size:22px'><b>%1</b> запитів заблоковано</p>"
        "<p>Реклама: %2 · Трекери: %3 · За списком: %4<br>"
        "Сторонні cookie (вузлів): %5 · Спроби fingerprinting: %6<br>"
        "Сторінок: %7, без HTTPS: %8</p>")
        .arg(snap.totals.blocked()).arg(snap.totals.ads).arg(snap.totals.trackers).arg(snap.totals.policy)
        .arg(snap.totals.cookies).arg(snap.totals.fingerprint).arg(snap.totals.pages).arg(snap.totals.insecurePages));
    static_cast<BarChart *>(chart_)->setSeries(snap.series);

    if (site.isEmpty()) {
        current_->setText(QStringLiteral("Поточна вкладка не є вебсторінкою."));
    } else {
        int sensitive = 0;
        if (permissions_) {
            for (const char *key : {"camera", "microphone", "camera+microphone", "geolocation"}) {
                if (permissions_->decision(currentUrl_, QString::fromLatin1(key)) == PermissionDecision::Allow) ++sensitive;
            }
        }
        privacy::SiteSummary summary = snap.site.value_or(privacy::SiteSummary{site, {}, {}});
        if (!snap.site) summary.counts.insecurePages = currentUrl_.scheme() == QLatin1String("https") ? 0 : 1;
        const auto score = scoreOf(summary, sensitive);
        QString html = QStringLiteral("<b>Поточний сайт: %1</b> — оцінка <span style='color:%2'><b>%3 (%4/100)</b></span> за 30 днів")
                           .arg(site.toHtmlEscaped(), gradeColor(score.grade).name(), privacy::gradeLetter(score.grade))
                           .arg(score.value);
        for (const QString &reason : score.reasons) html += QStringLiteral("<br>• ") + reason.toHtmlEscaped();
        current_->setText(html);
    }

    table_->setRowCount(static_cast<int>(snap.top.size()));
    for (int row = 0; row < snap.top.size(); ++row) {
        const privacy::SiteSummary &entry = snap.top[row];
        const auto score = scoreOf(entry);
        auto *grade = new QTableWidgetItem(QStringLiteral("%1  %2").arg(privacy::gradeLetter(score.grade)).arg(score.value));
        grade->setForeground(gradeColor(score.grade));
        grade->setToolTip(score.reasons.join(QLatin1Char('\n')));
        table_->setItem(row, 0, new QTableWidgetItem(entry.site));
        table_->setItem(row, 1, grade);
        table_->setItem(row, 2, new QTableWidgetItem(QString::number(entry.counts.blocked())));
        table_->setItem(row, 3, new QTableWidgetItem(QString::number(entry.thirdParties.size())));
        table_->setItem(row, 4, new QTableWidgetItem(QString::number(entry.counts.cookies)));
    }
}

} // namespace dmu
