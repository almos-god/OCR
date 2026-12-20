#include "mainwindow.h"
#include "Logger.hpp"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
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

    if (arguments.size() > 1
        && (arguments.at(1) == "--page-translation-diagnostic"
            || arguments.at(1) == "--paste-back")) {
        QTextStream standardOutput(stdout);
        QTextStream standardError(stderr);
        if (arguments.size() < 4 || arguments.size() > 6) {
            standardError << "Usage: drawing --paste-back "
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

    // 翻译接口：OCR 识别并输出译文文本（不回贴图片）
    if (arguments.size() > 1 && arguments.at(1) == "--translate") {
        QTextStream standardOutput(stdout);
        QTextStream standardError(stderr);
        if (arguments.size() < 3 || arguments.size() > 5) {
            standardError << "Usage: drawing --translate <image> "
                             "[ocr-language] [target-language]\n";
            return 2;
        }
        const QImage image(arguments.at(2));
        if (image.isNull()) {
            standardError << "Could not load image: " << arguments.at(2) << '\n';
            return 2;
        }
        const QStringList languages = arguments.size() > 3
            ? QStringList{arguments.at(3)}
            : QStringList{"jpn_vert"};
        const QString targetLanguage =
            arguments.size() > 4 ? arguments.at(4) : QStringLiteral("zho_Hans");
        MainWindow window;
        const QString report =
            window.runTranslationDiagnostics(image, languages, targetLanguage);
        standardOutput << report << Qt::endl;
        return report.startsWith("ERROR:") ? 1 : 0;
    }

    // 批量图片语言转换接口：批量 OCR、翻译并回贴到输出文件夹
    if (arguments.size() > 1 && arguments.at(1) == "--batch-translate") {
        QTextStream standardOutput(stdout);
        QTextStream standardError(stderr);
        if (arguments.size() < 4 || arguments.size() > 6) {
            standardError << "Usage: drawing --batch-translate "
                             "<source-folder> <output-folder> "
                             "[ocr-language] [target-language]\n";
            return 2;
        }
        const QString sourceFolder = arguments.at(2);
        const QString outputFolder = arguments.at(3);
        const QStringList languages = arguments.size() > 4
            ? QStringList{arguments.at(4)}
            : QStringList{"jpn_vert"};
        const QString targetLanguage =
            arguments.size() > 5 ? arguments.at(5) : QStringLiteral("zho_Hans");
        QDir sourceDir(sourceFolder);
        if (!sourceDir.exists()) {
            standardError << "Source folder does not exist: " << sourceFolder << '\n';
            return 2;
        }
        if (!QDir().mkpath(outputFolder)) {
            standardError << "Could not create output folder: " << outputFolder << '\n';
            return 2;
        }
        const QFileInfoList entries = sourceDir.entryInfoList(
            QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
        QFileInfoList imageFiles;
        for (const QFileInfo &entry : entries) {
            QImageReader reader(entry.filePath());
            if (reader.canRead())
                imageFiles.append(entry);
        }
        if (imageFiles.isEmpty()) {
            standardError << "No readable images in folder: " << sourceFolder << '\n';
            return 2;
        }
        MainWindow window;
        int successCount = 0;
        int failedCount = 0;
        for (const QFileInfo &entry : imageFiles) {
            QImageReader reader(entry.filePath());
            const QImage image = reader.read();
            if (image.isNull()) {
                ++failedCount;
                standardError << entry.fileName() << ": could not read image\n";
                continue;
            }
            const QString outputPath =
                QDir(outputFolder).filePath(entry.fileName());
            const QString report = window.translateImageToFile(
                image, languages, targetLanguage, outputPath);
            if (report.startsWith("ERROR:")) {
                ++failedCount;
                standardError << entry.fileName() << ": " << report << '\n';
            } else {
                ++successCount;
                standardOutput << entry.fileName() << " -> " << outputPath << '\n';
            }
        }
        standardOutput << QStringLiteral("completed: %1, failed: %2")
                              .arg(successCount).arg(failedCount)
                       << Qt::endl;
        return failedCount == 0 ? 0 : 1;
    }

    // 图片锐化接口
    if (arguments.size() > 1 && arguments.at(1) == "--sharpen") {
        QTextStream standardOutput(stdout);
        QTextStream standardError(stderr);
        if (arguments.size() != 4) {
            standardError << "Usage: drawing --sharpen <input-image> <output-image>\n";
            return 2;
        }
        const QImage image(arguments.at(2));
        if (image.isNull()) {
            standardError << "Could not load image: " << arguments.at(2) << '\n';
            return 2;
        }
        const QImage sharpened = QCustomImage::sharpenImage(image);
        if (sharpened.isNull() || !sharpened.save(arguments.at(3))) {
            standardError << "Could not save image: " << arguments.at(3) << '\n';
            return 1;
        }
        standardOutput << "saved: " << arguments.at(3) << Qt::endl;
        return 0;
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
