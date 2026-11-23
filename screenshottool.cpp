#include "screenshottool.h"
#include <QGuiApplication>
#include <QScreen>

ScreenshotTool::ScreenshotTool(QWidget *parent) : QWidget(parent), isSelecting(false) {
    // 设置窗口为无边框并始终置顶
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);

    // 由 paintEvent 完整绘制原始屏幕截图，Qt 不再额外填充背景，避免白色滤镜干扰
    setAttribute(Qt::WA_OpaquePaintEvent);
}

void ScreenshotTool::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        isSelecting = true;
        selectionRect.setTopLeft(event->pos());
        selectionRect.setBottomRight(event->pos());
        update();
    }
}

void ScreenshotTool::mouseMoveEvent(QMouseEvent *event) {
    if (isSelecting) {
        selectionRect.setBottomRight(event->pos());
        update(); // 触发重绘
    }
}

void ScreenshotTool::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && isSelecting) {
        isSelecting = false;
        takeScreenshot();
        close();
    }
}

void ScreenshotTool::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);

    QPainter painter(this);
    // 原样绘制预先抓取的原始屏幕截图，保证所见即所得、无任何滤镜
    painter.drawPixmap(rect(), backgroundPixmap, backgroundPixmap.rect());

    if (isSelecting) {
        // 选区边框仅用于界面提示，不会进入最终截图
        QPen pen(Qt::red, 3);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(selectionRect);
    }
}

void ScreenshotTool::startScreenshot() {
    // 先抓取原始屏幕，再显示选择窗口，避免任何遮罩/弹窗影响截图内容
    QScreen *screen = QGuiApplication::primaryScreen();
    backgroundPixmap = screen->grabWindow(0);

    isSelecting = false;
    selectionRect = QRect();

    show();
    // 设置窗口为全屏
    showFullScreen();
}

void ScreenshotTool::takeScreenshot() {
    // 直接从预先抓取的原始截图裁剪，排除红色边框
    QRect adjustedRect = selectionRect.normalized().adjusted(2, 2, -2, -2);

    // 无效或过小的选区不截图
    if (adjustedRect.width() <= 0 || adjustedRect.height() <= 0) {
        return;
    }

    screenshotImage = backgroundPixmap.copy(adjustedRect).toImage();

    // 发送截图完成信号
    emit screenshotTaken(screenshotImage);
}

QImage ScreenshotTool::getScreenshotImage() const {
    return screenshotImage;
}