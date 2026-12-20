#include "mainwindow.h"
#include "Logger.hpp"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QMessageLogContext>
#include <QStandardPaths>
#include <QTextStream>
#include <iostream>

namespace {

void applicationMessageHandler(QtMsgType type,
                               const QMessageLogContext &context,
                               const QString &message)
{
    auto &logger = CSFastNet::Utils::Logger::Instance();
    const QString formattedMessage =
        context.file
            ? QStringLiteral("%1:%2: %3")
                  .arg(QString::fromUtf8(context.file))
                  .arg(context.line)
                  .arg(message)
            : message;
    const std::string text = formattedMessage.toUtf8().toStdString();
    switch (type) {
    case QtDebugMsg:
        logger.Debug(text);
        break;
    case QtInfoMsg:
        logger.Info(text);
        break;
    case QtWarningMsg:
        logger.Warning(text);
        break;
    case QtCriticalMsg:
    case QtFatalMsg:
        logger.Error(text);
        break;
    }
}

class QtMessageHandlerGuard
{
public:
    void install()
    {
        m_previousHandler = qInstallMessageHandler(applicationMessageHandler);
        m_installed = true;
    }

    ~QtMessageHandlerGuard()
    {
        if (m_installed)
            qInstallMessageHandler(m_previousHandler);
    }

private:
    QtMessageHandler m_previousHandler = nullptr;
    bool m_installed = false;
};

}

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    a.setOrganizationName("OCR");
    a.setApplicationName("图像文字转换器");
    a.setApplicationDisplayName(QStringLiteral("图像文字转换器"));

    QtMessageHandlerGuard messageHandlerGuard;
    const QString localLogPath =
        QDir(QCoreApplication::applicationDirPath()).filePath("application.log");
    QString activeLogPath = localLogPath;
    std::string logError;
    auto &logger = CSFastNet::Utils::Logger::Instance();
    if (!logger.Initialize(localLogPath.toUtf8().toStdString(), false,
                           &logError)) {
        activeLogPath.clear();
        const QString logDirectory =
            QStandardPaths::writableLocation(
                QStandardPaths::AppLocalDataLocation);
        if (logDirectory.isEmpty() || !QDir().mkpath(logDirectory)) {
            std::cerr << logError << std::endl;
        } else {
            activeLogPath = QDir(logDirectory).filePath("application.log");
            if (!logger.Initialize(activeLogPath.toUtf8().toStdString(),
                                   false, &logError)) {
                std::cerr << logError << std::endl;
                activeLogPath.clear();
            }
        }
    }
    if (!activeLogPath.isEmpty()) {
        messageHandlerGuard.install();
        logger.Info("Application log: "
                    + activeLogPath.toUtf8().toStdString());
    }

    const QStringList arguments = a.arguments();
    if (arguments.size() > 1 && arguments.at(1) == "--ocr-diagnostic") {
        QTextStream standardOutput(stdout);
        QTextStream standardError(stderr);
        if (arguments.size() < 3) {
            standardError << "Usage: drawing --ocr-diagnostic <image> [language ...]\n";
            return 2;
        }

        const QImage image(arguments.at(2));
        if (image.isNull()) {
            standardError << "Could not load image: " << arguments.at(2) << '\n';
            return 2;
        }

        QStringList languages = arguments.mid(3);
        if (languages.isEmpty())
            languages.append("jpn_vert");

        MainWindow window;
        standardOutput << window.runOcrPreprocessingDiagnostics(image, languages)
                       << Qt::endl;
        return 0;
    }

    if (arguments.size() > 1 && arguments.at(1) == "--page-translation-diagnostic") {
        QTextStream standardOutput(stdout);
        QTextStream standardError(stderr);
        if (arguments.size() < 4 || arguments.size() > 6) {
            standardError << "Usage: drawing --page-translation-diagnostic "
                             "<input-image> <output-image> [ocr-language] [target-language]\n";
            return 2;
        }

        const QImage image(arguments.at(2));
        if (image.isNull()) {
            standardError << "Could not load image: " << arguments.at(2) << '\n';
            return 2;
        }

        const QStringList languages = arguments.size() > 4
            ? QStringList{arguments.at(4)}
            : QStringList{"jpn_vert"};
        const QString targetLanguage =
            arguments.size() > 5 ? arguments.at(5) : QStringLiteral("zho_Hans");
        MainWindow window;
        const QString report = window.runPageTranslationDiagnostics(
            image, languages, targetLanguage, arguments.at(3));
        standardOutput << report << Qt::endl;
        return report.startsWith("ERROR:") ? 1 : 0;
    }

    MainWindow w;
    w.show();

    // 支持系统「打开方式」传入图片路径：drawing <图片路径>
    for (int i = 1; i < arguments.size(); ++i) {
        const QString &argument = arguments.at(i);
        if (!argument.startsWith('-') && QFileInfo::exists(argument)) {
            w.openImageFile(argument);
            break;
        }
    }

    return a.exec();
}
