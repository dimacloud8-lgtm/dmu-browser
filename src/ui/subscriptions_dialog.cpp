#include "subscriptions_dialog.h"

#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace dmu {

using privacy::Subscription;

SubscriptionsDialog::SubscriptionsDialog(const privacy::SubscriptionStore &store, QWidget *parent)
    : QDialog(parent), store_(store)
{
    setWindowTitle(QStringLiteral("Списки фільтрів"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    resize(620, 420);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(QStringLiteral("Увімкнені списки завантажуються автоматично (лише https). "
                                                "Поки список вимкнено, нічого не завантажується."), this));
    list_ = new QListWidget(this);
    layout->addWidget(list_, 1);

    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(QStringLiteral("Оновлювати:"), this));
    interval_ = new QComboBox(this);
    for (const auto &item : {QPair<QString, int>{QStringLiteral("кожні 6 годин"), 6}, {QStringLiteral("кожні 12 годин"), 12},
                             {QStringLiteral("щодня"), 24}, {QStringLiteral("раз на 3 дні"), 72}, {QStringLiteral("щотижня"), 168}}) {
        interval_->addItem(item.first, item.second);
    }
    interval_->setCurrentIndex(std::max(0, interval_->findData(store_.intervalHours())));
    row->addWidget(interval_);
    row->addStretch(1);
    auto *add = new QPushButton(QStringLiteral("Додати свій список…"), this);
    auto *remove = new QPushButton(QStringLiteral("Видалити"), this);
    auto *now = new QPushButton(QStringLiteral("Оновити зараз"), this);
    row->addWidget(add);
    row->addWidget(remove);
    row->addWidget(now);
    layout->addLayout(row);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(interval_, &QComboBox::currentIndexChanged, this, [this] { store_.setIntervalHours(interval_->currentData().toInt()); });
    connect(add, &QPushButton::clicked, this, &SubscriptionsDialog::addCustom);
    connect(remove, &QPushButton::clicked, this, [this] {
        if (auto *item = list_->currentItem()) store_.remove(item->data(Qt::UserRole).toString());
        rebuild();
    });
    connect(now, &QPushButton::clicked, this, [this] {
        updateNow_ = true;
        accept();
    });
    connect(list_, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        store_.setEnabled(item->data(Qt::UserRole).toString(), item->checkState() == Qt::Checked);
    });
    rebuild();
}

void SubscriptionsDialog::rebuild()
{
    const QSignalBlocker block(list_);
    list_->clear();
    for (const Subscription &s : store_.items()) {
        const QString kind = s.kind == Subscription::Kind::Ads ? QStringLiteral("реклама") : QStringLiteral("шкідливі сайти");
        QString status;
        if (s.lastUpdateMs > 0) status = QStringLiteral(" — оновлено %1").arg(QDateTime::fromMSecsSinceEpoch(s.lastUpdateMs).toString(QStringLiteral("dd.MM.yyyy HH:mm")));
        if (!s.lastStatus.isEmpty() && s.lastStatus != QLatin1String("ok") && !s.lastStatus.startsWith(QLatin1String("ok:"))) status += QStringLiteral(" (%1)").arg(s.lastStatus);
        auto *item = new QListWidgetItem(QStringLiteral("%1 [%2]%3").arg(s.name, kind, status), list_);
        item->setData(Qt::UserRole, s.id);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(s.enabled ? Qt::Checked : Qt::Unchecked);
        item->setToolTip(s.url.toString());
    }
}

void SubscriptionsDialog::addCustom()
{
    bool ok = false;
    const QString text = QInputDialog::getText(this, windowTitle(), QStringLiteral("Адреса списку (https):"), QLineEdit::Normal, {}, &ok);
    if (!ok || text.trimmed().isEmpty()) return;
    const QUrl url(text.trimmed(), QUrl::StrictMode);
    const auto kind = QMessageBox::question(this, windowTitle(),
        QStringLiteral("Це список шкідливих і фішингових сайтів?\n«Так» — шкідливі сайти, «Ні» — реклама та трекери."),
        QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes ? Subscription::Kind::Malicious : Subscription::Kind::Ads;
    if (store_.addCustom(url.host(), url, kind).isEmpty()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Адресу не додано: потрібен публічний https, без пароля й нестандартного порту; дублікати та більш як 30 списків не допускаються."));
        return;
    }
    rebuild();
}

} // namespace dmu
