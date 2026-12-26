#include "notification_window.h"

#include <QFontMetrics>
#include <QWidget>

NotificationWindow::NotificationWindow(QWidget *parent)
    : QLabel(parent)
    , m_logger(&CSFastNet::Utils::Logger::Instance())
    , m_hideTimer(this)
    , m_fadeTimer(this)
    , m_fadeAnimation(this, "windowOpacity", this)
{
    setStyleSheet(
        "QLabel {"
        "background-color: white; border: 1px solid black; padding: 5px;"
        "font-weight: bold;"
        "font-size: 14px;"
        "}");
    setAlignment(Qt::AlignCenter);
    setWordWrap(true);
    setWindowFlags(Qt::FramelessWindowHint | Qt::ToolTip);
    setAttribute(Qt::WA_ShowWithoutActivating);

    m_hideTimer.setSingleShot(true);
    m_fadeTimer.setSingleShot(true);
    connect(&m_hideTimer, &QTimer::timeout, this, &QWidget::hide);
    connect(&m_fadeTimer, &QTimer::timeout, this, [this]() {
        m_fadeAnimation.stop();
        m_fadeAnimation.setDuration(500);
        m_fadeAnimation.setStartValue(windowOpacity());
        m_fadeAnimation.setEndValue(0.0);
        m_fadeAnimation.start();
    });
}

void NotificationWindow::showMessage(const QString &message,
                                     int timeoutMilliseconds)
{
    m_logger->Info("Notification: " + message.toUtf8().toStdString());
    m_hideTimer.stop();
    m_fadeTimer.stop();
    m_fadeAnimation.stop();
    setWindowOpacity(1.0);
    setText(message);

    const QWidget *owner = parentWidget();
    const int ownerWidth = owner ? owner->width() : 800;
    const int ownerHeight = owner ? owner->height() : 600;
    const QFontMetrics fontMetrics(font());
    const QRect textRect = fontMetrics.boundingRect(
        0, 0, qRound(ownerWidth * 0.6), 0, Qt::TextWordWrap, message);

    int width = textRect.width() + 40;
    int height = textRect.height() + 30;
    const int maxWidth = qRound(ownerWidth * 0.7);
    const int maxHeight = qRound(ownerHeight * 0.3);
    width = qMax(200, qMin(width, maxWidth));
    height = qMax(60, qMin(height, maxHeight));

    const int x = (ownerWidth - width) / 2;
    const int y = qRound(ownerHeight * 0.3) - height / 2;
    setGeometry(x, y, width, height);
    show();
    raise();

    // 常驻模式（timeout <= 0）：不自动隐藏，由 hideMessage() 关闭
    if (timeoutMilliseconds <= 0)
        return;

    const int safeTimeout = qMax(0, timeoutMilliseconds);
    if (safeTimeout > 500)
        m_fadeTimer.start(safeTimeout - 500);
    m_hideTimer.start(safeTimeout);
}

void NotificationWindow::hideMessage()
{
    m_hideTimer.stop();
    m_fadeTimer.stop();
    m_fadeAnimation.stop();
    setWindowOpacity(1.0);
    hide();
}
