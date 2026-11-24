#include "reading_center.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>

namespace dmu {

ReadingCenter::ReadingCenter(QWidget *parent) : QFrame(parent)
{
    setFrameShape(QFrame::StyledPanel);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 4, 8, 4);
    layout->setSpacing(6);
    const auto button = [this, layout](const QString &text, const QString &tip) {
        auto *b = new QToolButton(this);
        b->setText(text);
        b->setToolTip(tip);
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        layout->addWidget(b);
        return b;
    };
    layout->addWidget(new QLabel(QStringLiteral("📖 Центр читання"), this));
    read_ = button(QStringLiteral("Читати"), QStringLiteral("Режим читання без зайвого"));
    listen_ = button(QStringLiteral("Слухати"), QStringLiteral("Озвучити сторінку"));
    summary_ = button(QStringLiteral("Підсумок AI"), QStringLiteral("Коротко переказати й відповісти на питання"));
    offline_ = button(QStringLiteral("Зберегти офлайн"), QStringLiteral("Читати без інтернету"));
    info_ = new QLabel(this);
    info_->setTextInteractionFlags(Qt::NoTextInteraction);
    layout->addWidget(info_, 1);
    auto *close = new QToolButton(this);
    close->setText(QStringLiteral("✕"));
    close->setAutoRaise(true);
    close->setToolTip(QStringLiteral("Сховати панель"));
    layout->addWidget(close);
    connect(read_, &QToolButton::clicked, this, &ReadingCenter::readRequested);
    connect(listen_, &QToolButton::clicked, this, &ReadingCenter::listenRequested);
    connect(summary_, &QToolButton::clicked, this, &ReadingCenter::summaryRequested);
    connect(offline_, &QToolButton::clicked, this, &ReadingCenter::offlineRequested);
    connect(close, &QToolButton::clicked, this, &ReadingCenter::closeRequested);
    hide();
}

void ReadingCenter::setInfo(const QString &text) { info_->setText(text); }

void ReadingCenter::setReaderActive(bool active)
{
    read_->setText(active ? QStringLiteral("Вийти з читання") : QStringLiteral("Читати"));
}

void ReadingCenter::setOfflineSaved(bool saved)
{
    offline_->setText(saved ? QStringLiteral("✓ Збережено офлайн") : QStringLiteral("Зберегти офлайн"));
}

void ReadingCenter::setListenAvailable(bool available)
{
    listen_->setEnabled(available);
    if (!available) listen_->setToolTip(QStringLiteral("У цій збірці немає синтезатора мовлення"));
}

void ReadingCenter::setAiAvailable(bool available)
{
    summary_->setEnabled(available);
    if (!available) summary_->setToolTip(QStringLiteral("AI вимкнено в Tor-вікнах"));
}

} // namespace dmu
