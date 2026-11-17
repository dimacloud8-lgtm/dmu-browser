#pragma once

#include <QObject>
#include <QPixmap>
#include <QPointer>

class QWebEngineView;

namespace dmu {

// Whole-page screenshot: scrolls through the page, grabs the view at every
// position and stitches the pieces. Fixed/sticky elements (headers, banners)
// are hidden after the first piece so that they do not repeat.
class FullPageCapture final : public QObject
{
    Q_OBJECT

public:
    explicit FullPageCapture(QWebEngineView *view, QObject *parent = nullptr);

    void start();

    static constexpr int MaximumCssHeight = 16000;  // taller pages are cut here
    static constexpr int SettleMilliseconds = 250;  // time for lazy content to paint

signals:
    void finished(const QPixmap &image, bool truncated);
    void failed(const QString &reason);

private:
    void captureNext();
    void restoreAndFinish();

    QPointer<QWebEngineView> view_;
    QPixmap result_;
    qreal ratio_{1.0};
    int totalHeight_{0};
    int viewportHeight_{0};
    int nextY_{0};
    int originalY_{0};
    bool truncated_{false};
    bool firstTile_{true};
};

} // namespace dmu
