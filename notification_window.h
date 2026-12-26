#ifndef NOTIFICATION_WINDOW_H
#define NOTIFICATION_WINDOW_H

#include "Logger.hpp"

#include <QLabel>
#include <QPropertyAnimation>
#include <QTimer>

class NotificationWindow final : public QLabel
{
public:
    explicit NotificationWindow(QWidget *parent = nullptr);

    // timeoutMilliseconds <= 0 表示常驻显示，直到调用 hideMessage() 才关闭。
    void showMessage(const QString &message, int timeoutMilliseconds);

    // 立即关闭常驻通知。
    void hideMessage();

private:
    CSFastNet::Utils::Logger *m_logger;
    QTimer m_hideTimer;
    QTimer m_fadeTimer;
    QPropertyAnimation m_fadeAnimation;
};

#endif
