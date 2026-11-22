#ifndef TESSDATA_UTILS_H
#define TESSDATA_UTILS_H

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

namespace TessdataUtils {
inline QStringList searchPaths()
{
    QStringList candidates;
    candidates << QCoreApplication::applicationDirPath() + "/tessdata"
               << QCoreApplication::applicationDirPath() + "/bin/tessdata"
               << QDir::currentPath() + "/tessdata"
               << QDir::currentPath() + "/bin/tessdata";

    const QStringList roots = {
        QCoreApplication::applicationDirPath(),
        QDir::currentPath()
    };
    for (const QString &root : roots) {
        QDir dir(root);
        while (dir.exists()) {
            if (QFileInfo::exists(dir.filePath("drawing.pro"))) {
                candidates << dir.filePath("tessdata");
                candidates << dir.filePath("bin/tessdata");
                break;
            }
            if (!dir.cdUp()) {
                break;
            }
        }
    }

    const QString configuredPath = qEnvironmentVariable("TESSDATA_PREFIX");
    if (!configuredPath.isEmpty()) {
        candidates.prepend(configuredPath);
        candidates.prepend(QDir(configuredPath).filePath("tessdata"));
    }

#ifdef Q_OS_LINUX
    candidates << "/usr/share/tesseract-ocr/5/tessdata"
               << "/usr/share/tesseract-ocr/4.00/tessdata"
               << "/usr/share/tessdata";
#endif

    candidates.removeDuplicates();
    return candidates;
}

inline bool isUsableModelFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    return !file.read(64).startsWith("version https://git-lfs.github.com/spec/v1");
}

inline QStringList availableLanguageCodes()
{
    QStringList languages;
    for (const QString &candidate : searchPaths()) {
        const QFileInfoList files = QDir(candidate).entryInfoList({"*.traineddata"}, QDir::Files);
        for (const QFileInfo &file : files) {
            if (!isUsableModelFile(file.absoluteFilePath())) {
                continue;
            }
            const QString code = file.baseName();
            if (!languages.contains(code)) {
                languages.append(code);
            }
        }
    }
    languages.sort();
    return languages;
}

inline QString findPath(const QStringList &languageCodes)
{
    const QStringList candidates = searchPaths();
    for (const QString &candidate : candidates) {
        const QDir dataDir(candidate);
        if (languageCodes.isEmpty()) {
            const QFileInfoList files = dataDir.entryInfoList({"*.traineddata"}, QDir::Files);
            for (const QFileInfo &file : files) {
                if (isUsableModelFile(file.absoluteFilePath())) {
                    return dataDir.absolutePath();
                }
            }
            continue;
        }

        bool containsAllLanguages = true;
        for (const QString &languageCode : languageCodes) {
            const QString modelPath = dataDir.filePath(languageCode + ".traineddata");
            if (!QFileInfo::exists(modelPath) || !isUsableModelFile(modelPath)) {
                containsAllLanguages = false;
                break;
            }
        }
        if (containsAllLanguages) {
            return dataDir.absolutePath();
        }
    }
    return QString();
}
}

#endif // TESSDATA_UTILS_H
