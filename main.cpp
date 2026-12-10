#include "mainwindow.h"

#include <QApplication>
#include <QTextStream>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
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

    return a.exec();
}
