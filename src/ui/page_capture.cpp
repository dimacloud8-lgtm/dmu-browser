#include "page_capture.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QTimer>
#include <QWebEnginePage>
#include <QWebEngineScript>
#include <QWebEngineView>

namespace dmu {

namespace {
constexpr auto MeasureScript = R"JS(JSON.stringify({
  height: Math.max(document.documentElement.scrollHeight, document.body ? document.body.scrollHeight : 0),
  viewport: window.innerHeight,
  y: Math.round(window.scrollY)
}))JS";

// Hides fixed/sticky elements; they are put back by RestoreScript.
constexpr auto HideFixedScript = R"JS((function () {
  var hidden = [];
  var all = document.querySelectorAll('body *');
  for (var i = 0; i < all.length; i++) {
    var position = getComputedStyle(all[i]).position;
    if (position === 'fixed' || position === 'sticky') {
      hidden.push([all[i], all[i].style.visibility]);
      all[i].style.visibility = 'hidden';
    }
  }
  window.__dmuCaptureHidden = hidden;
  return hidden.length;
})())JS";

constexpr auto RestoreFixedScript = R"JS((function () {
  var hidden = window.__dmuCaptureHidden || [];
  for (var i = 0; i < hidden.length; i++) hidden[i][0].style.visibility = hidden[i][1];
  window.__dmuCaptureHidden = null;
  return hidden.length;
})())JS";

QString scrollScript(int y)
{
    // behavior:'instant' defeats CSS smooth scrolling.
    return QStringLiteral("(function(){window.scrollTo({top:%1,left:0,behavior:'instant'});return Math.round(window.scrollY)})()").arg(y);
}
} // namespace

FullPageCapture::FullPageCapture(QWebEngineView *view, QObject *parent)
    : QObject(parent), view_(view)
{
}

void FullPageCapture::start()
{
    if (!view_) {
        emit failed(QStringLiteral("Сторінку закрито"));
        return;
    }
    view_->page()->runJavaScript(QString::fromLatin1(MeasureScript), QWebEngineScript::ApplicationWorld,
        [this](const QVariant &value) {
            if (!view_) return;
            const QJsonObject object = QJsonDocument::fromJson(value.toString().toUtf8()).object();
            const int height = object.value("height").toInt();
            viewportHeight_ = object.value("viewport").toInt();
            originalY_ = object.value("y").toInt();
            if (height <= 0 || viewportHeight_ <= 0) {
                emit failed(QStringLiteral("Не вдалося виміряти сторінку"));
                return;
            }
            truncated_ = height > MaximumCssHeight;
            totalHeight_ = qMin(height, MaximumCssHeight);

            const QPixmap probe = view_->grab();
            ratio_ = probe.devicePixelRatio();
            // The grab covers the whole widget, which can differ from innerHeight (e.g. a find bar).
            viewportHeight_ = qMin(viewportHeight_, static_cast<int>(probe.height() / ratio_));
            result_ = QPixmap(QSize(qRound(view_->width() * ratio_), qRound(totalHeight_ * ratio_)));
            result_.setDevicePixelRatio(1.0);
            result_.fill(Qt::white);
            nextY_ = 0;
            firstTile_ = true;
            captureNext();
        });
}

void FullPageCapture::captureNext()
{
    if (!view_) {
        emit failed(QStringLiteral("Сторінку закрито"));
        return;
    }
    if (nextY_ >= totalHeight_) {
        restoreAndFinish();
        return;
    }
    view_->page()->runJavaScript(scrollScript(nextY_), QWebEngineScript::ApplicationWorld,
        [this](const QVariant &value) {
            if (!view_) return;
            const int actualY = value.toInt();
            QTimer::singleShot(SettleMilliseconds, this, [this, actualY] {
                if (!view_) return;
                const QPixmap tile = view_->grab();
                QPainter painter(&result_);
                painter.drawPixmap(0, qRound(actualY * ratio_), tile);
                painter.end();

                nextY_ = qMax(nextY_, actualY) + viewportHeight_;
                if (firstTile_) {
                    firstTile_ = false;
                    // From the second tile on, fixed headers/banners would repeat.
                    view_->page()->runJavaScript(QString::fromLatin1(HideFixedScript),
                        QWebEngineScript::ApplicationWorld, [this](const QVariant &) { captureNext(); });
                } else {
                    captureNext();
                }
            });
        });
}

void FullPageCapture::restoreAndFinish()
{
    const auto done = [this] {
        const QPixmap image = result_.copy(0, 0, result_.width(), qMin(result_.height(), qRound(totalHeight_ * ratio_)));
        result_ = QPixmap();
        emit finished(image, truncated_);
    };
    if (!view_) {
        done();
        return;
    }
    view_->page()->runJavaScript(QString::fromLatin1(RestoreFixedScript), QWebEngineScript::ApplicationWorld,
        [this, done](const QVariant &) {
            if (view_) {
                view_->page()->runJavaScript(scrollScript(originalY_), QWebEngineScript::ApplicationWorld,
                                             [done](const QVariant &) { done(); });
            } else {
                done();
            }
        });
}

} // namespace dmu
