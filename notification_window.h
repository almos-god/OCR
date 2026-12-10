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
    void showMessage(const QString &message, int timeoutMilliseconds);

private:
    CSFastNet::Utils::Logger *m_logger;
    QTimer m_hideTimer;
    QTimer m_fadeTimer;
    QPropertyAnimation m_fadeAnimation;
};

#endif
