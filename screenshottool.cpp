#include "screenshottool.h"
#include <QGuiApplication>
#include <QScreen>
#include <QTimer>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

ScreenshotTool::ScreenshotTool(QWidget *parent) : QWidget(parent), isSelecting(false) {
    // 设置窗口为无边框并始终置顶
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);

    // 由 paintEvent 完整绘制原始屏幕截图，Qt 不再额外填充背景，避免白色滤镜干扰
    setAttribute(Qt::WA_OpaquePaintEvent);
}

void ScreenshotTool::mousePressEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton)
        return;

    if (m_windowShotMode) {
        // 窗口截图模式：先隐藏全屏遮罩，避免 WindowFromPoint 命中遮罩自身
        const QPoint globalPos = event->globalPosition().toPoint();
        hide();
        QTimer::singleShot(80, this, [this, globalPos]() {
            captureWindowAt(globalPos);
        });
        return;
    }

    isSelecting = true;
    selectionRect.setTopLeft(event->pos());
    selectionRect.setBottomRight(event->pos());
    update();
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
    m_windowShotMode = false;
    selectionRect = QRect();

    show();
    // 设置窗口为全屏
    showFullScreen();
}

void ScreenshotTool::startWindowScreenshot() {
    // 先抓取原始屏幕作为点击定位时的背景，再进入窗口截图模式
    QScreen *screen = QGuiApplication::primaryScreen();
    backgroundPixmap = screen->grabWindow(0);

    isSelecting = false;
    m_windowShotMode = true;
    selectionRect = QRect();

    show();
    showFullScreen();
}

void ScreenshotTool::captureWindowAt(const QPoint &globalPos) {
#ifdef Q_OS_WIN
    // 将逻辑坐标换算为物理像素，兼容高 DPI 缩放
    qreal dpr = 1.0;
    if (QScreen *screen = QGuiApplication::screenAt(globalPos))
        dpr = screen->devicePixelRatio();
    POINT point = {qRound(globalPos.x() * dpr), qRound(globalPos.y() * dpr)};

    HWND hwnd = WindowFromPoint(point);
    if (!hwnd) {
        close();
        return;
    }

    // 定位到顶层窗口：点击子控件也能截取整个窗口
    if (HWND root = GetAncestor(hwnd, GA_ROOT))
        hwnd = root;

    // 跳过本工具自身的无边框全屏窗口，避免截到自己
    const HWND selfHwnd = reinterpret_cast<HWND>(winId());
    if (hwnd == selfHwnd) {
        close();
        return;
    }

    // 获取窗口完整矩形（包含被遮挡和屏幕外的部分）
    RECT rect;
    if (!GetWindowRect(hwnd, &rect)) {
        close();
        return;
    }
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    if (width <= 0 || height <= 0) {
        close();
        return;
    }

    // 用 PrintWindow 渲染窗口完整内容：PW_RENDERFULLCONTENT 可捕获被遮挡及屏幕外区域
    HDC hdcWindow = GetWindowDC(hwnd);
    if (!hdcWindow) {
        close();
        return;
    }
    HDC hdcMem = CreateCompatibleDC(hdcWindow);
    HBITMAP bitmap = CreateCompatibleBitmap(hdcWindow, width, height);
    if (!bitmap) {
        DeleteDC(hdcMem);
        ReleaseDC(hwnd, hdcWindow);
        close();
        return;
    }
    const HGDIOBJ oldBitmap = SelectObject(hdcMem, bitmap);
    const BOOL rendered = PrintWindow(hwnd, hdcMem, PW_RENDERFULLCONTENT);
    SelectObject(hdcMem, oldBitmap);

    if (rendered) {
        QImage windowImage = QImage::fromHBITMAP(bitmap);
        if (!windowImage.isNull()) {
            // GDI 渲染的位图通常不带有效 alpha，统一转为不透明格式
            if (windowImage.format() != QImage::Format_RGB32)
                windowImage = windowImage.convertToFormat(QImage::Format_RGB32);
            screenshotImage = windowImage;
            emit screenshotTaken(screenshotImage);
        }
    }

    DeleteObject(bitmap);
    DeleteDC(hdcMem);
    ReleaseDC(hwnd, hdcWindow);
    close();
#else
    Q_UNUSED(globalPos);
    close();
#endif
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