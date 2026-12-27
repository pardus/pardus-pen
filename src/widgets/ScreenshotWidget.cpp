#include <QApplication>
#include <QScreen>
#include <QPainter>
#include <QDebug>
#include <QRect>

#include <widgets/ScreenshotWidget.h>
#include <constants.h>
#include <widgets/DrawingWidget.h>
#include <QTimer>



ScreenshotWidget::ScreenshotWidget(QWidget *parent)
    : QWidget(parent) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setCursor(Qt::CrossCursor);
    hide();
}

void ScreenshotWidget::mousePressEvent(QMouseEvent *event) {
    startPos = event->pos();
    endPos = event->pos();
    update();
}

void ScreenshotWidget::mouseMoveEvent(QMouseEvent *event) {
    endPos = event->pos();
    update();
}

void ScreenshotWidget::mouseReleaseEvent(QMouseEvent *event) {

    endPos = event->pos();
    QPoint pos1 = startPos;
    QPoint pos2 = endPos;
    hide();
    // reset surface
    startPos = QPoint(-1, -1);
    endPos = QPoint(-1, -1);
    repaint();
    QTimer::singleShot(300, this, [this, pos1, pos2]() {
        cropScreenshot(pos1, pos2);
    });
}

void ScreenshotWidget::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setPen(Qt::NoPen);

    // background
    QColor color = drawing->pen.color();
    color.setAlpha(69);
    painter.setBrush(QBrush(color));
    painter.setCompositionMode(QPainter::CompositionMode_Source);


    painter.drawRect(QRect(0,0,geometry().width(), geometry().height()));
    // selection
    QRect rect(startPos, endPos);
    painter.setBrush(QBrush(QColor(0,0,0,0)));
    painter.drawRect(rect.normalized());
}

void ScreenshotWidget::cropScreenshot(QPoint startPos, QPoint endPos) {
    QRect cropRect = QRect(startPos, endPos).normalized();
    if (cropRect.width() <= 0 || cropRect.height() <= 0) {
        return;
    }

    const QPoint globalTopLeft = geometry().topLeft() + cropRect.topLeft();
    const QPoint globalCenter = geometry().topLeft() + cropRect.center();
    QScreen *screen = QGuiApplication::screenAt(globalCenter);
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    if (!screen) {
        return;
    }

    const QRect globalRect = QRect(globalTopLeft, cropRect.size());
    const QRect screenGeom = screen->geometry();
    const QRect localRect = globalRect.translated(-screenGeom.topLeft()).intersected(
        QRect(QPoint(0, 0), screenGeom.size())
    );
    if (localRect.isEmpty()) {
        return;
    }

    QPixmap originalPixmap = screen->grabWindow(0);
    if (originalPixmap.isNull()) {
        return;
    }
    const qreal dpr = originalPixmap.devicePixelRatio();
    const QRect pixelRect(
        qRound(localRect.x() * dpr),
        qRound(localRect.y() * dpr),
        qRound(localRect.width() * dpr),
        qRound(localRect.height() * dpr)
    );
    const QRect boundedRect = pixelRect.intersected(originalPixmap.rect());
    if (boundedRect.isEmpty()) {
        return;
    }
    QPixmap croppedPixmap = originalPixmap.copy(boundedRect);
    croppedPixmap.setDevicePixelRatio(dpr);
    crop_signal(croppedPixmap);
}

