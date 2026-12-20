#include "mainwindow.h"
#include "./ui_mainwindow.h"
#include <QApplication>
#include <QImage>
#include <QScrollArea>
#include <QGraphicsPixmapItem>
#include <QPalette>
#include <QGridLayout>
#include <QDebug>
#include <QMouseEvent>
#include <QPainter>
#include <QGraphicsView>
#include "QCustomImage.h"
#include "ai_image_chat_dialog.h"
#include "batch_image_translate_widget.h"
#include <QMouseEvent>
#include <QSlider>
#include <QScrollBar>
#include <QAction>
#include <QGraphicsScene>
#include <QApplication>
#include <QFileDialog>
#include <QMessageBox>
//#include <QProcess>
#include <QTimer>
#include "tessdata_utils.h"
// Tesseract OCR相关头文件
#include <tesseract/baseapi.h>
#include <tesseract/resultiterator.h>

// #include <leptonica/allheaders.h>  // 代码中未直接使用，暂时注释
#include <QGraphicsBlurEffect>
#include <QImage>
#include <QDebug>
#include <QProcess>
#include <QGraphicsProxyWidget>
#include <QClipboard>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFontComboBox>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QMessageBox>
#include <QtConcurrent/QtConcurrent>
#include <QFuture>
#include <QThread>
#include <QLabel>
#include <QTimer>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QVBoxLayout>
#include <QFontMetrics>
#include <QFontDatabase>
#include <QEventLoop>
#include <QImageReader>
#include <QRegularExpression>
#include <QWheelEvent>
#include <QElapsedTimer>
#include <QAbstractButton>
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>
#include "language_selection_dialog.h"
#include "lama_inpainter.h"
#include "notification_window.h"

#ifdef OCR_HAVE_OPENCV
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#endif

namespace {

QString normalizeJapaneseSpacing(const QString &text)
{
    static const QRegularExpression spacesBetweenJapaneseCharacters(
        R"((?<=[\x{3000}-\x{30FF}\x{3400}-\x{9FFF}\x{F900}-\x{FAFF}])\s+(?=[\x{3000}-\x{30FF}\x{3400}-\x{9FFF}\x{F900}-\x{FAFF}]))");
    QString normalized = text.simplified();
    normalized.remove(spacesBetweenJapaneseCharacters);
    return normalized;
}

QString textForTranslation(const QString &text, const QStringList &languageCodes)
{
    if (languageCodes.contains("jpn") || languageCodes.contains("jpn_vert")) {
        QString normalized = normalizeJapaneseSpacing(text);
        static const QRegularExpression misreadMagicNation(
            R"([慶典膝腐]導国)");
        normalized.replace(misreadMagicNation, "魔導国");
        normalized.replace("魔道国", "魔導国");
        return normalized;
    }
    return text;
}

QString sourceLanguageForOcr(const QStringList &languageCodes)
{
    static const QHash<QString, QString> languageMap = {
        {"eng", "eng_Latn"}, {"chi_sim", "zho_Hans"},
        {"chi_tra", "zho_Hant"}, {"fra", "fra_Latn"},
        {"deu", "deu_Latn"}, {"spa", "spa_Latn"},
        {"ita", "ita_Latn"}, {"jpn", "jpn_Jpan"},
        {"jpn_vert", "jpn_Jpan"}, {"kor", "kor_Hang"},
        {"rus", "rus_Cyrl"}, {"ara", "arb_Arab"},
        {"hin", "hin_Deva"}, {"por", "por_Latn"},
        {"nld", "nld_Latn"}, {"swe", "swe_Latn"},
        {"pol", "pol_Latn"}, {"tur", "tur_Latn"},
        {"vie", "vie_Latn"}
    };

    QString sourceLanguage;
    for (const QString &code : languageCodes) {
        const auto it = languageMap.constFind(code);
        if (it == languageMap.cend())
            return {};
        if (sourceLanguage.isEmpty()) {
            sourceLanguage = it.value();
        } else if (sourceLanguage != it.value()) {
            return {};
        }
    }
    return sourceLanguage;
}

QImage normalizeAndSharpen(const QImage &image)
{
    QImage normalized = image;
    if (normalized.isNull())
        return normalized;
    normalized.setDevicePixelRatio(1.0);

#ifdef OCR_HAVE_OPENCV
    const QImage source = normalized.convertToFormat(QImage::Format_ARGB32);
    if (source.isNull() || source.width() < 3 || source.height() < 3)
        return normalized;

    cv::Mat bgra(source.height(), source.width(), CV_8UC4,
                 const_cast<uchar *>(source.constBits()), source.bytesPerLine());
    cv::Mat gray;
    cv::cvtColor(bgra, gray, cv::COLOR_BGRA2GRAY);
    cv::Mat sample = gray;
    if (qMax(gray.cols, gray.rows) > 640) {
        const double scale = 640.0 / qMax(gray.cols, gray.rows);
        cv::resize(gray, sample,
                   cv::Size(qMax(1, qRound(gray.cols * scale)),
                            qMax(1, qRound(gray.rows * scale))),
                   0.0, 0.0, cv::INTER_AREA);
    }

    cv::Mat laplacian;
    cv::Laplacian(sample, laplacian, CV_64F);
    cv::Scalar mean;
    cv::Scalar deviation;
    cv::meanStdDev(laplacian, mean, deviation);
    if (deviation[0] * deviation[0] >= 100.0)
        return normalized;

    std::vector<cv::Mat> channels;
    cv::split(bgra, channels);
    std::vector<cv::Mat> colorChannels{channels[0], channels[1], channels[2]};
    cv::Mat color;
    cv::merge(colorChannels, color);
    cv::Mat blurred;
    cv::Mat sharpenedColor;
    cv::GaussianBlur(color, blurred, cv::Size(), 1.0);
    cv::addWeighted(color, 1.5, blurred, -0.5, 0.0, sharpenedColor);
    cv::split(sharpenedColor, colorChannels);
    channels[0] = colorChannels[0];
    channels[1] = colorChannels[1];
    channels[2] = colorChannels[2];
    cv::Mat sharpenedBgra;
    cv::merge(channels, sharpenedBgra);
    QImage sharpened(sharpenedBgra.data, source.width(), source.height(),
                     static_cast<qsizetype>(sharpenedBgra.step),
                     QImage::Format_ARGB32);
    QImage result = sharpened.copy();
    result.setDevicePixelRatio(1.0);
    return result;
#else
    QImage sample = normalized.convertToFormat(QImage::Format_Grayscale8);
    if (sample.isNull() || sample.width() < 3 || sample.height() < 3)
        return normalized;
    if (qMax(sample.width(), sample.height()) > 640) {
        sample = sample.scaled(640, 640, Qt::KeepAspectRatio,
                               Qt::SmoothTransformation);
    }
    if (sample.width() < 3 || sample.height() < 3)
        return normalized;

    double sum = 0.0;
    double sumSquared = 0.0;
    int count = 0;
    for (int y = 1; y < sample.height() - 1; ++y) {
        const uchar *above = sample.constScanLine(y - 1);
        const uchar *line = sample.constScanLine(y);
        const uchar *below = sample.constScanLine(y + 1);
        for (int x = 1; x < sample.width() - 1; ++x) {
            const int laplacian = 4 * line[x] - line[x - 1] - line[x + 1]
                                  - above[x] - below[x];
            sum += laplacian;
            sumSquared += laplacian * laplacian;
            ++count;
        }
    }

    const double mean = sum / count;
    const double laplacianVariance = sumSquared / count - mean * mean;
    if (laplacianVariance >= 100.0)
        return normalized;

    const QImage source = normalized.convertToFormat(QImage::Format_ARGB32);
    if (source.isNull())
        return normalized;
    QImage sharpened = source.copy();
    for (int y = 1; y < source.height() - 1; ++y) {
        const QRgb *above = reinterpret_cast<const QRgb *>(source.constScanLine(y - 1));
        const QRgb *line = reinterpret_cast<const QRgb *>(source.constScanLine(y));
        const QRgb *below = reinterpret_cast<const QRgb *>(source.constScanLine(y + 1));
        QRgb *output = reinterpret_cast<QRgb *>(sharpened.scanLine(y));
        for (int x = 1; x < source.width() - 1; ++x) {
            const QRgb center = line[x];
            const auto sharpenChannel = [](int value, int left, int right,
                                           int upper, int lower) {
                return qBound(0, 5 * value - left - right - upper - lower, 255);
            };
            output[x] = qRgba(
                sharpenChannel(qRed(center), qRed(line[x - 1]), qRed(line[x + 1]),
                               qRed(above[x]), qRed(below[x])),
                sharpenChannel(qGreen(center), qGreen(line[x - 1]), qGreen(line[x + 1]),
                               qGreen(above[x]), qGreen(below[x])),
                sharpenChannel(qBlue(center), qBlue(line[x - 1]), qBlue(line[x + 1]),
                               qBlue(above[x]), qBlue(below[x])),
                qAlpha(center));
        }
    }
    return sharpened;
#endif
}

QImage resizeForOcr(const QImage &image)
{
    if (image.isNull())
        return {};
    if (qMax(image.width(), image.height()) > 1800
        || static_cast<qint64>(image.width()) * image.height() > 3000000) {
        QImage result = image;
        result.setDevicePixelRatio(1.0);
        return result;
    }

#ifdef OCR_HAVE_OPENCV
    const QImage source = image.convertToFormat(QImage::Format_ARGB32);
    cv::Mat bgra(source.height(), source.width(), CV_8UC4,
                 const_cast<uchar *>(source.constBits()), source.bytesPerLine());
    cv::Mat enlarged;
    cv::resize(bgra, enlarged, cv::Size(source.width() * 2, source.height() * 2),
               0.0, 0.0, cv::INTER_CUBIC);
    QImage enlargedImage(enlarged.data, enlarged.cols, enlarged.rows,
                         static_cast<qsizetype>(enlarged.step),
                         QImage::Format_ARGB32);
    QImage result = enlargedImage.copy();
    result.setDevicePixelRatio(1.0);
    return result;
#else
    QImage enlarged = image.scaled(image.width() * 2, image.height() * 2,
                                     Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    enlarged.setDevicePixelRatio(1.0);
    return enlarged;
#endif
}

QImage prepareImageForOcr(
    const QImage &image,
    OcrPreprocessingMode mode = OcrPreprocessingMode::Baseline)
{
    switch (mode) {
    case OcrPreprocessingMode::Baseline:
        return resizeForOcr(image);
    case OcrPreprocessingMode::AdaptiveSharpenExperimental:
        return resizeForOcr(normalizeAndSharpen(image));
    case OcrPreprocessingMode::EnlargeThenLightSharpen:
        return QCustomImage::sharpenImage(resizeForOcr(image));
    }
    return {};
}

QVector<QRect> detectTextBlocksWithOpenCv(const QImage &image,
                                         QStringList *diagnostics)
{
    QVector<QRect> regions;
#ifdef OCR_HAVE_OPENCV
    const QImage grayImage = image.convertToFormat(QImage::Format_Grayscale8);
    if (grayImage.isNull())
        return regions;

    cv::Mat gray(grayImage.height(), grayImage.width(), CV_8UC1,
                 const_cast<uchar *>(grayImage.constBits()),
                 grayImage.bytesPerLine());
    cv::Mat binary;
    const int blockSize = qMin(41, qMax(21, (qMin(gray.cols, gray.rows) / 8) | 1));
    cv::adaptiveThreshold(gray, binary, 255, cv::ADAPTIVE_THRESH_GAUSSIAN_C,
                          cv::THRESH_BINARY_INV, blockSize, 12);

    int kernelSize = qBound(9, qRound(qMax(gray.cols, gray.rows) / 96.0), 25);
    if (kernelSize % 2 == 0)
        ++kernelSize;
    const cv::Mat kernel = cv::getStructuringElement(
        cv::MORPH_RECT, cv::Size(kernelSize, kernelSize));
    cv::Mat joined;
    cv::morphologyEx(binary, joined, cv::MORPH_CLOSE, kernel);

    cv::Mat labels;
    cv::Mat statistics;
    cv::Mat centroids;
    const int componentCount = cv::connectedComponentsWithStats(
        joined, labels, statistics, centroids, 8, CV_32S);
    const int minimumArea = qMax(160, kernelSize * kernelSize / 2);
    for (int component = 1; component < componentCount; ++component) {
        const int x = statistics.at<int>(component, cv::CC_STAT_LEFT);
        const int y = statistics.at<int>(component, cv::CC_STAT_TOP);
        const int width = statistics.at<int>(component, cv::CC_STAT_WIDTH);
        const int height = statistics.at<int>(component, cv::CC_STAT_HEIGHT);
        const int area = statistics.at<int>(component, cv::CC_STAT_AREA);
        const qreal aspect = static_cast<qreal>(width) / qMax(1, height);
        if (area < minimumArea || width < 12 || height < 16
            || width > gray.cols * 0.45 || height > gray.rows * 0.45
            || (aspect > 0.8 && aspect < 1.25)) {
            continue;
        }

        const QRect bounds(x, y, width, height);
        regions.append(bounds);
        if (diagnostics) {
            diagnostics->append(QStringLiteral(
                "OpenCV candidate: bounds=%1,%2,%3,%4")
                                    .arg(x).arg(y).arg(width).arg(height));
        }
    }

    bool merged = true;
    while (merged) {
        merged = false;
        for (int first = 0; first < regions.size() && !merged; ++first) {
            const QRect firstBounds = regions[first];
            const bool firstVertical =
                firstBounds.height() >= firstBounds.width() * 1.15;
            for (int second = first + 1; second < regions.size(); ++second) {
                const QRect secondBounds = regions[second];
                const bool secondVertical =
                    secondBounds.height() >= secondBounds.width() * 1.15;
                if (!firstVertical || !secondVertical)
                    continue;

                const int horizontalGap = qMax(
                    0, qMax(firstBounds.left(), secondBounds.left())
                           - qMin(firstBounds.right(), secondBounds.right()) - 1);
                const int verticalGap = qMax(
                    0, qMax(firstBounds.top(), secondBounds.top())
                           - qMin(firstBounds.bottom(), secondBounds.bottom()) - 1);
                const int maximumGap = qMax(18, kernelSize * 2);
                if (horizontalGap > maximumGap || verticalGap > maximumGap)
                    continue;

                regions[first] = firstBounds.united(secondBounds);
                regions.removeAt(second);
                merged = true;
                break;
            }
        }
    }

    std::sort(regions.begin(), regions.end(), [](const QRect &first,
                                                 const QRect &second) {
        if (qAbs(first.top() - second.top()) > qMin(first.height(),
                                                    second.height()) / 2) {
            return first.top() < second.top();
        }
        return first.left() > second.left();
    });
#else
    Q_UNUSED(image);
    Q_UNUSED(diagnostics);
#endif
    return regions;
}

QVector<QRect> detectTextLinesWithOpenCv(const QImage &image,
                                         QStringList *diagnostics)
{
    QVector<QRect> lines;
#ifdef OCR_HAVE_OPENCV
    const QImage grayImage = image.convertToFormat(QImage::Format_Grayscale8);
    if (grayImage.isNull())
        return lines;

    cv::Mat gray(grayImage.height(), grayImage.width(), CV_8UC1,
                 const_cast<uchar *>(grayImage.constBits()),
                 grayImage.bytesPerLine());
    int blockSize = qBound(15, (qMin(gray.cols, gray.rows) / 24) | 1, 41);
    if (blockSize % 2 == 0)
        ++blockSize;

    cv::Mat binary;
    cv::adaptiveThreshold(gray, binary, 255, cv::ADAPTIVE_THRESH_GAUSSIAN_C,
                          cv::THRESH_BINARY_INV, blockSize, 5);
    cv::morphologyEx(
        binary, binary, cv::MORPH_CLOSE,
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size(3, 1)));

    cv::Mat labels;
    cv::Mat statistics;
    cv::Mat centroids;
    const int componentCount = cv::connectedComponentsWithStats(
        binary, labels, statistics, centroids, 8, CV_32S);

    struct Component
    {
        QRect bounds;
    };
    QVector<Component> components;
    const int minimumArea = 4;
    const int maximumComponentWidth = qMax(35, qRound(gray.cols * 0.23));
    const int maximumComponentHeight = qMax(18, qRound(gray.rows * 0.04));
    for (int component = 1; component < componentCount; ++component) {
        const int x = statistics.at<int>(component, cv::CC_STAT_LEFT);
        const int y = statistics.at<int>(component, cv::CC_STAT_TOP);
        const int width = statistics.at<int>(component, cv::CC_STAT_WIDTH);
        const int height = statistics.at<int>(component, cv::CC_STAT_HEIGHT);
        const int area = statistics.at<int>(component, cv::CC_STAT_AREA);
        if (area < minimumArea || width < 2 || height < 3
            || width > maximumComponentWidth
            || height > maximumComponentHeight
            || height > width * 2) {
            continue;
        }
        components.append({QRect(x, y, width, height)});
    }

    std::sort(components.begin(), components.end(),
              [](const Component &first, const Component &second) {
        if (first.bounds.center().y() != second.bounds.center().y())
            return first.bounds.center().y() < second.bounds.center().y();
        return first.bounds.left() < second.bounds.left();
    });

    struct TextLineCandidate
    {
        QRect bounds;
        qreal centerY = 0.0;
        qreal meanHeight = 0.0;
        int componentCount = 0;
    };
    QVector<TextLineCandidate> textLines;
    for (const Component &component : components) {
        int bestLine = -1;
        qreal bestDistance = std::numeric_limits<qreal>::max();
        for (int i = 0; i < textLines.size(); ++i) {
            const TextLineCandidate &line = textLines[i];
            const QRect &word = component.bounds;
            const int horizontalGap = qMax(
                0, qMax(line.bounds.left(), word.left())
                       - qMin(line.bounds.right(), word.right()) - 1);
            const qreal centerDistance =
                qAbs(line.centerY - word.center().y());
            const qreal centerTolerance =
                qMax(4.0, qMin(line.meanHeight,
                               static_cast<qreal>(word.height())) * 0.45);
            if (centerDistance > centerTolerance
                || horizontalGap > qMax(24, word.height() * 2)) {
                continue;
            }

            const qreal distance = centerDistance + horizontalGap;
            if (distance < bestDistance) {
                bestDistance = distance;
                bestLine = i;
            }
        }

        if (bestLine < 0) {
            textLines.append({component.bounds,
                              static_cast<qreal>(component.bounds.center().y()),
                              static_cast<qreal>(component.bounds.height()), 1});
        } else {
            TextLineCandidate &line = textLines[bestLine];
            line.bounds = line.bounds.united(component.bounds);
            line.centerY =
                (line.centerY * line.componentCount
                 + component.bounds.center().y())
                / (line.componentCount + 1);
            line.meanHeight =
                (line.meanHeight * line.componentCount + component.bounds.height())
                / (line.componentCount + 1);
            ++line.componentCount;
        }
    }

    for (const TextLineCandidate &candidate : textLines) {
        const QRect &line = candidate.bounds;
        if (line.width() < 15 || line.height() < 5
            || line.width() > image.width() * 0.4
            || line.height() > image.height() * 0.05
            || line.height() > line.width() * 1.5) {
            continue;
        }
        lines.append(line);
    }

    std::sort(lines.begin(), lines.end(), [](const QRect &first,
                                             const QRect &second) {
        if (first.top() != second.top())
            return first.top() < second.top();
        return first.left() < second.left();
    });
    if (diagnostics) {
        for (const QRect &line : lines) {
            diagnostics->append(QStringLiteral(
                "OpenCV text-line candidate: bounds=%1,%2,%3,%4")
                                    .arg(line.x()).arg(line.y())
                                    .arg(line.width()).arg(line.height()));
        }
    }
#else
    Q_UNUSED(image);
    Q_UNUSED(diagnostics);
#endif
    return lines;
}

QRect findLightTextContainer(const QImage &image, const QRect &textBounds,
                             qreal verticalSearchScale = 1.35)
{
    const QRect clippedTextBounds = textBounds.intersected(image.rect());
    if (clippedTextBounds.isEmpty())
        return {};

    const int maxWidth = qMin(
        image.width(), qMin(1200, qMax(clippedTextBounds.width() + 120,
                                      qRound(clippedTextBounds.width() * 2.2))));
    const int maxHeight = qMin(
        image.height(), qMin(1800, qMax(clippedTextBounds.height() + 60,
                                       qRound(clippedTextBounds.height()
                                              * verticalSearchScale))));
    const QPoint center = clippedTextBounds.center();
    const QRect searchRect(center.x() - maxWidth / 2,
                           center.y() - maxHeight / 2,
                           maxWidth, maxHeight);
    const QRect clippedSearchRect = searchRect.intersected(image.rect());
    if (clippedSearchRect.isEmpty())
        return {};

    const QImage gray = image.copy(clippedSearchRect)
                            .convertToFormat(QImage::Format_Grayscale8);
    const QRect seedSearch = clippedTextBounds.intersected(clippedSearchRect);
    int seedIndex = -1;
    qint64 bestDistance = std::numeric_limits<qint64>::max();
    for (int y = seedSearch.top(); y <= seedSearch.bottom(); ++y) {
        const uchar *line = gray.constScanLine(y - clippedSearchRect.y());
        for (int x = seedSearch.left(); x <= seedSearch.right(); ++x) {
            if (line[x - clippedSearchRect.x()] < 200)
                continue;
            const qint64 dx = x - center.x();
            const qint64 dy = y - center.y();
            const qint64 distance = dx * dx + dy * dy;
            if (distance < bestDistance) {
                bestDistance = distance;
                seedIndex = (y - clippedSearchRect.y()) * gray.width()
                            + x - clippedSearchRect.x();
            }
        }
    }
    if (seedIndex < 0)
        return {};

    const qsizetype pixelCount = static_cast<qsizetype>(gray.width()) * gray.height();
    std::vector<uchar> visited(static_cast<size_t>(pixelCount), 0);
    std::vector<int> pending;
    pending.reserve(static_cast<size_t>(pixelCount / 4));
    pending.push_back(seedIndex);
    visited[static_cast<size_t>(seedIndex)] = 1;

    int minX = gray.width();
    int minY = gray.height();
    int maxX = -1;
    int maxY = -1;
    int componentPixels = 0;
    for (size_t cursor = 0; cursor < pending.size(); ++cursor) {
        const int index = pending[cursor];
        const int x = index % gray.width();
        const int y = index / gray.width();
        minX = qMin(minX, x);
        minY = qMin(minY, y);
        maxX = qMax(maxX, x);
        maxY = qMax(maxY, y);
        ++componentPixels;

        for (int offsetY = -1; offsetY <= 1; ++offsetY) {
            const int nextY = y + offsetY;
            if (nextY < 0 || nextY >= gray.height())
                continue;
            const uchar *line = gray.constScanLine(nextY);
            for (int offsetX = -1; offsetX <= 1; ++offsetX) {
                if (offsetX == 0 && offsetY == 0)
                    continue;
                const int nextX = x + offsetX;
                if (nextX < 0 || nextX >= gray.width())
                    continue;
                const int nextIndex = nextY * gray.width() + nextX;
                if (visited[static_cast<size_t>(nextIndex)]
                    || line[nextX] < 200) {
                    continue;
                }
                visited[static_cast<size_t>(nextIndex)] = 1;
                pending.push_back(nextIndex);
            }
        }
    }

    const QRect componentBounds(clippedSearchRect.x() + minX,
                                clippedSearchRect.y() + minY,
                                maxX - minX + 1, maxY - minY + 1);
    const qint64 textArea = static_cast<qint64>(clippedTextBounds.width())
                            * clippedTextBounds.height();
    if (!componentBounds.intersects(clippedTextBounds)
        || componentPixels < textArea / 5
        || componentPixels > textArea * 6) {
        return {};
    }
    return componentBounds;
}

void addTextInkMask(QImage &mask, const QImage &source, const QRect &textBounds)
{
    const QRect bounds = textBounds.intersected(source.rect());
    if (bounds.isEmpty())
        return;

    const QImage gray = source.copy(bounds).convertToFormat(QImage::Format_Grayscale8);
    std::vector<int> borderValues;
    borderValues.reserve(static_cast<size_t>(2 * (gray.width() + gray.height())));
    for (int x = 0; x < gray.width(); ++x) {
        borderValues.push_back(gray.constScanLine(0)[x]);
        if (gray.height() > 1)
            borderValues.push_back(gray.constScanLine(gray.height() - 1)[x]);
    }
    for (int y = 1; y < gray.height() - 1; ++y) {
        const uchar *line = gray.constScanLine(y);
        borderValues.push_back(line[0]);
        if (gray.width() > 1)
            borderValues.push_back(line[gray.width() - 1]);
    }
    if (borderValues.empty())
        return;

    std::sort(borderValues.begin(), borderValues.end());
    const int background = borderValues[borderValues.size() / 2];
    if (background > 100 && background < 155) {
        qWarning() << "Text mask background contrast is insufficient; using the region fallback";
        QPainter painter(&mask);
        painter.fillRect(bounds.adjusted(-4, -4, 4, 4).intersected(source.rect()),
                         Qt::white);
        return;
    }

    const bool darkInk = background >= 128;
    const int threshold = darkInk ? background - 45 : background + 45;
    std::vector<QPoint> inkPixels;
    const qint64 boundsArea = static_cast<qint64>(bounds.width()) * bounds.height();
    inkPixels.reserve(static_cast<size_t>(boundsArea / 12));
    for (int y = 0; y < gray.height(); ++y) {
        const uchar *line = gray.constScanLine(y);
        for (int x = 0; x < gray.width(); ++x) {
            if ((darkInk && line[x] < threshold)
                || (!darkInk && line[x] > threshold)) {
                inkPixels.emplace_back(x + bounds.x(), y + bounds.y());
            }
        }
    }

    const qreal inkRatio = static_cast<qreal>(inkPixels.size())
                           / boundsArea;
    if (inkRatio < 0.002 || inkRatio > 0.55) {
        qWarning() << "Text mask coverage is outside the safe range; using the region fallback";
        QPainter painter(&mask);
        painter.fillRect(bounds.adjusted(-4, -4, 4, 4).intersected(source.rect()),
                         Qt::white);
        return;
    }

    const int dilationRadius = qBound(
        2, qRound(qMax(source.width(), source.height()) * 2.0 / 512.0), 8);
    for (const QPoint &pixel : inkPixels) {
        const int top = qMax(0, pixel.y() - dilationRadius);
        const int bottom = qMin(mask.height() - 1, pixel.y() + dilationRadius);
        const int left = qMax(0, pixel.x() - dilationRadius);
        const int right = qMin(mask.width() - 1, pixel.x() + dilationRadius);
        for (int y = top; y <= bottom; ++y) {
            uchar *line = mask.scanLine(y);
            for (int x = left; x <= right; ++x)
                line[x] = 255;
        }
    }
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_currentLanguageCodes(QStringList() << "eng") // 默认使用英文
    , m_ocrWatcher(new QFutureWatcher<void>(this))
    , m_preOcrWatcher(new QFutureWatcher<void>(this))
    , m_regionOcrWatcher(new QFutureWatcher<OcrBlockResult>(this))
    , m_imageEditWatcher(new QFutureWatcher<QImage>(this))
    , m_tessApi(nullptr)
{
    // 从文件读取保存的语言设置
    QFile file("language_settings.txt");
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&file);
        QStringList savedCodes;
        while (!in.atEnd()) {
            QString line = in.readLine().trimmed();
            if (!line.isEmpty()) {
                savedCodes.append(line);
            }
        }
        file.close();
        
        if (!savedCodes.isEmpty()) {
            m_currentLanguageCodes = savedCodes;
        }
    }
    ui->setupUi(this);
    m_notificationWindow = new NotificationWindow(this);
    ui->ocr->setCheckable(true);
    connect(m_ocrWatcher, &QFutureWatcher<void>::finished, this, [this]() {
        ui->ocr->setEnabled(true);
    });
    
    // 设置verticalLayoutWidget_2的固定尺寸为宽度160，高度180
    ui->verticalLayoutWidget_2->setFixedSize(160, 180);
    
    // 初始化长宽
    int miderlonger = 1600;
    int miderwider = 720;
    // 设置标题
    setWindowTitle("图像文字转换器");
    setWindowIcon(QIcon(":/new/prefix1/FlatUiPicture.ico"));

    QMainWindow::resize(miderlonger, miderwider);
    // 三块工具栏
    // 创建 QPalette 对象并设置背景色为白色
    QPalette palette = ui->groupBox->palette();
    palette.setColor(QPalette::Window, Qt::white);
    // 将 QPalette 对象应用于 groupBox 和 groupBox_2
    ui->groupBox->setAutoFillBackground(true);
    ui->groupBox->setPalette(palette);

    ui->groupBox->setStyleSheet("QGroupBox { border: none; background-color: white; }");

    ui->groupBox_2->setAutoFillBackground(true);
    ui->groupBox_2->setPalette(palette);
   // ui->groupBox_2->setGeometry(0, 0, 200, 200);

    ui->groupBox_2->setStyleSheet("QGroupBox { border: none; background-color: white; }");

    ui->groupBox_3->setAutoFillBackground(true);
    ui->groupBox_3->setPalette(palette);

    ui->groupBox_3->setStyleSheet("QGroupBox { border: none; background-color: white; }");

    // 设置初始值为 0
    // 为set按钮设置与其他按钮一致的样式
    ui->set->setStyleSheet("QPushButton {background-color:white;}");
    ui->spinBox->setValue(0);
    ui->spinBox_2->setValue(0);
    ui->spinBox_3->setValue(0);
    ui->spinBox_4->setValue(0);
    ui->horizontalSlider->setValue(0);
    ui->horizontalSlider_2->setValue(0);
    ui->horizontalSlider_3->setValue(0);
    // 调色板
    // 设置 graphicsView_2 的边框样式为黑色，线宽为 1
    ui->graphicsView_2->setStyleSheet("border:1px solid black;");
    // 将 graphicsView_2 设为使用状态
    ui->graphicsView_2->setEnabled(true);
    // 将 radioButton 设为选中状态
    ui->radioButton->setChecked(true);
    // 设置 graphicsView_3 的边框样式为黑色，线宽为 1
    ui->graphicsView_3->setStyleSheet("border:1px solid black;");
    // 将 graphicsView_3 设为禁用状态
    ui->graphicsView_3->setEnabled(false);
    // 将 radioButton 设为未选中状态
    ui->radioButton->setChecked(false);

    // 设置动作的图标
    //ui->undo->setIcon(QIcon(":/new/prefix1/back  up.svg"));
    //ui->redo->setIcon(QIcon(":/new/prefix1/advance.svg"));

    //前景色，背景色状态初始化
    background_color=true;
    foreground_color=true;
    ui->pushButton_14->setText(foreground_color? "启用" : "禁用");
    ui->pushButton_15->setText(background_color? "启用" : "禁用");

    QColor color(0, 0, 0);
    // 设置工作台背景色
    ui->graphicsView_2->setStyleSheet(QString("background-color:%1").arg(color.name()));
    ui->graphicsView_3->setStyleSheet(QString("background-color:%1").arg(color.name()));

    // 画板
    graphicsView = new QGraphicsView(this);
    viewWidth = this->width()-20; // 获取窗口的宽度
    viewHeight = this->height()-290; // 获取窗口的高度
    graphicsView->setGeometry(0, 250, viewWidth, viewHeight);

    graphicsView->setStyleSheet("background:transparent;");
    graphicsView->setFrameShape(QFrame::NoFrame); // 设置无边框
    graphicsView->installEventFilter(this);
    graphicsView->viewport()->installEventFilter(this);
    scene = new QGraphicsScene(this);
    scene->update();
    customImage = new QCustomImage(800,600);
    customImage->setGeometry(0, 0);
    customImage->update();
    scene->addItem(customImage);
    graphicsView->setScene(scene);

    // 设置视图的矩形区域，并留出边距
    QRectF viewRect = scene->sceneRect();
    int margin = 50;
    viewRect.setX(viewRect.x() - margin);
    // 左上角减去边距
    viewRect.setY(viewRect.y() - margin); // 左上角减去边距
    // 定义边距大小
    viewRect.setWidth(viewRect.width() +  margin);
    // 左右各留出边距
    viewRect.setHeight(viewRect.height() +  margin);
    // 上下各留出边距
    graphicsView->setSceneRect(viewRect);


    // 功能按钮
    ui->painting->setStyleSheet("QPushButton {background-color:QColor(200,200,200);}");
    ui->painting->setDown(true);

    ui->pushButton_14->setStyleSheet("background-color:white");
    ui->pushButton_15->setStyleSheet("background-color:white");


    for (int j = 0; j < ui->gridLayout_2->count(); ++j)
    {
        QLayoutItem *itemJ = ui->gridLayout_2->itemAt(j);
        if (QPushButton *b = qobject_cast<QPushButton*>(itemJ->widget()))
        {
            b->setStyleSheet("QPushButton {background-color:white;}");
        }
    }
    for (int j = 0; j < ui->gridLayout->count(); ++j)
    {
        QLayoutItem *itemJ = ui->gridLayout->itemAt(j);
        if (QPushButton *b = qobject_cast<QPushButton*>(itemJ->widget()))
        {
            b->setStyleSheet("QPushButton { background-color:white; }");
        }
    }
    ui->my_erase->setToolTip("擦除的宽度是线宽，先调大线宽，再使用。不使用时将其移出画外。");

    // 初始化 slider 和 valueLabel
    slider = new QSlider(Qt::Horizontal, this);
    slider->setMinimum(100);
    slider->setMaximum(8000);
    slider->setValue(1000); // 初始化为 100%，对应值为 1000

    valueLabel = new QLabel(QString::number(slider->value()/10)+QString("%"), this);

    // 创建状态栏
    QStatusBar *statusBar = new QStatusBar(this);

    // 左侧文件夹信息区：文件名、序号、像素尺寸、上一张/下一张，在左侧空间平均分配
    // （右侧 valueLabel/slider 保持原有添加方式与位置，不做改动）
    QWidget *folderInfoWidget = new QWidget(this);
    QHBoxLayout *folderInfoLayout = new QHBoxLayout(folderInfoWidget);
    folderInfoLayout->setContentsMargins(4, 0, 4, 0);
    folderInfoLayout->setSpacing(8);

    folderFileNameLabel = new QLabel(this);
    folderFileNameLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    folderPositionLabel = new QLabel(this);
    folderPositionLabel->setAlignment(Qt::AlignCenter);
    folderSizeLabel = new QLabel(this);
    folderSizeLabel->setAlignment(Qt::AlignCenter);
    folderSizeLabel->setToolTip("当前图片像素尺寸");
    folderPrevButton = new QPushButton("上一张", this);
    folderPrevButton->setToolTip("切换到文件夹中的上一张图片");
    folderNextButton = new QPushButton("下一张", this);
    folderNextButton->setToolTip("切换到文件夹中的下一张图片");

    // 扁平按钮样式：仅保留淡淡的边框表示可点击
    const QString flatBtnStyle = QStringLiteral(
        "QPushButton {"
        "  border: 1px solid #c8c8c8;"
        "  border-radius: 3px;"
        "  background: transparent;"
        "  padding: 0px 6px;"
        "}"
        "QPushButton:hover { background: #eef2f7; border-color: #8ab4e8; }"
        "QPushButton:pressed { background: #dce6f5; }"
        "QPushButton:disabled { color: #aaaaaa; border-color: #e6e6e6; }");
    for (QPushButton *btn : {folderPrevButton, folderNextButton}) {
        btn->setFlat(true);
        btn->setFixedHeight(20); // 不高于标签，避免把状态栏撑高
        btn->setFixedWidth(60);
        btn->setStyleSheet(flatBtnStyle);
        btn->setFocusPolicy(Qt::NoFocus);
    }

    folderInfoLayout->addWidget(folderFileNameLabel, 1);
    folderInfoLayout->addWidget(folderPositionLabel, 1);
    folderInfoLayout->addWidget(folderSizeLabel, 1);
    folderInfoLayout->addWidget(folderPrevButton, 0);
    folderInfoLayout->addWidget(folderNextButton, 0);
    statusBar->addWidget(folderInfoWidget, 1);

    connect(folderPrevButton, &QPushButton::clicked, this, [this]() {
        if (m_folderImageIndex > 0)
            showFolderImage(m_folderImageIndex - 1);
    });
    connect(folderNextButton, &QPushButton::clicked, this, [this]() {
        if (m_folderImageIndex >= 0 && m_folderImageIndex + 1 < m_folderImages.size())
            showFolderImage(m_folderImageIndex + 1);
    });
    statusBar->addPermanentWidget(valueLabel);
    // 给 slider 设 stretch，使其像之前一样占据右侧约一半空间，左侧文件夹信息区占另一半
    statusBar->addPermanentWidget(slider, 1);
    updateFolderStatus();
    setStatusBar(statusBar);

    // 连接菜单项的信号和槽
    ui->menu->setIcon(QIcon());
    ui->menu->setTitle("菜单(space)");


    // 为每个 QAction 设置快捷键
    ui->new_window->setShortcut(QKeySequence("Ctrl+N"));  // 新建文件快捷键 Ctrl+N
    ui->open_file->setShortcut(QKeySequence("Ctrl+O"));  // 打开文件快捷键 Ctrl+O
    ui->open_folder->setShortcut(QKeySequence("Ctrl+Shift+O"));
    ui->save->setShortcut(QKeySequence("Ctrl+S"));  // 保存文件快捷键 Ctrl+S
    ui->save_as_anothing_file->setShortcut(QKeySequence("Ctrl+Shift+S"));  // 另存为快捷键 Ctrl+Shift+S
    ui->exit->setShortcut(QKeySequence("Ctrl+Q"));  // 退出快捷键 Ctrl+Q
    ui->redo->setShortcut(QKeySequence("Ctrl+Z"));  // 重做快捷键 Ctrl+Y
    ui->undo->setShortcut(QKeySequence("Ctrl+Y"));  // 撤销快捷键 Ctrl+Z

    // 设置显示菜单的快捷键（例如 Ctrl+M）
    showMenuAction = new QAction(this);
    this->showMenuAction->setShortcut(QKeySequence("Ctrl+Space"));
    ui->menubar->addAction(this->showMenuAction);

    // 连接菜单项的 triggered 信号和槽函数
    connect(ui->new_window, &QAction::triggered, this, [this]() {
        startNewDrawingProcess();
    });

    connect(ui->open_file, &QAction::triggered, this, [this]() {
        openImage();
    });

    connect(ui->open_folder, &QAction::triggered,
            this, &MainWindow::openImageFolder);

    connect(ui->save, &QAction::triggered, this, [this]() {
        saveImage();
    });

    connect(ui->save_as_anothing_file, &QAction::triggered, this, [this]() {
        anotheringsaveImage();
    });

    connect(ui->exit, &QAction::triggered, this, [this]() {
        exitApp();
    });

    // 将设置按钮与语言选择对话框关联
    connect(ui->set, &QPushButton::clicked, this, &MainWindow::showLanguageSelectionDialog);
    ui->sharpen->setToolTip(
        "手动锐化当前图片（可撤销）；锐化可能降低 OCR 识别率，默认识别不锐化");
    ui->sharpen->setStyleSheet("QPushButton {background-color:white;}");
    connect(ui->sharpen, &QPushButton::clicked, this, [this]() {
        const QImage processed =
            QCustomImage::sharpenImage(customImage->getImage());
        if (processed.isNull()) {
            showFloatingMessage("图片处理失败", 2000);
            return;
        }
        customImage->applyEditedImage(processed);
        showFloatingMessage("已轻度锐化图片，可撤销", 2000);
    });
    ui->set->setGeometry(viewWidth-40,0,viewWidth,40);

    m_aiImageButton = new QPushButton(this);
    m_aiImageButton->setToolTip("AI 生图：打开文生图窗口，生成图片并替换画布");
    m_aiImageButton->setIcon(QIcon(":/new/prefix1/MdiRobotImage.svg"));
    m_aiImageButton->setIconSize(QSize(32, 32));
    m_aiImageButton->setStyleSheet("QPushButton { background-color:white; border:none; }");
    m_aiImageButton->setFixedSize(40, 40);
    // 与 OCR 按钮同列、位于其正上方，图标配色与其它工具栏图标一致。
    const QPoint ocrTopLeft = ui->ocr->mapTo(this, QPoint(0, 0));
    m_aiImageButton->move(ocrTopLeft.x(), ocrTopLeft.y() - m_aiImageButton->height() - 12);
    connect(m_aiImageButton, &QPushButton::clicked, this, &MainWindow::openAiImageDialog);

    // 批量图片翻译回贴控件：内嵌在 OCR 按钮右侧，先把右侧工具组拉宽腾出空间。
    ui->groupBox_3->setGeometry(ui->groupBox_3->x(), ui->groupBox_3->y(),
                                340, ui->groupBox_3->height());
    m_batchTranslateWidget = new BatchImageTranslateWidget(this, ui->groupBox_3);
    m_batchTranslateWidget->setGeometry(170, 0, 164, 52);
    m_batchTranslateWidget->show();

    // 文字工具：加在左侧图像工具列顶部，并把原功能按钮网格下移让出空间。
    // 文字工具：放在图片工具列顶部的一个三层控件（第一层标题按钮、第二层字体、第三层文字属性）。
    // 先把原图片工具网格整体下移，与文字工具之间留出间隔。
    ui->groupBox_2->setGeometry(0, 0, 221, 240);
    ui->gridLayoutWidget_2->move(10, 95);

    m_textToolButton = new QPushButton(QStringLiteral("文字工具"), ui->groupBox_2);
    m_textToolButton->setCheckable(true);
    m_textToolButton->setToolTip(QStringLiteral("在图像上添加文字，支持继续输入与文本框缩放"));
    m_textToolButton->setGeometry(10, 6, 201, 24);
    m_textToolButton->setStyleSheet("QPushButton { background-color:white; }");
    connect(m_textToolButton, &QPushButton::clicked, this, &MainWindow::activateTextTool);

    // 第二层（字体）+ 第三层（文字属性）：放在标题按钮下方的方形面板里。
    m_textPanel = new QGroupBox(ui->groupBox_2);
    auto *textPanelLayout = new QVBoxLayout(m_textPanel);
    textPanelLayout->setContentsMargins(6, 2, 6, 2);
    textPanelLayout->setSpacing(2);

    auto *fontRow = new QHBoxLayout;
    fontRow->setSpacing(4);
    fontRow->addWidget(new QLabel(QStringLiteral("字体"), m_textPanel));
    m_textFontCombo = new QFontComboBox(m_textPanel);
    m_textFontCombo->setCurrentFont(QFont(QStringLiteral("宋体")));
    fontRow->addWidget(m_textFontCombo, 1);
    textPanelLayout->addLayout(fontRow);

    auto *propsRow = new QHBoxLayout;
    propsRow->setSpacing(4);
    propsRow->addWidget(new QLabel(QStringLiteral("字号"), m_textPanel));
    m_textSizeSpin = new QSpinBox(m_textPanel);
    m_textSizeSpin->setRange(6, 300);
    m_textSizeSpin->setValue(24);
    propsRow->addWidget(m_textSizeSpin);
    m_textBoldCheck = new QCheckBox(QStringLiteral("粗体"), m_textPanel);
    m_textItalicCheck = new QCheckBox(QStringLiteral("斜体"), m_textPanel);
    m_textUnderlineCheck = new QCheckBox(QStringLiteral("下划线"), m_textPanel);
    propsRow->addWidget(m_textBoldCheck);
    propsRow->addWidget(m_textItalicCheck);
    propsRow->addWidget(m_textUnderlineCheck);
    textPanelLayout->addLayout(propsRow);

    m_textPanel->setGeometry(10, 32, 201, 56);
    m_textPanel->show();

    auto applyTextProps = [this]() {
        if (!customImage)
            return;
        customImage->setTextFont(QFont(m_textFontCombo->currentFont()));
        customImage->setTextPixelSize(m_textSizeSpin->value());
        customImage->setTextBold(m_textBoldCheck->isChecked());
        customImage->setTextItalic(m_textItalicCheck->isChecked());
        customImage->setTextUnderline(m_textUnderlineCheck->isChecked());
    };
    connect(m_textFontCombo, &QFontComboBox::currentFontChanged, this, applyTextProps);
    connect(m_textSizeSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, applyTextProps);
    connect(m_textBoldCheck, &QCheckBox::toggled, this, applyTextProps);
    connect(m_textItalicCheck, &QCheckBox::toggled, this, applyTextProps);
    connect(m_textUnderlineCheck, &QCheckBox::toggled, this, applyTextProps);

    connect(ui->undo, &QAction::triggered, this, [this]() {
        int result = customImage->undoimage();
        if (result == -1) {
            QMessageBox::information(this, translateNotificationText("信息"),
                                     translateNotificationText("已是最后一个."));
        }
        this->get_refresh();
    });

    connect(ui->redo, &QAction::triggered, this, [this]() {
        int result = customImage->redoimage();
        if (result == -1) {
            QMessageBox::information(this, translateNotificationText("信息"),
                                     translateNotificationText("已是第一个."));
        }
        this->get_refresh();
    });

    // 连接显示菜单快捷键的触发事件
    connect(showMenuAction, &QAction::triggered, this, [this]() {
        ui->menu->exec(QCursor::pos());  // 显示菜单
    });



    // 初始化菜单项
    showBoundaryAction = new QAction(tr("显示边界"), this);
    hideBoundaryAction = new QAction(tr("隐藏边界"), this);

    // 设置初始状态
    showBoundaryAction->setEnabled(true);  // 可用
    hideBoundaryAction->setEnabled(false); // 禁用

    // 连接菜单项信号和槽
    connect(showBoundaryAction, &QAction::triggered, this, &MainWindow::showBoundary);
    connect(hideBoundaryAction, &QAction::triggered, this, &MainWindow::hideBoundary);

    // 启用右键菜单策略
    setContextMenuPolicy(Qt::DefaultContextMenu);

    // 初始化截图工具
    screenshotTool = new ScreenshotTool();

    connect(ui->screenshot, &QPushButton::clicked, this, [this]() {
        int delay = 0; // 默认延迟 0 秒

        // 判断哪个单选按钮被选中
        if (ui->zero->isChecked()) {
            delay = 0; // 0 秒延迟
        } else if (ui->three->isChecked()) {
            delay = 3000; // 3 秒延迟
        } else if (ui->five->isChecked()) {
            delay = 5000; // 5 秒延迟
        }

        qDebug() << "延迟" << delay / 1000 << "秒后启动截图";

        // 设置延迟
        QTimer::singleShot(delay, this, [this]() {
            qDebug() << "延迟结束后启动截图";
            this->screenshotTool->startScreenshot(); // 启动截图
        });
    });

    // 将单选按钮设置为未选中状态
    ui->zero->setChecked(true);
    connect(screenshotTool, &ScreenshotTool::screenshotTaken, this, [this]() {
        m_folderImages.clear();
        m_folderImageIndex = -1;
        filename.clear();
        // 设置 customImage 的图像
        customImage->setimage(this->screenshotTool->getScreenshotImage());
        updateFolderStatus();
        startPreOcr();

        // 将当前窗口弹出并设置为最顶层
        this->raise();           // 将窗口提升到顶层
        this->activateWindow();   // 激活窗口，使其获得焦点
    });

    ui->screenshot->setStyleSheet("background-color:white");
    ui->ocr->setStyleSheet("background-color:white");
    this->close=new QPushButton(this);
    this->save=new QPushButton(this);
    this->copy=new QPushButton(this);
    m_applyTranslationButton = new QPushButton(tr("回贴到图片"), this);
    this->text=new QTextEdit(this);
    m_translationTargetCombo = new QComboBox(this);
    m_translationWorker = new QProcess(this);

    this->close->setText("关闭");
    this->save->setText("保存");
    this->copy->setText("复制");
    m_translationTargetCombo->addItem("不翻译", QString());
    m_translationTargetCombo->addItem("英语", "eng_Latn");
    m_translationTargetCombo->addItem("中文(简体)", "zho_Hans");
    m_translationTargetCombo->addItem("中文(繁体)", "zho_Hant");
    m_translationTargetCombo->addItem("法语", "fra_Latn");
    m_translationTargetCombo->addItem("德语", "deu_Latn");
    m_translationTargetCombo->addItem("西班牙语", "spa_Latn");
    m_translationTargetCombo->addItem("意大利语", "ita_Latn");
    m_translationTargetCombo->addItem("日语", "jpn_Jpan");
    m_translationTargetCombo->addItem("韩语", "kor_Hang");
    m_translationTargetCombo->addItem("俄语", "rus_Cyrl");
    m_translationTargetCombo->addItem("阿拉伯语", "arb_Arab");
    m_translationTargetCombo->addItem("印地语", "hin_Deva");
    m_translationTargetCombo->addItem("葡萄牙语", "por_Latn");
    m_translationTargetCombo->addItem("荷兰语", "nld_Latn");
    m_translationTargetCombo->addItem("瑞典语", "swe_Latn");
    m_translationTargetCombo->addItem("波兰语", "pol_Latn");
    m_translationTargetCombo->addItem("土耳其语", "tur_Latn");
    m_translationTargetCombo->addItem("越南语", "vie_Latn");
    m_translationTargetCombo->setToolTip("选择目标语言；将自动识别 OCR 原文语言");
    m_translationTargetCombo->setCurrentIndex(0);
    viewWidth = this->width(); // 获取窗口的宽度
    viewHeight = this->height()-290; // 获取窗口的高度

    graphicsView->setGeometry(0, 250, viewWidth, viewHeight);
    // 设置 text 控件的位置和大小
    this->text->setGeometry(viewWidth, 250, viewWidth, viewHeight-25);
    updateOcrControlsGeometry();
    // 使用 Lambda 表达式连接按钮的点击事件
    connect(this->close, &QPushButton::clicked, [this]() {
        m_ocrPanelOpen = false;
        ui->ocr->setChecked(false);
        viewWidth=(this->width());
        this->text->setGeometry(viewWidth, 250, viewWidth, viewHeight-25);
        updateOcrControlsGeometry();
        graphicsView->setGeometry(0, 250, viewWidth, viewHeight);
        qDebug() << "Close button is unchecked.";
        this->get_refresh();
    });

    connect(this->save, &QPushButton::clicked, [this]() {
        QString fileName = QFileDialog::getSaveFileName(
            this, "Save File", "", "Text Files (*.txt)", nullptr,
            QFileDialog::DontUseNativeDialog);
        if (!fileName.isEmpty()) {
            QFile file(fileName);
            if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream stream(&file);
                stream << this->text->toPlainText(); // 将 text 的内容写入文件
                file.close();
                qDebug() << "Text saved to file:" << fileName;
            } else {
                qDebug() << "Failed to save file:" << fileName;
            }
        }
    });

    connect(this->copy, &QPushButton::clicked, [this]() {
        QClipboard *clipboard = QApplication::clipboard();
        clipboard->setText(this->text->toPlainText()); // 将 text 的内容复制到剪切板
        qDebug() << "Text copied to clipboard.";
    });
    connect(m_translationTargetCombo, qOverload<int>(&QComboBox::currentIndexChanged),
            this, [this](int index) {
        ++m_translationRequestId;
        m_textTranslationRequests.clear();
        m_textTranslationResults.clear();
        m_textTranslationError.clear();
        m_translationPending = false;
        if (index == 0) {
            if (!m_originalOcrText.isEmpty()) {
                text->setPlainText(m_originalOcrText);
            }
            return;
        }
        translateOcrText();
    });
    connect(m_translationWorker, &QProcess::readyReadStandardOutput,
            this, &MainWindow::handleTranslationWorkerOutput);
    connect(m_applyTranslationButton, &QPushButton::clicked,
            this, &MainWindow::startImageTranslation);
    connect(m_regionOcrWatcher, &QFutureWatcher<OcrBlockResult>::finished, this, [this]() {
        const OcrBlockResult result = m_regionOcrWatcher->result();
        if (!m_pageTranslationActive)
            return;
        if (!result.errorMessage.isEmpty()) {
            finishImageTranslation(result.errorMessage);
            return;
        }
        if (result.regions.isEmpty()) {
            finishImageTranslation("未检测到可回贴的文字区域");
            return;
        }
        if (m_imageVersion != m_pageTranslationImageVersion) {
            finishImageTranslation("处理期间图片发生了变化，请重新开始");
            return;
        }

        m_pageTranslationRegions = result.regions;
        if (!m_translationWorkerReady) {
            startTranslationWorker();
            if (m_translationWorker->state() == QProcess::NotRunning) {
                finishImageTranslation("离线翻译组件未能启动");
                return;
            }
            m_pageTranslationWaitingForWorker = true;
            if (!m_pageTranslationSilent)
                showFloatingMessage("文字区域已识别，正在加载翻译模型...", 2500);
            return;
        }
        sendImageTranslationRequests();
    });
    connect(m_imageEditWatcher, &QFutureWatcher<QImage>::finished, this, [this]() {
        if (!m_pageTranslationActive)
            return;
        if (m_imageVersion != m_pageTranslationImageVersion) {
            finishImageTranslation("处理期间图片发生了变化，请重新开始");
            return;
        }
        const QImage result = m_imageEditWatcher->result();
        if (result.isNull()) {
            finishImageTranslation("背景修复失败，请检查本地 LaMa 模型和运行库");
            return;
        }
        showTranslatedImagePreview(result);
    });
    connect(m_translationWorker, &QProcess::readyReadStandardError, this, [this]() {
        const QByteArray diagnostics = m_translationWorker->readAllStandardError().trimmed();
        if (!diagnostics.isEmpty()) {
            qWarning().noquote() << "Translation worker:" << diagnostics;
        }
    });
    connect(m_translationWorker, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_translationWorkerReady = false;
            m_translationPending = false;
            m_textTranslationRequests.clear();
            m_textTranslationResults.clear();
            m_textTranslationError.clear();
            text->setPlainText(m_originalOcrText);
            showFloatingMessage("翻译组件未能启动，请重新构建并打包翻译依赖", 4000);
            if (m_pageTranslationActive
                && (m_pageTranslationWaitingForWorker || !m_pageTranslationRequests.isEmpty())) {
                finishImageTranslation("离线翻译组件未能启动");
            }
        }
    });
    connect(m_translationWorker, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, [this](int, QProcess::ExitStatus) {
        m_translationWorkerReady = false;
        m_translationPending = false;
        if (!m_textTranslationRequests.isEmpty()) {
            m_textTranslationRequests.clear();
            m_textTranslationResults.clear();
            m_textTranslationError.clear();
            text->setPlainText(m_originalOcrText);
        }
        if (m_pageTranslationActive
            && (m_pageTranslationWaitingForWorker || !m_pageTranslationRequests.isEmpty())) {
            finishImageTranslation("离线翻译组件意外退出");
        }
        if (m_translationTargetCombo->currentIndex() > 0) {
            showFloatingMessage("翻译组件已退出，请检查翻译模型和运行库", 4000);
        }
    });
    const QStringList preloadLanguages = m_currentLanguageCodes;
    // 预热阶段不禁用 OCR 按钮，避免启动后一段时间内点击按钮无响应
    m_ocrWatcher->setFuture(QtConcurrent::run([this, preloadLanguages]() {
        QString errorMessage;
        QMutexLocker locker(&m_tessMutex);
        if (!initializeTesseract(preloadLanguages, errorMessage)) {
            QMetaObject::invokeMethod(this, [this, errorMessage]() {
                showFloatingMessage(errorMessage, 3000);
            });
        }
    }));

    // 延迟预加载离线翻译模型，避免首次翻译时等待模型加载
    QTimer::singleShot(500, this, [this]() {
        startTranslationWorker();
    });



}

MainWindow::~MainWindow()
{
    if (m_ocrWatcher->isRunning()) {
        m_ocrWatcher->waitForFinished();
    }
    if (m_preOcrWatcher->isRunning()) {
        m_preOcrWatcher->waitForFinished();
    }
    if (m_regionOcrWatcher->isRunning()) {
        m_regionOcrWatcher->waitForFinished();
    }
    if (m_imageEditWatcher->isRunning()) {
        m_imageEditWatcher->waitForFinished();
    }
    if (m_translationWorker->state() != QProcess::NotRunning) {
        m_translationWorker->terminate();
        if (!m_translationWorker->waitForFinished(2000)) {
            m_translationWorker->kill();
            m_translationWorker->waitForFinished();
        }
    }
    // 释放Tesseract API实例
    if (m_tessApi) {
        m_tessApi->End();
        delete m_tessApi;
    }
    delete ui;
}

void MainWindow::updateOcrControlsGeometry()
{
    const int panelWidth = width() - viewWidth;
    const int buttonWidth = qMax(64, qMin(110, (panelWidth - 150) / 4));
    const int comboWidth = qMax(120, panelWidth - 4 * buttonWidth);
    const int bottom = m_ocrPanelOpen ? 250 + viewHeight - 25 : viewHeight - 25;

    if (!m_ocrPanelOpen) {
        const int offscreenX = width() + 10;
        m_translationTargetCombo->setGeometry(offscreenX, bottom, comboWidth, 25);
        this->close->setGeometry(offscreenX, bottom, buttonWidth, 25);
        this->save->setGeometry(offscreenX, bottom, buttonWidth, 25);
        this->copy->setGeometry(offscreenX, bottom, buttonWidth, 25);
        m_applyTranslationButton->setGeometry(offscreenX, bottom, buttonWidth, 25);
        return;
    }

    const int right = width();
    this->copy->setGeometry(right - buttonWidth, bottom, buttonWidth, 25);
    this->save->setGeometry(right - 2 * buttonWidth, bottom, buttonWidth, 25);
    this->close->setGeometry(right - 3 * buttonWidth, bottom, buttonWidth, 25);
    m_applyTranslationButton->setGeometry(right - 4 * buttonWidth, bottom, buttonWidth, 25);
    m_translationTargetCombo->setGeometry(right - 4 * buttonWidth - comboWidth,
                                           bottom, comboWidth, 25);
}

void MainWindow::startTranslationWorker()
{
    if (m_translationWorker->state() != QProcess::NotRunning) {
        return;
    }

    const QString translationDir = QDir(QCoreApplication::applicationDirPath())
                                       .filePath("translation");
#ifdef Q_OS_WIN
    const QString workerPath = QDir(translationDir).filePath("translation_worker.exe");
#else
    const QString workerPath = QDir(translationDir).filePath("translation_worker");
#endif
    const QString modelDir = QDir(translationDir).filePath("nllb-200-distilled-600M-ct2-int8");
    const QString modelPath = QDir(modelDir).filePath("model.bin");
    const QString sentencePiecePath = QDir(modelDir).filePath("sentencepiece.bpe.model");
    const QString languageIdPath = QDir(translationDir).filePath("lid.176.ftz");

    if (!QFileInfo(workerPath).isFile()
        || !QFileInfo(modelPath).isFile()
        || !QFileInfo(sentencePiecePath).isFile()
        || !QFileInfo(languageIdPath).isFile()) {
        showFloatingMessage("翻译模型或原生运行库缺失，请重新构建并打包翻译依赖", 4000);
        return;
    }

    QStringList libraryPaths;
    libraryPaths << QDir(translationDir).filePath("lib");
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
#ifdef Q_OS_WIN
    const QString pathKey = "PATH";
#elif defined(Q_OS_MACOS)
    const QString pathKey = "DYLD_LIBRARY_PATH";
#else
    const QString pathKey = "LD_LIBRARY_PATH";
#endif
    const QString oldLibraryPath = environment.value(pathKey);
    if (!oldLibraryPath.isEmpty()) {
        libraryPaths << oldLibraryPath;
    }
    environment.insert(pathKey, libraryPaths.join(QDir::listSeparator()));
    m_translationWorker->setProcessEnvironment(environment);
    m_translationWorker->setProgram(workerPath);
    m_translationWorker->setArguments({modelDir, sentencePiecePath, languageIdPath});
    m_translationWorker->start();
}

void MainWindow::translateOcrText()
{
    m_textTranslationRequests.clear();
    m_textTranslationResults.clear();
    m_textTranslationError.clear();
    if (m_originalOcrText.trimmed().isEmpty()) {
        return;
    }

    startTranslationWorker();
    if (m_translationWorker->state() == QProcess::NotRunning) {
        text->setPlainText(m_originalOcrText);
        return;
    }

    text->setPlainText("正在翻译...");
    if (m_translationWorkerReady) {
        m_translationPending = false;
        sendTranslationRequest();
    } else {
        m_translationPending = true;
        showFloatingMessage("正在加载离线翻译模型并翻译...", 2500);
    }
}

void MainWindow::sendTranslationRequest()
{
    if (!m_translationWorkerReady
        || m_translationTargetCombo->currentIndex() <= 0
        || m_originalOcrText.trimmed().isEmpty()) {
        return;
    }

    QStringList sourceParts;
    if (m_currentLanguageCodes.contains("jpn")
        || m_currentLanguageCodes.contains("jpn_vert")) {
        sourceParts = m_originalOcrText.split(
            QRegularExpression(QStringLiteral("[\\r\\n]+")),
            Qt::SkipEmptyParts);
    } else {
        sourceParts.append(m_originalOcrText);
    }

    sourceParts.removeIf([](const QString &part) {
        return part.trimmed().isEmpty();
    });
    if (sourceParts.isEmpty()) {
        text->setPlainText(m_originalOcrText);
        showFloatingMessage("没有可翻译的文字段落", 3000);
        return;
    }

    m_textTranslationResults.fill(QString(), sourceParts.size());
    m_textTranslationError.clear();
    for (int index = 0; index < sourceParts.size(); ++index) {
        QJsonObject request;
        const quint64 requestId = ++m_translationRequestId;
        request.insert("id", static_cast<qint64>(requestId));
        request.insert("text", textForTranslation(sourceParts[index].trimmed(),
                                                  m_currentLanguageCodes));
        request.insert("target", m_translationTargetCombo->currentData().toString());
        const QString sourceLanguage = sourceLanguageForOcr(m_currentLanguageCodes);
        if (!sourceLanguage.isEmpty())
            request.insert("source", sourceLanguage);
        m_textTranslationRequests.insert(requestId, index);
        if (m_translationWorker->write(
                QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n') < 0) {
            m_textTranslationRequests.remove(requestId);
            if (m_textTranslationError.isEmpty())
                m_textTranslationError = "无法向离线翻译组件发送请求";
        }
    }

    if (m_textTranslationRequests.isEmpty()) {
        text->setPlainText(m_originalOcrText);
        showFloatingMessage(m_textTranslationError.isEmpty()
                                ? QStringLiteral("翻译请求未能发送")
                                : m_textTranslationError,
                            4000);
    }
}

void MainWindow::handleTranslationWorkerOutput()
{
    m_translationOutputBuffer.append(m_translationWorker->readAllStandardOutput());
    int newline = -1;
    while ((newline = m_translationOutputBuffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_translationOutputBuffer.left(newline).trimmed();
        m_translationOutputBuffer.remove(0, newline + 1);
        if (line.isEmpty()) {
            continue;
        }

        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(line, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            qWarning() << "Invalid translation worker response:" << parseError.errorString();
            continue;
        }

        const QJsonObject response = document.object();
        if (response.value("ready").toBool()) {
            m_translationWorkerReady = true;
            if (m_translationPending) {
                m_translationPending = false;
                sendTranslationRequest();
            }
            if (m_pageTranslationWaitingForWorker) {
                m_pageTranslationWaitingForWorker = false;
                sendImageTranslationRequests();
            }
            continue;
        }

        if (response.contains("ready") && !response.value("ready").toBool()) {
            m_textTranslationRequests.clear();
            m_textTranslationResults.clear();
            m_textTranslationError.clear();
            text->setPlainText(m_originalOcrText);
            showFloatingMessage(response.value("error").toString("翻译模型初始化失败"), 5000);
            if (m_pageTranslationActive) {
                finishImageTranslation(response.value("error").toString("翻译模型初始化失败"));
            }
            continue;
        }

        const quint64 responseId = response.value("id").toVariant().toULongLong();
        if (m_retiredPageTranslationRequests.remove(responseId))
            continue;
        const auto pageRequest = m_pageTranslationRequests.find(responseId);
        if (pageRequest != m_pageTranslationRequests.end()) {
            const int regionIndex = pageRequest.value();
            m_pageTranslationRequests.erase(pageRequest);
            if (!response.value("ok").toBool()) {
                if (m_pageTranslationError.isEmpty()) {
                    m_pageTranslationError = response.value("error").toString("文字块翻译失败");
                }
            } else {
                const QString translatedText = response.value("translation").toString();
                if (translatedText.trimmed().isEmpty()) {
                    if (m_pageTranslationError.isEmpty()) {
                        m_pageTranslationError = "有文字块的翻译结果为空";
                    }
                } else {
                    m_pageTranslationRegions[regionIndex].translation = translatedText;
                }
            }
            if (m_pageTranslationRequests.isEmpty()) {
                if (m_pageTranslationError.isEmpty()) {
                    if (m_pageTranslationTextOnly) {
                        buildTranslationTextReport();
                        finishImageTranslation();
                    } else {
                        startImageInpainting();
                    }
                } else {
                    finishImageTranslation(m_pageTranslationError);
                }
            }
            continue;
        }

        const auto textRequest = m_textTranslationRequests.find(responseId);
        if (textRequest != m_textTranslationRequests.end()) {
            const int partIndex = textRequest.value();
            m_textTranslationRequests.erase(textRequest);
            if (!response.value("ok").toBool()) {
                if (m_textTranslationError.isEmpty()) {
                    m_textTranslationError =
                        response.value("error").toString("文字段落翻译失败");
                }
            } else {
                const QString translatedText =
                    response.value("translation").toString();
                if (translatedText.trimmed().isEmpty()) {
                    if (m_textTranslationError.isEmpty())
                        m_textTranslationError = "有文字段落的翻译结果为空";
                } else if (partIndex >= 0
                           && partIndex < m_textTranslationResults.size()) {
                    m_textTranslationResults[partIndex] = translatedText;
                }
            }

            if (m_textTranslationRequests.isEmpty()) {
                if (m_textTranslationError.isEmpty()) {
                    text->setPlainText(
                        m_textTranslationResults.join(QLatin1Char('\n')));
                    showFloatingMessage("翻译完成", 1200);
                } else {
                    text->setPlainText(m_originalOcrText);
                    showFloatingMessage(m_textTranslationError, 4000);
                }
                m_textTranslationResults.clear();
                m_textTranslationError.clear();
            }
            continue;
        }

        if (responseId != m_translationRequestId) {
            continue;
        }
        if (!response.value("ok").toBool()) {
            text->setPlainText(m_originalOcrText);
            showFloatingMessage(response.value("error").toString("翻译失败"), 4000);
            continue;
        }

        const QString translatedText = response.value("translation").toString();
        if (translatedText.trimmed().isEmpty()) {
            text->setPlainText(m_originalOcrText);
            showFloatingMessage("翻译结果为空", 3000);
            continue;
        }
        text->setPlainText(translatedText);
        showFloatingMessage("翻译完成", 1200);
    }
}
// 重写右键菜单事件
void MainWindow::contextMenuEvent(QContextMenuEvent *event){
    QMenu menu(this);
    menu.addAction(showBoundaryAction);
    menu.addAction(hideBoundaryAction);
    menu.exec(event->globalPos());
}
void MainWindow::showBoundary() {
    qDebug() << "显示边界";
    // 切换菜单项状态
    showBoundaryAction->setEnabled(false);
    hideBoundaryAction->setEnabled(true);

    customImage->set_expansion(true);
}

void MainWindow::hideBoundary() {
    qDebug() << "隐藏边界";
    // 切换菜单项状态
    showBoundaryAction->setEnabled(true);
    hideBoundaryAction->setEnabled(false);

    // 添加隐藏边界的逻辑
    customImage->set_expansion(false);
}
void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event); // 首先调用基类的resizeEvent函数

    viewHeight = this->height()-290; // 获取窗口的高度

    if (m_ocrPanelOpen)
    {
        viewWidth=(this->width())/2;
        this->text->setGeometry(viewWidth, 250, viewWidth, viewHeight-25);
    }
    else
    {
        viewWidth=(this->width());
        this->text->setGeometry(viewWidth, 250, viewWidth, viewHeight-25);
    }
    updateOcrControlsGeometry();
    graphicsView->setGeometry(0, 250, viewWidth, viewHeight);

    // 调整set按钮的位置，使其位于groupBox_3的右边，不被遮盖
    int groupBox3X = ui->groupBox_3->x()+ui->groupBox_3->width();
    int buttonWidth = ui->set->width();
    int buttonHeight = ui->set->height();
    int margin = 40; // 边距
    
    // 确保按钮位于groupBox_3的右边，并且跟随窗口右上角移动
    int buttonX = qMax(groupBox3X , this->width() - buttonWidth - margin);
    int buttonY = 0;
    
    ui->set->setGeometry(buttonX, buttonY, buttonWidth, buttonHeight);

    if (m_aiImageButton) {
        // AI 生图按钮固定在 OCR 按钮正上方，随 OCR 控件位置保持一致。
        const QPoint ocrTopLeft = ui->ocr->mapTo(this, QPoint(0, 0));
        m_aiImageButton->move(ocrTopLeft.x(), ocrTopLeft.y() - m_aiImageButton->height() - 12);
    }

    this->get_refresh();
    customImage->update();
}
void MainWindow::showEvent(QShowEvent * /*event*/)
{
    connect(ui->painting, &QPushButton::clicked, this, [=]() {
        // 变成灰色
        for (int j = 0; j < ui->gridLayout->count(); ++j) {
            QLayoutItem *itemJ = ui->gridLayout->itemAt(j);
            if (QPushButton *b = qobject_cast<QPushButton*>(itemJ->widget())) {
                b->setStyleSheet("QPushButton {background-color:white;}");
            }
        }
        // 设置布局中的按钮为白色
        for (int i = 0; i < ui->gridLayout_2->count(); ++i) {
            QLayoutItem *item = ui->gridLayout_2->itemAt(i);
            if (QPushButton *button = qobject_cast<QPushButton*>(item->widget())) {
                button->setStyleSheet("QPushButton {background-color:white;}");
            }
        }
        customImage->changefunction(all_my_function::func_painting);
        customImage->changegraphics(basic);
        this->hideBoundary();
        if (m_textToolButton) {
            m_textToolButton->setChecked(false);
        }
        // 可以使用鼠标在scene上画线
        qDebug() << "按钮改变回去";
        ui->painting->setStyleSheet("QPushButton {background-color:QColor(200,200,200);}");
    });

    // 连接 spinBox 的 valueChanged 信号
    connect(ui->spinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        linewidth = value;
        customImage->setborderWidth(value);
        customImage->update();
    });

    // 监听边框的状态更改事件
    connect(ui->radioButton, &QRadioButton::toggled, this, [=](bool checked) {
        if (checked) {
            // 获取颜色值
            intred = ui->spinBox_2->value();
            intgreen = ui->spinBox_3->value();
            intblue = ui->spinBox_4->value();
            // 创建填充色
            QColor color(intred, intgreen, intblue);
            // 设置背景色
            ui->graphicsView_2->setStyleSheet(QString("background-color:%1").arg(color.name()));
            customImage->setforegroundColor(color,foreground_color);
            customImage->update();
        } else {
            // 清除填充色
            ui->graphicsView_2->setBackgroundBrush(Qt::NoBrush);
        }
    });
    // 监听填充的状态更改事件
    connect(ui->radioButton_2, &QRadioButton::toggled, this, [=](bool checked) {
        if (checked) {
            // 获取颜色值
            intred = ui->spinBox_2->value();
            intgreen = ui->spinBox_3->value();
            intblue = ui->spinBox_4->value();
            // 创建填充色
            QColor color(intred, intgreen, intblue);

            // 设置背景色
            ui->graphicsView_3->setStyleSheet(QString("background-color:%1").arg(color.name()));
            customImage->setbackgroundColor(color,background_color);
            customImage->update();

        } else {
            // 清除填充色
            ui->graphicsView_3->setBackgroundBrush(Qt::NoBrush);
        }
    });

    // 当空中的值更改时
    connect(ui->spinBox_2, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() {
        updateGraphicsViewColor(ui->radioButton, ui->radioButton_2);
    });
    connect(ui->spinBox_3, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() {
        updateGraphicsViewColor(ui->radioButton, ui->radioButton_2);
    });
    connect(ui->spinBox_4, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() {
        updateGraphicsViewColor(ui->radioButton, ui->radioButton_2);
    });

    // 当滑动条改变时，值要改变
    connect(ui->horizontalSlider, &QSlider::valueChanged, ui->spinBox_2, &QSpinBox::setValue);
    connect(ui->horizontalSlider_2, &QSlider::valueChanged, ui->spinBox_3, &QSpinBox::setValue);
    connect(ui->horizontalSlider_3, &QSlider::valueChanged, ui->spinBox_4, &QSpinBox::setValue);

    connect(ui->pushButton_14, &QPushButton::clicked, this, [=]() {
        foreground_color = !foreground_color;
        customImage->setforegroundColor(customImage->getforegroundColor(), foreground_color);

        customImage->update();

        // 根据 foreground_color 设置按钮状态和标题
        ui->pushButton_14->setText(foreground_color ? "启用" : "禁用");
    });

    connect(ui->pushButton_15, &QPushButton::clicked, this, [=]() {
        background_color = !background_color;
        customImage->setbackgroundColor(customImage->getbackgroundColr(), background_color);

        customImage->update();

        // 根据 background_color 设置按钮状态和标题
        ui->pushButton_15->setText(background_color ? "启用" : "禁用");

        // 文字工具激活时，背景色启用状态同步到文字框背景
        if (m_textToolButton && m_textToolButton->isChecked()) {
            customImage->setTextBackgroundColor(QColor(ui->spinBox_2->value(), ui->spinBox_3->value(), ui->spinBox_4->value()));
            customImage->setTextHasBackground(background_color);
        }
    });

    for (int i = 0; i < ui->gridLayout->count(); ++i) {
        QLayoutItem *item = ui->gridLayout->itemAt(i);
        if (QPushButton *button = qobject_cast<QPushButton*>(item->widget())) {
            connect(button, &QPushButton::clicked, this, [this, button]() {
                // 遍历布局中的所有按钮
                for (int j = 0; j < ui->gridLayout->count(); ++j) {
                    QLayoutItem *itemJ = ui->gridLayout->itemAt(j);
                    if (QPushButton *b = qobject_cast<QPushButton*>(itemJ->widget())) {
                        b->setStyleSheet("QPushButton {background-color:white;}");
                    }
                }
                for (int j = 0; j < ui->gridLayout_2->count(); ++j) {
                    QLayoutItem *itemJ = ui->gridLayout_2->itemAt(j);
                    if (QPushButton *b = qobject_cast<QPushButton*>(itemJ->widget())) {
                        b->setStyleSheet("QPushButton {background-color:white;}");
                    }
                }

                ui->painting->setDown(true);
                // 设置被点击的按钮为灰色
                button->setStyleSheet("QPushButton {background-color:QColor(200,200,200);}");
                QString buttonObjectName = button->objectName();
                qDebug() << buttonObjectName;
                auto it = graphicsStringToEnumMap.find(buttonObjectName);
                if (it != graphicsStringToEnumMap.end()) {
                    all_my_graphics graphicsType = *it;
                    qDebug() << graphicsType;
                    customImage->changegraphics(graphicsType);
                    this->hideBoundary();
                    if (m_textToolButton)
                        m_textToolButton->setChecked(false);
                }
            });
        }
    }

    for (int i = 0; i < ui->gridLayout_2->count(); ++i) {
        QLayoutItem *item = ui->gridLayout_2->itemAt(i);
        if (QPushButton *button = qobject_cast<QPushButton*>(item->widget())) {
            if (button == ui->sharpen)
                continue;
            connect(button, &QPushButton::clicked, this, [this, button]() {
                for (int j = 0; j < ui->gridLayout->count(); ++j) {
                    QLayoutItem *itemJ = ui->gridLayout->itemAt(j);
                    if (QPushButton *b = qobject_cast<QPushButton*>(itemJ->widget())) {
                        b->setStyleSheet("QPushButton {background-color:white;}");
                    }
                }
                // 遍历布局中的所有按钮
                for (int j = 0; j < ui->gridLayout_2->count(); ++j) {
                    QLayoutItem *itemJ = ui->gridLayout_2->itemAt(j);
                    if (QPushButton *b = qobject_cast<QPushButton*>(itemJ->widget())) {
                        b->setStyleSheet("QPushButton {background-color:white;}");
                    }
                }

                ui->painting->setStyleSheet("QPushButton {background-color:white;}");
                ui->painting->setDown(false);
                // 设置被点击的按钮
                button->setStyleSheet("QPushButton {background-color:QColor(200,200,200);}");
                QString buttonObjectName = button->objectName();
                qDebug() << buttonObjectName;
                auto it = functionStringToEnumMap.find(buttonObjectName);
                if (it != functionStringToEnumMap.end()) {
                    all_my_function functionType = *it;
                    qDebug() << functionType;
                    customImage->changefunction(functionType);
                    this->hideBoundary();
                    if (m_textToolButton)
                        m_textToolButton->setChecked(false);
                }
            });
        }
    }

    connect(customImage, &QCustomImage::change_color_signals, this, &MainWindow::get_color_signal);

    connect(customImage,&QCustomImage::refresh_signals,this,&MainWindow::get_refresh);
    connect(customImage,&QCustomImage::refresh_signals,this,&MainWindow::onImageChanged);

    // 连接滑块的值改变事件
    connect(slider, &QSlider::valueChanged, [this](int value) {
        // customImage 进行缩放
        valueLabel->setText(QString::number(value/10)+QString("%"));

        qreal percentage = sqrt(value / 1000.0);
        customImage->doScaling(percentage);
    });

}

void MainWindow::updateGraphicsViewColor(QRadioButton* radioButton1,QRadioButton* radioButton2){


    if(radioButton1->isChecked()){
        //获取颜色值
        intred=ui->spinBox_2->value();
        intgreen=ui->spinBox_3->value();
        intblue=ui->spinBox_4->value();

        //创建填充色
        QColor color(intred,intgreen,intblue);
        //设置背景色
        ui->graphicsView_2->setStyleSheet(QString("background-color:%1").arg(color.name()));
        customImage->setforegroundColor(color,foreground_color);
        customImage->update();
    }
    else if(radioButton2->isChecked()){
        //获取颜色值
        intred=ui->spinBox_2->value();
        intgreen=ui->spinBox_3->value();
        intblue=ui->spinBox_4->value();

        //创建填充色
        QColor color(intred,intgreen,intblue);
        //设置背景色
        ui->graphicsView_3->setStyleSheet(QString("background-color:%1").arg(color.name()));
        customImage->setbackgroundColor(color,background_color);
        customImage->update();
    }

    ui->horizontalSlider->setValue(intred);
    ui->horizontalSlider_2->setValue(intgreen);
    ui->horizontalSlider_3->setValue(intblue);

    // 文字工具激活时：编辑前景色 → 文字本身颜色；编辑背景色 → 文字框背景色/启用状态
    if (m_textToolButton && m_textToolButton->isChecked()) {
        QColor textCol(ui->spinBox_2->value(), ui->spinBox_3->value(), ui->spinBox_4->value());
        if (ui->radioButton->isChecked()) {
            customImage->setTextColor(textCol);
        } else if (ui->radioButton_2->isChecked()) {
            customImage->setTextBackgroundColor(textCol);
            customImage->setTextHasBackground(background_color);
        }
    }
}
void MainWindow::get_color_signal(const QColor &c)
{
    int redValue = c.red();
    int greenValue = c.green();
    int blueValue = c.blue();

    ui->spinBox_2->setValue(redValue);
    ui->spinBox_3->setValue(greenValue);
    ui->spinBox_4->setValue(blueValue);

    ui->horizontalSlider->setValue(redValue);
    ui->horizontalSlider_2->setValue(greenValue);
    ui->horizontalSlider_3->setValue(blueValue);

    if(ui->radioButton->isChecked())
    {
        ui->graphicsView_2->setStyleSheet(QString("background-color:%1").arg(c.name()));
        if(foreground_color)
        {
            qDebug() << "前景色";
            QColor nonConstColor = c;  // 创建一个非const副本
            customImage->setforegroundColor(nonConstColor, foreground_color);
        }
    }
    else
    {
        ui->graphicsView_3->setStyleSheet(QString("background-color:%1").arg(c.name()));
        if(background_color)
        {
            qDebug() << "后景色";
            QColor nonConstColor = c;  // 创建一个非const副本
            customImage->setbackgroundColor(nonConstColor, background_color);
        }
    }
    // 文字工具激活时：编辑前景色 → 文字颜色；编辑背景色 → 文字框背景色/启用状态
    if (m_textToolButton && m_textToolButton->isChecked()) {
        if (ui->radioButton->isChecked()) {
            customImage->setTextColor(c);
        } else if (ui->radioButton_2->isChecked()) {
            customImage->setTextBackgroundColor(c);
            customImage->setTextHasBackground(background_color);
        }
    }
    update();
}
// 在cpp文件中实现saveImage
void MainWindow::saveImage()
{
    // 询问用户是否保存修改
    QMessageBox::StandardButton reply = QMessageBox::question(this, "Save Changes", "是否保存修改？",
                                                              QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
    if (reply == QMessageBox::Yes) {
        QString fileFilter = "Image Files (*.png *.jpg *.bmp);;All Files (*)";
        if (this->filename.isNull()) {
            this->filename = QFileDialog::getSaveFileName(
                this, "Save Image", "", fileFilter, nullptr,
                QFileDialog::DontUseNativeDialog);
        }

        if (this->filename.isEmpty()) {
            QMessageBox::warning(this, "Error", "Failed to save the image.");
            return;
        }
        if (!customImage->getImage().save(this->filename)) {
            QMessageBox::warning(this, "Error", "Failed to save the image.");
        } else {
            QMessageBox::information(this, "Success", "Image saved successfully.");
        }
    } else  {
        return;
    }
    // 如果用户选择No，则直接退出函数，不执行保存操作
}
void MainWindow::anotheringsaveImage()
{
    // 根据需要使用someValue参数，或者忽略它
    QString fileFilter = "Image Files (*.png *.jpg *.bmp);;All Files (*)";

    this->filename = QFileDialog::getSaveFileName(
        this, "Save anothering Image", "", fileFilter, nullptr,
        QFileDialog::DontUseNativeDialog);

    if (this->filename.isEmpty()) {
        QMessageBox::warning(this, "Error", "Failed to save the image.");
        return;
    }
    if (!customImage->getImage().save(this->filename)) {
        QMessageBox::warning(this, "Error", "Failed to save the image.");
    } else {
        QMessageBox::information(this, "Success", "Image saved successfully.");
    }
}
void MainWindow::startNewDrawingProcess()
{
    qint64 processId = 0;
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), {},
                                 QCoreApplication::applicationDirPath(), &processId)) {
        QMessageBox::warning(this, tr("无法新建窗口"),
                             tr("启动新窗口失败，请检查程序文件和运行库。"));
    }
}
// 在cpp文件中实现openImage
void MainWindow::openImage()
{
    if (!confirmSaveBeforeReplacingImage())
        return;

    QString fileFilter = "Image Files (*.png *.jpg *.bmp);;All Files (*)";
    const QString selectedFile = QFileDialog::getOpenFileName(
        this, "Open Image", "", fileFilter, nullptr,
        QFileDialog::DontUseNativeDialog);
    if (selectedFile.isEmpty())
        return;

    QImage image(selectedFile);
    if (image.isNull()) {
        QMessageBox::warning(this, "Error", "Failed to load the image.");
    } else {
        m_folderImages.clear();
        m_folderImageIndex = -1;
        filename = selectedFile;
        customImage->setimage(image);
        updateFolderStatus();
        startPreOcr();
    }
}

void MainWindow::openImageFile(const QString &path)
{
    if (path.isEmpty())
        return;

    QImage image(path);
    if (image.isNull()) {
        QMessageBox::warning(this, "Error", "Failed to load the image.");
        return;
    }
    m_folderImages.clear();
    m_folderImageIndex = -1;
    filename = path;
    customImage->setimage(image);
    updateFolderStatus();
    startPreOcr();
}

void MainWindow::openAiImageDialog()
{
    if (!m_aiImageDialog) {
        m_aiImageDialog = new AiImageChatDialog(this);
        connect(m_aiImageDialog, &AiImageChatDialog::imageGenerated, this,
                [this](const QImage &image) {
                    m_folderImages.clear();
                    m_folderImageIndex = -1;
                    filename.clear();
                    customImage->setimage(image);
                    updateFolderStatus();
                    startPreOcr();
                    // 生成图已替换画布，同步为下一次图生图的底图。
                    m_aiImageDialog->setCanvasImage(customImage->getImage());
                });
        connect(m_aiImageDialog, &AiImageChatDialog::freeSelectRequested, this,
                &MainWindow::beginAiFreeSelect);
        connect(customImage, &QCustomImage::freeSelectFinished, m_aiImageDialog,
                &AiImageChatDialog::setSelectedRegion);
    }
    m_aiImageDialog->setCanvasImage(customImage->getImage());
    m_aiImageDialog->show();
    m_aiImageDialog->raise();
    m_aiImageDialog->activateWindow();
}

void MainWindow::beginAiFreeSelect()
{
    if (!customImage)
        return;
    customImage->beginFreeSelect();
    showFloatingMessage(QStringLiteral("请在画布上拖拽框选要修改的区域"), 3000);
}

void MainWindow::activateTextTool()
{
    if (!customImage)
        return;
    const bool active = m_textToolButton->isChecked();
    if (active) {
        customImage->changefunction(all_my_function::func_text);
        customImage->setTextFont(QFont(m_textFontCombo->currentFont()));
        customImage->setTextPixelSize(m_textSizeSpin->value());
        customImage->setTextBold(m_textBoldCheck->isChecked());
        customImage->setTextItalic(m_textItalicCheck->isChecked());
        customImage->setTextUnderline(m_textUnderlineCheck->isChecked());
        // 文字工具默认：前景色黑色启用（文字颜色），背景色黑色禁用（文字框透明）
        foreground_color = true;
        background_color = false;
        ui->pushButton_14->setText(QStringLiteral("启用"));
        ui->pushButton_15->setText(QStringLiteral("禁用"));
        ui->radioButton->setChecked(true);
        ui->spinBox_2->setValue(0);
        ui->spinBox_3->setValue(0);
        ui->spinBox_4->setValue(0);
        customImage->setTextColor(QColor(0, 0, 0));
        customImage->setTextHasBackground(false);
    } else {
        customImage->changefunction(all_my_function::func_painting);
    }
}

bool MainWindow::confirmSaveBeforeReplacingImage()
{
    const QMessageBox::StandardButton reply = QMessageBox::question(
        this, "Save Changes", "是否保存修改？",
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
    if (reply == QMessageBox::Cancel)
        return false;
    if (reply != QMessageBox::Yes)
        return true;

    if (filename.isEmpty()) {
        filename = QFileDialog::getSaveFileName(
            this, "Save Image", "",
            "Image Files (*.png *.jpg *.bmp);;All Files (*)");
    }
    if (filename.isEmpty()) {
        QMessageBox::warning(this, "Error", "Failed to save the image.");
        return false;
    }
    if (!customImage->getImage().save(filename)) {
        QMessageBox::warning(this, "Error", "Failed to save the image.");
        return false;
    }
    return true;
}

void MainWindow::openImageFolder()
{
    const QString folderPath = QFileDialog::getExistingDirectory(
        this, "Open Image Folder", QString(),
        QFileDialog::ShowDirsOnly | QFileDialog::DontUseNativeDialog);
    if (folderPath.isEmpty())
        return;

    QDir directory(folderPath);
    const QFileInfoList entries = directory.entryInfoList(
        QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
    QFileInfoList imageFiles;
    for (const QFileInfo &entry : entries) {
        QImageReader reader(entry.filePath());
        if (reader.canRead())
            imageFiles.append(entry);
    }
    if (imageFiles.isEmpty()) {
        showFloatingMessage("所选文件夹中没有可读取的图片", 2500);
        return;
    }

    QImageReader firstImageReader(imageFiles.first().filePath());
    const QImage firstImage = firstImageReader.read();
    if (firstImage.isNull()) {
        showFloatingMessage("无法读取文件夹中的首张图片", 2500);
        return;
    }
    if (!confirmSaveBeforeReplacingImage())
        return;

    m_folderImages = imageFiles;
    m_folderImageIndex = 0;
    filename = imageFiles.first().filePath();
    customImage->setimage(firstImage);
    updateFolderStatus();
    startPreOcr();
}

void MainWindow::showFolderImage(int index)
{
    if (index < 0 || index >= m_folderImages.size())
        return;

    const QString imagePath = m_folderImages.at(index).filePath();
    QImageReader reader(imagePath);
    const QImage image = reader.read();
    if (image.isNull()) {
        qWarning() << "Failed to load image from folder:" << imagePath
                   << reader.errorString();
        showFloatingMessage("无法读取图片: " + m_folderImages.at(index).fileName(),
                            2500);
        return;
    }

    m_folderImageIndex = index;
    filename = imagePath;
    customImage->setimage(image);
    updateFolderStatus();
    startPreOcr();
}

void MainWindow::updateFolderStatus()
{
    if (!folderFileNameLabel || !folderPositionLabel)
        return;

    const QString fileName = filename.isEmpty()
                                 ? QString()
                                 : QFileInfo(filename).fileName();
    folderFileNameLabel->setText(fileName);
    folderFileNameLabel->setToolTip(filename);
    if (m_folderImageIndex >= 0 && !m_folderImages.isEmpty()) {
        folderPositionLabel->setText(
            QString("%1 / %2").arg(m_folderImageIndex + 1)
                .arg(m_folderImages.size()));
        folderPositionLabel->setToolTip("当前图片在文件夹中的顺序");
        if (folderSizeLabel) {
            const QSize sz = QImageReader(m_folderImages.at(m_folderImageIndex).filePath()).size();
            if (sz.isValid())
                folderSizeLabel->setText(QString("%1 × %2 px").arg(sz.width()).arg(sz.height()));
            else
                folderSizeLabel->clear();
        }
    } else {
        folderPositionLabel->clear();
        folderPositionLabel->setToolTip(QString());
        if (folderSizeLabel)
            folderSizeLabel->clear();
    }
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == graphicsView || watched == graphicsView->viewport())
        && event->type() == QEvent::Wheel
        && m_folderImageIndex >= 0 && !m_folderImages.isEmpty()) {
        auto *wheelEvent = static_cast<QWheelEvent *>(event);
        int delta = wheelEvent->angleDelta().y();
        if (delta == 0)
            delta = wheelEvent->pixelDelta().y();
        if (delta != 0) {
            const int direction = delta > 0 ? -1 : 1;
            showFolderImage(m_folderImageIndex + direction);
        }
        wheelEvent->accept();
        return true;
    }
    return QMainWindow::eventFilter(watched, event);
}
// 在cpp文件中实现exitApp
void MainWindow::exitApp()
{
    QMessageBox::StandardButton reply;
    reply = QMessageBox::question(this, "Save Changes", "Do you want to save the current file?",
                                  QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
    if(reply==QMessageBox::Cancel)
    {
        return;
    }
    else
    {
        if (reply == QMessageBox::Yes) {
            saveImage(); // 调用之前定义的保存图像函数
        }
        QApplication::quit();
    }
}
void MainWindow::get_refresh()
{
    // 获取QSlider的值，计算缩放比例
    qreal percentage = sqrt((slider->value()) / 1000.0);

    // 设置视图的变换矩阵
    QTransform transform;
    transform.scale(percentage, percentage);
    graphicsView->setTransform(transform);

    // 获取 customImage 的边界
    QRectF viewRect = customImage->boundingRect();

    // 设置场景的可视区域
    graphicsView->setSceneRect(viewRect);

    // **确保 customImage 居中**
    graphicsView->centerOn(customImage);
}

/**
 * @brief 显示浮动提示信息框
 * @param message 要显示的提示信息
 * @param timeout 显示时长（毫秒），超时后自动隐藏
 *
 * 功能说明：
 * - 使用独立通知窗口显示提示
 * - 根据文本内容调整窗口大小并在主窗口上方显示
 * - 超时后自动隐藏
 */
QStringList MainWindow::uiNotificationSourceTexts()
{
    return QStringList{
        "图片处理失败",
        "已轻度锐化图片，可撤销",
        "文字区域已识别，正在加载翻译模型...",
        "翻译组件未能启动，请重新构建并打包翻译依赖",
        "翻译组件已退出，请检查翻译模型和运行库",
        "翻译模型或原生运行库缺失，请重新构建并打包翻译依赖",
        "正在加载离线翻译模型并翻译...",
        "没有可翻译的文字段落",
        "翻译模型初始化失败",
        "翻译完成",
        "翻译失败",
        "翻译结果为空",
        "请在画布上拖拽框选要修改的区域",
        "所选文件夹中没有可读取的图片",
        "无法读取文件夹中的首张图片",
        "无法读取图片:",
        "已选择语言:",
        "正在识别，请稍候...",
        "正在识别中，请稍候...",
        "识别失败：图像为空",
        "OCR 执行失败，请检查语言数据或图像",
        "不支持的语言",
        "界面文字已切换为中文",
        "界面文字翻译失败",
        "界面语言已切换",
        "任务完成",
        "识别完成",
        "未识别到文字，请尝试提高图片清晰度",
        "请先选择译文目标语言",
        "图片翻译正在处理中，请稍候...",
        "当前没有可处理的图片",
        "正在识别文字区域...",
        "正在逐块翻译...",
        "正在修复原文字背景...",
        "信息",
        "已是最后一个.",
        "已是第一个."
    };
}

QString MainWindow::translateNotificationText(const QString &message) const
{
    if (m_notificationTranslations.isEmpty())
        return message;
    const auto exact = m_notificationTranslations.constFind(message);
    if (exact != m_notificationTranslations.constEnd())
        return exact.value();
    // 动态消息按前缀匹配（例如 "无法读取图片: xxx"）
    QString bestSource;
    QString bestTranslation;
    for (auto it = m_notificationTranslations.constBegin();
         it != m_notificationTranslations.constEnd(); ++it) {
        if (!it.key().endsWith(QLatin1Char(':')))
            continue;
        if (message.startsWith(it.key()) && it.key().size() > bestSource.size()) {
            bestSource = it.key();
            bestTranslation = it.value();
        }
    }
    if (!bestSource.isEmpty())
        return bestTranslation + message.mid(bestSource.size());
    return message;
}

void MainWindow::showFloatingMessage(const QString &message, int timeout) {
    if (!m_notificationWindow) {
        qWarning() << "Cannot show a notification before it is initialized";
        return;
    }
    m_notificationWindow->showMessage(translateNotificationText(message), timeout);
}

bool MainWindow::initializeTesseract(const QStringList &languageCodes, QString &errorMessage)
{
    const QString tessdataPath = TessdataUtils::findPath(languageCodes);
    if (tessdataPath.isEmpty()) {
        errorMessage = "OCR 语言数据缺失，请安装所选语言的 traineddata 文件";
        return false;
    }

    const QString languages = languageCodes.join("+");
    const bool needsInitialization = !m_tessApi
        || m_tessdataPath != tessdataPath
        || m_tessLanguages != languages;
    if (!m_tessApi) {
        m_tessApi = new tesseract::TessBaseAPI();
    } else if (needsInitialization) {
        m_tessApi->End();
    }

    if (needsInitialization) {
        if (m_tessApi->Init(tessdataPath.toUtf8().constData(),
                            languages.toUtf8().constData(),
                            tesseract::OcrEngineMode::OEM_LSTM_ONLY)) {
            m_tessApi->End();
            delete m_tessApi;
            m_tessApi = nullptr;
            m_tessdataPath.clear();
            m_tessLanguages.clear();
            errorMessage = "OCR 初始化失败，请检查库文件";
            return false;
        }
        m_tessdataPath = tessdataPath;
        m_tessLanguages = languages;
    }

    return true;
}

// 这里调用ocr的库函数来实现。
void MainWindow::showLanguageSelectionDialog()
{
    LanguageSelectionDialog dialog(this);
    dialog.setSelectedLanguageCodes(m_currentLanguageCodes);
    if (dialog.exec() == QDialog::Accepted) {
        const QStringList newCodes = dialog.selectedLanguageCodes();
        if (newCodes != m_currentLanguageCodes) {
            m_currentLanguageCodes = newCodes;
            showFloatingMessage("已选择语言: " + m_currentLanguageCodes.join(", "), 2000);

            // 保存选择的语言设置到文件
            QFile file("language_settings.txt");
            if (file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
                QTextStream out(&file);
                for (const QString &code : m_currentLanguageCodes) {
                    out << code << "\n";
                }
                file.close();
            }

            // 语言变化使预识别缓存失效，并按新语言重新预识别
            ++m_imageVersion;
            m_preOcrCache.clear();
            startPreOcr();
        }
    }

    // 「语言」标签页点击确定后，翻译整个软件界面文字
    const QString uiLanguage = dialog.selectedUiLanguageCode();
    if (!uiLanguage.isEmpty()) {
        QTimer::singleShot(0, this, [this, uiLanguage]() {
            applyUiTranslation(uiLanguage);
        });
    }
}

void MainWindow::on_ocr_clicked() {
    if (m_ocrPanelOpen)
        ui->ocr->setChecked(true);

    if (m_ocrWatcher->isRunning()) {
        if (!m_ocrPanelOpen)
            ui->ocr->setChecked(false);
        showFloatingMessage("正在识别，请稍候...", 1000);
        return;
    }

    // 1. UI 布局调整逻辑
    if (!m_ocrPanelOpen) {
        m_ocrPanelOpen = true;
        ui->ocr->setChecked(true);
        viewWidth = this->width() / 2;
        graphicsView->setGeometry(0, 250, viewWidth, viewHeight);
        this->text->setGeometry(viewWidth, 250, viewWidth, viewHeight - 25);
        updateOcrControlsGeometry();
        this->get_refresh();
        customImage->update();
    }

    this->text->clear();
    m_originalOcrText.clear();
    ++m_translationRequestId;
    m_translationPending = false;
    m_textTranslationRequests.clear();
    m_textTranslationResults.clear();
    m_textTranslationError.clear();

    // 命中预识别缓存：直接显示，避免重复识别
    if (m_preOcrCacheVersion == m_imageVersion && !m_preOcrCache.isEmpty()) {
        applyOcrResult(m_preOcrCache);
        return;
    }

    showFloatingMessage("正在识别中，请稍候...", 1000);

    // QImage uses implicit sharing; this snapshot detaches if the source is later edited.
    QImage inputImage = customImage->getImage();
    if (inputImage.isNull()) {
        showFloatingMessage("识别失败：图像为空", 2000);
        return;
    }

    const QStringList languageCodes = m_currentLanguageCodes;
    ui->ocr->setEnabled(false);

    // 3. 异步执行
    m_ocrWatcher->setFuture(QtConcurrent::run([this, image = std::move(inputImage), languageCodes]() {
        try {
            QString errorMessage;
            const QString recognizedText = performOcr(image, languageCodes, errorMessage);
            if (!errorMessage.isEmpty()) {
                QMetaObject::invokeMethod(this, [this, errorMessage]() {
                    showFloatingMessage(errorMessage, 3000);
                });
                return;
            }

            // --- 更新 UI ---
            QMetaObject::invokeMethod(this, [this, recognizedText]() {
                applyOcrResult(recognizedText);
            });

        } catch (const std::exception& e) {
            qDebug() << "OCR Exception:" << e.what();
            QMetaObject::invokeMethod(this, [this]() {
                showFloatingMessage("OCR 执行失败，请检查语言数据或图像", 3000);
            });
        }
    }));
}

void MainWindow::onImageChanged()
{
    // 图像内容发生变化（加载/撤销/重做/绘制/缩放等），预识别缓存随之失效
    ++m_imageVersion;
}

QString MainWindow::performOcr(const QImage &image, const QStringList &languageCodes, QString &errorMessage)
{
    if (languageCodes.contains("jpn") || languageCodes.contains("jpn_vert")) {
        const OcrBlockResult blockResult = performOcrBlocks(image, languageCodes);
        if (!blockResult.errorMessage.isEmpty()) {
            errorMessage = blockResult.errorMessage;
            return QString();
        }

        QStringList recognizedBlocks;
        for (const OcrTextRegion &region : blockResult.regions) {
            const QString text = region.text.trimmed();
            if (!text.isEmpty())
                recognizedBlocks.append(text);
        }
        if (recognizedBlocks.isEmpty()) {
            errorMessage = "未识别到日文文本区域";
            return QString();
        }
        return recognizedBlocks.join('\n');
    }

    QMutexLocker locker(&m_tessMutex);

    if (!initializeTesseract(languageCodes, errorMessage)) {
        return QString();
    }

    m_tessApi->SetPageSegMode(tesseract::PageSegMode::PSM_AUTO);

    const QImage preparedImage = prepareImageForOcr(image);
    QImage grayImage = preparedImage.convertToFormat(QImage::Format_Grayscale8);
    m_tessApi->SetImage(grayImage.constBits(),
                        grayImage.width(),
                        grayImage.height(),
                        1,
                        grayImage.bytesPerLine());

    // 执行 OCR 识别
    char* outText = m_tessApi->GetUTF8Text();
    const QString recognizedText = outText ? QString::fromUtf8(outText) : QString();
    delete[] outText;

    return recognizedText;
}

OcrBlockResult MainWindow::performOcrBlocksFromOpenCvCandidates(
    const QImage &image, const QStringList &languageCodes,
    OcrPreprocessingMode mode, QStringList *diagnostics)
{
    OcrBlockResult result;
    const QVector<QRect> candidates =
        detectTextBlocksWithOpenCv(image, diagnostics);
    if (candidates.isEmpty())
        return result;

    const bool japanese =
        languageCodes.contains("jpn") || languageCodes.contains("jpn_vert");
    QMutexLocker locker(&m_tessMutex);
    for (const QRect &candidate : candidates) {
        const bool vertical = japanese
                              && candidate.height() >= candidate.width() * 1.15;
        QStringList recognitionLanguages = languageCodes;
        const int japaneseIndex = recognitionLanguages.indexOf("jpn");
        const int verticalJapaneseIndex = recognitionLanguages.indexOf("jpn_vert");
        if (vertical && japaneseIndex >= 0) {
            recognitionLanguages[japaneseIndex] = "jpn_vert";
        } else if (vertical && verticalJapaneseIndex < 0) {
            recognitionLanguages.append("jpn_vert");
        } else if (!vertical && verticalJapaneseIndex >= 0) {
            recognitionLanguages[verticalJapaneseIndex] = "jpn";
        }

        if (!initializeTesseract(recognitionLanguages, result.errorMessage))
            return result;

        const bool narrowVertical = vertical && candidate.width() < 80;
        const int horizontalMargin = narrowVertical
                                         ? qMax(16, candidate.height() / 6)
                                         : qMax(8, candidate.width() / 6);
        const int verticalMargin = narrowVertical
                                       ? qMax(18, candidate.height() / 4)
                                       : qMax(8, candidate.height() / 10);
        const QRect cropBounds = candidate.adjusted(-horizontalMargin,
                                                     -verticalMargin,
                                                     horizontalMargin,
                                                     verticalMargin)
                                     .intersected(image.rect());
        if (cropBounds.width() < 3 || cropBounds.height() < 3)
            continue;

        const QImage crop = image.copy(cropBounds);
        const QImage preparedCrop = prepareImageForOcr(crop, mode);
        if (preparedCrop.isNull())
            continue;
        const QImage grayCrop =
            preparedCrop.convertToFormat(QImage::Format_Grayscale8);
        const qreal scaleX =
            static_cast<qreal>(crop.width()) / preparedCrop.width();
        const qreal scaleY =
            static_cast<qreal>(crop.height()) / preparedCrop.height();

        m_tessApi->SetPageSegMode(
            vertical ? tesseract::PageSegMode::PSM_SINGLE_BLOCK_VERT_TEXT
                     : tesseract::PageSegMode::PSM_SINGLE_BLOCK);
        m_tessApi->SetImage(grayCrop.constBits(), grayCrop.width(),
                            grayCrop.height(), 1, grayCrop.bytesPerLine());
        if (m_tessApi->Recognize(nullptr) != 0)
            continue;

        std::unique_ptr<tesseract::ResultIterator> iterator(m_tessApi->GetIterator());
        if (!iterator)
            continue;

        QStringList recognizedParts;
        QRect recognizedBounds;
        qreal weightedConfidence = 0.0;
        int confidenceWeight = 0;
        const auto level = tesseract::PageIteratorLevel::RIL_PARA;
        iterator->Begin();
        do {
            if (iterator->Empty(level))
                continue;

            std::unique_ptr<char[]> recognizedText(iterator->GetUTF8Text(level));
            if (!recognizedText)
                continue;
            const QString text = textForTranslation(
                QString::fromUtf8(recognizedText.get()).trimmed(), languageCodes);
            const qreal confidence = iterator->Confidence(level);
            if (text.size() < 2 || confidence < 45.0)
                continue;

            int left = 0;
            int top = 0;
            int right = 0;
            int bottom = 0;
            if (!iterator->BoundingBox(level, &left, &top, &right, &bottom))
                continue;

            const int mappedLeft =
                cropBounds.x() + static_cast<int>(std::floor(left * scaleX));
            const int mappedTop =
                cropBounds.y() + static_cast<int>(std::floor(top * scaleY));
            const int mappedRight =
                cropBounds.x() + static_cast<int>(std::ceil(right * scaleX));
            const int mappedBottom =
                cropBounds.y() + static_cast<int>(std::ceil(bottom * scaleY));
            const QRect textBounds(mappedLeft, mappedTop,
                                   mappedRight - mappedLeft,
                                   mappedBottom - mappedTop);
            const QRect clippedTextBounds = textBounds.intersected(image.rect());
            if (clippedTextBounds.isEmpty())
                continue;

            recognizedParts.append(text);
            recognizedBounds = recognizedBounds.isEmpty()
                                   ? clippedTextBounds
                                   : recognizedBounds.united(clippedTextBounds);
            const int weight = text.size();
            weightedConfidence += confidence * weight;
            confidenceWeight += weight;
        } while (iterator->Next(level));
        if (recognizedParts.isEmpty() || recognizedBounds.isEmpty())
            continue;

        OcrTextRegion region;
        region.text = textForTranslation(
            recognizedParts.join(vertical ? QString() : QStringLiteral(" ")),
            languageCodes);
        region.bounds = recognizedBounds;
        region.confidence = weightedConfidence / qMax(1, confidenceWeight);
        region.verticalText = vertical;
        if (vertical)
            region.layoutBounds = findLightTextContainer(image, region.bounds, 5.0);
        if (region.layoutBounds.isEmpty())
            region.layoutBounds = cropBounds;

        bool duplicate = false;
        for (OcrTextRegion &existing : result.regions) {
            const QRect overlap = existing.bounds.intersected(region.bounds);
            const qint64 overlapArea = static_cast<qint64>(overlap.width())
                                       * overlap.height();
            const qint64 smallerArea = qMin(
                static_cast<qint64>(existing.bounds.width())
                    * existing.bounds.height(),
                static_cast<qint64>(region.bounds.width())
                    * region.bounds.height());
            if (smallerArea > 0 && overlapArea * 2 >= smallerArea) {
                if (region.confidence > existing.confidence)
                    existing = region;
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
            result.regions.append(std::move(region));
    }

    if (diagnostics) {
        for (const OcrTextRegion &region : result.regions) {
            diagnostics->append(QStringLiteral(
                "OpenCV crop OCR: confidence=%1 bounds=%2,%3,%4,%5 text=%6")
                                    .arg(region.confidence, 0, 'f', 1)
                                    .arg(region.bounds.x()).arg(region.bounds.y())
                                    .arg(region.bounds.width()).arg(region.bounds.height())
                                    .arg(region.text.simplified()));
        }
    }
    return result;
}

OcrBlockResult MainWindow::performOcrTextLinesFromOpenCv(
    const QImage &image, const QStringList &languageCodes,
    OcrPreprocessingMode mode, QStringList *diagnostics)
{
    OcrBlockResult result;
    const QVector<QRect> candidates =
        detectTextLinesWithOpenCv(image, diagnostics);
    if (candidates.isEmpty()) {
        result.errorMessage = "OpenCV 未检测到文字行";
        return result;
    }

    QMutexLocker locker(&m_tessMutex);
    if (!initializeTesseract(languageCodes, result.errorMessage))
        return result;

    struct RecognizedLine
    {
        QString text;
        QRect bounds;
        qreal confidence = 0.0;
    };
    QVector<RecognizedLine> recognizedLines;
    for (const QRect &candidate : candidates) {
        const QRect cropBounds =
            candidate.adjusted(-3, -3, 3, 3).intersected(image.rect());
        if (cropBounds.width() < 3 || cropBounds.height() < 3)
            continue;

        const QImage preparedCrop = prepareImageForOcr(image.copy(cropBounds), mode)
                                        .convertToFormat(QImage::Format_Grayscale8);
        if (preparedCrop.isNull())
            continue;
        const int scale = preparedCrop.height() < 24 ? 3 : 2;
        const QImage crop = preparedCrop.scaled(
            preparedCrop.width() * scale, preparedCrop.height() * scale,
            Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

        m_tessApi->SetPageSegMode(tesseract::PageSegMode::PSM_SINGLE_LINE);
        m_tessApi->SetImage(crop.constBits(), crop.width(), crop.height(),
                            1, crop.bytesPerLine());
        if (m_tessApi->Recognize(nullptr) != 0)
            continue;

        std::unique_ptr<tesseract::ResultIterator> iterator(m_tessApi->GetIterator());
        if (!iterator)
            continue;

        const auto level = tesseract::PageIteratorLevel::RIL_TEXTLINE;
        iterator->Begin();
        if (iterator->Empty(level))
            continue;

        std::unique_ptr<char[]> recognizedText(iterator->GetUTF8Text(level));
        if (!recognizedText)
            continue;
        const QString text = QString::fromUtf8(recognizedText.get()).simplified();
        const qreal confidence = iterator->Confidence(level);
        const int wordCount = text.split(
            QRegularExpression(QStringLiteral("\\s+")),
            Qt::SkipEmptyParts).size();
        const int letterCount = text.count(
            QRegularExpression(QStringLiteral("[\\p{L}]")));
        const int numberCount = text.count(
            QRegularExpression(QStringLiteral("[\\p{N}]")));
        const bool rejected =
            text.isEmpty()
            || !text.contains(QRegularExpression(
                QStringLiteral("[\\p{L}\\p{N}]")))
            || confidence < 40.0
            || (confidence < 60.0 && (wordCount < 2 || letterCount < 2));
        const bool likelyNoise =
            confidence < 60.0 && numberCount > 0
            && numberCount * 3 > letterCount;
        if (diagnostics) {
            diagnostics->append(QStringLiteral(
                "OpenCV row OCR candidate: confidence=%1 bounds=%2,%3,%4,%5 "
                "accepted=%6 text=%7")
                                    .arg(confidence, 0, 'f', 1)
                                    .arg(candidate.x()).arg(candidate.y())
                                    .arg(candidate.width()).arg(candidate.height())
                                    .arg(rejected || likelyNoise
                                             ? QStringLiteral("no")
                                             : QStringLiteral("yes"))
                                    .arg(text));
        }
        if (rejected || likelyNoise) {
            continue;
        }

        recognizedLines.append({text, candidate, confidence});
    }

    if (recognizedLines.isEmpty()) {
        result.errorMessage = "OpenCV 文字行裁图 OCR 未识别到文字";
        return result;
    }

    struct TextGroup
    {
        QVector<int> lines;
        QRect bounds;
    };
    QVector<TextGroup> groups;
    for (int lineIndex = 0; lineIndex < recognizedLines.size(); ++lineIndex) {
        const QRect &line = recognizedLines[lineIndex].bounds;
        int bestGroup = -1;
        int bestDistance = std::numeric_limits<int>::max();
        for (int groupIndex = 0; groupIndex < groups.size(); ++groupIndex) {
            const QRect &existing = groups[groupIndex].bounds;
            const int verticalGap = qMax(
                0, qMax(line.top(), existing.top())
                       - qMin(line.bottom(), existing.bottom()) - 1);
            const int horizontalOverlap = qMax(
                0, qMin(line.right(), existing.right())
                       - qMax(line.left(), existing.left()) + 1);
            const int horizontalGap = qMax(
                0, qMax(line.left(), existing.left())
                       - qMin(line.right(), existing.right()) - 1);
            const int minimumWidth = qMin(line.width(), existing.width());
            if (verticalGap > 20
                || (horizontalOverlap < minimumWidth * 0.2
                    && horizontalGap > 20)) {
                continue;
            }

            if (verticalGap < bestDistance) {
                bestDistance = verticalGap;
                bestGroup = groupIndex;
            }
        }

        if (bestGroup < 0) {
            groups.append({{lineIndex}, line});
        } else {
            groups[bestGroup].lines.append(lineIndex);
            groups[bestGroup].bounds =
                groups[bestGroup].bounds.united(line);
        }
    }

    for (const TextGroup &group : groups) {
        if (group.bounds.width() > image.width() * 0.6
            || group.bounds.height() > image.height() * 0.15) {
            continue;
        }

        QStringList translatedParts;
        qreal confidenceTotal = 0.0;
        int confidenceWeight = 0;
        for (int lineIndex : group.lines) {
            const RecognizedLine &line = recognizedLines[lineIndex];
            translatedParts.append(line.text);
            confidenceTotal += line.confidence * line.text.size();
            confidenceWeight += line.text.size();
        }
        const QString text = textForTranslation(
            translatedParts.join(QLatin1Char(' ')), languageCodes);
        if (text.trimmed().isEmpty())
            continue;

        OcrTextRegion region;
        region.text = text;
        region.bounds = group.bounds;
        region.layoutBounds = group.bounds.adjusted(-3, -3, 3, 3)
                                  .intersected(image.rect());
        region.confidence =
            confidenceTotal / qMax(1, confidenceWeight);
        region.lineCount = group.lines.size();
        result.regions.append(std::move(region));
    }

    if (result.regions.isEmpty())
        result.errorMessage = "OpenCV 未生成可翻译的文字区域";
    if (diagnostics) {
        for (const OcrTextRegion &region : result.regions) {
            diagnostics->append(QStringLiteral(
                "OpenCV OCR region: confidence=%1 bounds=%2,%3,%4,%5 text=%6")
                                    .arg(region.confidence, 0, 'f', 1)
                                    .arg(region.bounds.x()).arg(region.bounds.y())
                                    .arg(region.bounds.width()).arg(region.bounds.height())
                                    .arg(region.text.simplified()));
        }
    }
    return result;
}

OcrBlockResult MainWindow::performOcrBlocks(const QImage &image,
                                            const QStringList &languageCodes,
                                            OcrPreprocessingMode mode,
                                            QStringList *diagnostics)
{
    OcrBlockResult result;
    const auto trace = [diagnostics](const QString &message) {
        if (diagnostics)
            diagnostics->append(message);
    };
    if (image.isNull()) {
        result.errorMessage = "识别失败：图片为空";
        return result;
    }

    if (languageCodes.contains("jpn") || languageCodes.contains("jpn_vert")) {
        OcrBlockResult croppedResult = performOcrBlocksFromOpenCvCandidates(
            image, languageCodes, mode, diagnostics);
        if (!croppedResult.errorMessage.isEmpty()
            || !croppedResult.regions.isEmpty()) {
            return croppedResult;
        }
    } else if (languageCodes.contains("eng")) {
        return performOcrTextLinesFromOpenCv(
            image, languageCodes, mode, diagnostics);
    }

    QMutexLocker locker(&m_tessMutex);
    QStringList detectionLanguageCodes = languageCodes;
    const int verticalJapaneseIndex = detectionLanguageCodes.indexOf("jpn_vert");
    if (verticalJapaneseIndex >= 0) {
        QStringList standardJapaneseCodes = detectionLanguageCodes;
        const int standardJapaneseIndex = standardJapaneseCodes.indexOf("jpn");
        if (standardJapaneseIndex >= 0) {
            standardJapaneseCodes.removeAt(verticalJapaneseIndex);
        } else {
            standardJapaneseCodes[verticalJapaneseIndex] = "jpn";
        }
        if (!TessdataUtils::findPath(standardJapaneseCodes).isEmpty())
            detectionLanguageCodes = standardJapaneseCodes;
    }

    if (!initializeTesseract(detectionLanguageCodes, result.errorMessage))
        return result;

    m_tessApi->SetPageSegMode(tesseract::PageSegMode::PSM_AUTO);
    const QImage preparedImage = prepareImageForOcr(image, mode);
    if (preparedImage.isNull()) {
        result.errorMessage = "识别失败：图片预处理失败";
        return result;
    }
    const QImage grayImage = preparedImage.convertToFormat(QImage::Format_Grayscale8);
    const qreal scaleX = static_cast<qreal>(image.width()) / preparedImage.width();
    const qreal scaleY = static_cast<qreal>(image.height()) / preparedImage.height();
    m_tessApi->SetImage(grayImage.constBits(), grayImage.width(), grayImage.height(),
                        1, grayImage.bytesPerLine());
    if (m_tessApi->Recognize(nullptr) != 0) {
        result.errorMessage = "文字区域识别失败";
        return result;
    }

    std::unique_ptr<tesseract::ResultIterator> iterator(m_tessApi->GetIterator());
    if (!iterator) {
        result.errorMessage = "OCR 未返回文字区域";
        return result;
    }

    const auto level = tesseract::PageIteratorLevel::RIL_PARA;
    iterator->Begin();
    do {
        if (iterator->Empty(level))
            continue;

        std::unique_ptr<char[]> lineText(iterator->GetUTF8Text(level));
        if (!lineText)
            continue;

        OcrTextRegion region;
        region.text = textForTranslation(
            QString::fromUtf8(lineText.get()).trimmed(), languageCodes);
        if (region.text.isEmpty())
            continue;

        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
        if (!iterator->BoundingBox(level, &left, &top, &right, &bottom))
            continue;

        const int mappedLeft = static_cast<int>(std::floor(left * scaleX));
        const int mappedTop = static_cast<int>(std::floor(top * scaleY));
        const int mappedRight = static_cast<int>(std::ceil(right * scaleX));
        const int mappedBottom = static_cast<int>(std::ceil(bottom * scaleY));
        region.bounds = QRect(mappedLeft, mappedTop,
                              mappedRight - mappedLeft, mappedBottom - mappedTop)
                            .intersected(image.rect());
        if (region.bounds.isEmpty())
            continue;
        region.confidence = iterator->Confidence(level);

        int x1 = 0;
        int y1 = 0;
        int x2 = 0;
        int y2 = 0;
        if (iterator->Baseline(tesseract::PageIteratorLevel::RIL_TEXTLINE,
                               &x1, &y1, &x2, &y2)) {
            region.angleDegrees = std::atan2(y2 - y1, x2 - x1)
                                  * 180.0 / 3.14159265358979323846;
        }

        bool underlined = false;
        bool monospace = false;
        bool smallcaps = false;
        int pointSize = 0;
        int fontId = 0;
        iterator->WordFontAttributes(&region.bold, &region.italic, &underlined,
                                     &monospace, &region.serif, &smallcaps,
                                     &pointSize, &fontId);
        result.regions.append(std::move(region));
    } while (iterator->Next(level));
    iterator.reset();

    if ((!languageCodes.contains("jpn") && !languageCodes.contains("jpn_vert"))
        || image.width() < 3 || image.height() < 3) {
        return result;
    }

    QStringList verticalLanguageCodes = languageCodes;
    const int japaneseIndex = verticalLanguageCodes.indexOf("jpn");
    if (japaneseIndex >= 0) {
        if (verticalLanguageCodes.contains("jpn_vert"))
            verticalLanguageCodes.removeAt(japaneseIndex);
        else
            verticalLanguageCodes[japaneseIndex] = "jpn_vert";
    }
    if (TessdataUtils::findPath(verticalLanguageCodes).isEmpty())
        return result;

    struct SparseTextCluster
    {
        QRect bounds;
        qreal confidence = 0.0;
        int members = 0;
    };

    QVector<SparseTextCluster> clusters;
    const QImage sparseImage = image.convertToFormat(QImage::Format_Grayscale8);
    const qreal sparseScaleX =
        static_cast<qreal>(image.width()) / sparseImage.width();
    const qreal sparseScaleY =
        static_cast<qreal>(image.height()) / sparseImage.height();
    m_tessApi->SetPageSegMode(tesseract::PageSegMode::PSM_SPARSE_TEXT);
    m_tessApi->SetImage(sparseImage.constBits(), sparseImage.width(),
                        sparseImage.height(), 1, sparseImage.bytesPerLine());
    if (m_tessApi->Recognize(nullptr) != 0) {
        qWarning() << "Sparse Japanese OCR failed; keeping automatic OCR regions";
        return result;
    }

    std::unique_ptr<tesseract::ResultIterator> sparseIterator(m_tessApi->GetIterator());
    if (!sparseIterator)
        return result;

    const auto sparseLevel = tesseract::PageIteratorLevel::RIL_PARA;
    sparseIterator->Begin();
    do {
        if (sparseIterator->Empty(sparseLevel))
            continue;

        const qreal confidence = sparseIterator->Confidence(sparseLevel);
        if (confidence < 55.0) {
            trace(QStringLiteral("sparse reject: confidence=%1")
                      .arg(confidence, 0, 'f', 1));
            continue;
        }

        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
        if (!sparseIterator->BoundingBox(sparseLevel, &left, &top, &right, &bottom))
            continue;

        const QRect scaledBounds(left, top, right - left, bottom - top);
        const int mappedLeft =
            static_cast<int>(std::floor(scaledBounds.left() * sparseScaleX));
        const int mappedTop =
            static_cast<int>(std::floor(scaledBounds.top() * sparseScaleY));
        const int mappedRight =
            static_cast<int>(std::ceil((scaledBounds.x() + scaledBounds.width())
                                       * sparseScaleX));
        const int mappedBottom =
            static_cast<int>(std::ceil((scaledBounds.y() + scaledBounds.height())
                                       * sparseScaleY));
        const QRect bounds(mappedLeft, mappedTop,
                           mappedRight - mappedLeft, mappedBottom - mappedTop);
        if (bounds.width() < 3 || bounds.height() < 3
            || bounds.width() > image.width() / 2
            || bounds.height() > image.height() / 2) {
            trace(QStringLiteral("sparse reject: bounds=%1,%2,%3,%4")
                      .arg(bounds.x()).arg(bounds.y()).arg(bounds.width())
                      .arg(bounds.height()));
            continue;
        }

        std::unique_ptr<char[]> text(sparseIterator->GetUTF8Text(sparseLevel));
        if (!text || QString::fromUtf8(text.get()).trimmed().isEmpty()) {
            trace(QStringLiteral("sparse reject: empty text"));
            continue;
        }

        clusters.append({bounds, confidence, 1});
        trace(QStringLiteral("sparse candidate: confidence=%1 bounds=%2,%3,%4,%5 text=%6")
                  .arg(confidence, 0, 'f', 1)
                  .arg(bounds.x()).arg(bounds.y()).arg(bounds.width())
                  .arg(bounds.height())
                  .arg(QString::fromUtf8(text.get()).simplified()));
    } while (sparseIterator->Next(sparseLevel));
    sparseIterator.reset();

    const auto areAdjacent = [](const QRect &first, const QRect &second) {
        const int horizontalOverlap = qMax(
            0, qMin(first.x() + first.width(), second.x() + second.width())
                   - qMax(first.x(), second.x()));
        const int verticalGap = qMax(
            0, qMax(first.y(), second.y())
                   - qMin(first.y() + first.height(), second.y() + second.height()));
        const int minimumWidth = qMin(first.width(), second.width());
        const int minimumHeight = qMin(first.height(), second.height());
        const int maximumWidth = qMax(first.width(), second.width());
        const int maximumVerticalGap = qMin(48, qMax(12, minimumHeight / 4));

        return minimumWidth * 3 >= maximumWidth
               && horizontalOverlap * 2 >= minimumWidth
               && verticalGap <= maximumVerticalGap;
    };

    bool merged = true;
    while (merged) {
        merged = false;
        for (int first = 0; first < clusters.size() && !merged; ++first) {
            for (int second = first + 1; second < clusters.size(); ++second) {
                if (!areAdjacent(clusters[first].bounds, clusters[second].bounds))
                    continue;

                const int memberCount = clusters[first].members + clusters[second].members;
                clusters[first].confidence =
                    (clusters[first].confidence * clusters[first].members
                     + clusters[second].confidence * clusters[second].members)
                    / memberCount;
                clusters[first].members = memberCount;
                clusters[first].bounds =
                    clusters[first].bounds.united(clusters[second].bounds);
                clusters.removeAt(second);
                merged = true;
                break;
            }
        }
    }
    trace(QStringLiteral("sparse clusters after merge: %1").arg(clusters.size()));
    QString verticalErrorMessage;
    if (!initializeTesseract(verticalLanguageCodes, verticalErrorMessage)) {
        qWarning() << "Vertical Japanese OCR initialization failed:"
                   << verticalErrorMessage;
        return result;
    }

    QVector<OcrTextRegion> verticalRegions;
    for (const SparseTextCluster &cluster : clusters) {
        const QRect bounds = cluster.bounds;
        if (cluster.members < 2 || cluster.confidence < 60.0
            || bounds.height() < bounds.width() * 1.1) {
            trace(QStringLiteral("cluster reject: members=%1 confidence=%2 bounds=%3,%4,%5,%6")
                      .arg(cluster.members)
                      .arg(cluster.confidence, 0, 'f', 1)
                      .arg(bounds.x()).arg(bounds.y()).arg(bounds.width())
                      .arg(bounds.height()));
            continue;
        }

        const QRect detectedContainer = findLightTextContainer(image, bounds, 5.0);
        const bool hasVerticalContainer =
            !detectedContainer.isEmpty()
            && detectedContainer.height() >= detectedContainer.width() * 1.1;
        QRect cropRect;
        if (hasVerticalContainer) {
            cropRect = detectedContainer;
        } else {
            const int horizontalMargin = qMax(20, bounds.width() / 2);
            const int topMargin = qMax(15, bounds.height() / 4);
            const int bottomMargin = bounds.height() < 160
                                         ? qMax(250, bounds.height() * 2)
                                         : qMax(40, bounds.height() / 4);
            cropRect = QRect(bounds.x() - horizontalMargin,
                             bounds.y() - topMargin,
                             bounds.width() + horizontalMargin * 2,
                             bounds.height() + topMargin + bottomMargin);
        }
        const QRect clippedCropRect = cropRect.intersected(image.rect());
        if (clippedCropRect.width() < 3 || clippedCropRect.height() < 3)
            continue;

        const QImage crop = image.copy(clippedCropRect)
                                .convertToFormat(QImage::Format_Grayscale8);
        m_tessApi->SetPageSegMode(
            tesseract::PageSegMode::PSM_SINGLE_BLOCK_VERT_TEXT);
        m_tessApi->SetImage(crop.constBits(), crop.width(), crop.height(),
                            1, crop.bytesPerLine());
        if (m_tessApi->Recognize(nullptr) != 0) {
            qWarning() << "Vertical Japanese OCR failed for candidate region";
            continue;
        }

        std::unique_ptr<tesseract::ResultIterator> verticalIterator(m_tessApi->GetIterator());
        if (!verticalIterator)
            continue;

        const auto verticalLevel = tesseract::PageIteratorLevel::RIL_PARA;
        verticalIterator->Begin();
        do {
            if (verticalIterator->Empty(verticalLevel))
                continue;

            std::unique_ptr<char[]> text(verticalIterator->GetUTF8Text(verticalLevel));
            if (!text)
                continue;

            OcrTextRegion region;
            region.text = textForTranslation(
                QString::fromUtf8(text.get()).trimmed(), languageCodes);
            region.confidence = verticalIterator->Confidence(verticalLevel);
            if (region.text.size() < 2 || region.confidence < 45.0)
                continue;

            int left = 0;
            int top = 0;
            int right = 0;
            int bottom = 0;
            if (!verticalIterator->BoundingBox(verticalLevel, &left, &top, &right, &bottom))
                continue;

            region.bounds = QRect(clippedCropRect.x() + left,
                                  clippedCropRect.y() + top,
                                  right - left, bottom - top)
                                .intersected(image.rect());
            if (!region.bounds.isEmpty()) {
                trace(QStringLiteral("vertical accepted: confidence=%1 bounds=%2,%3,%4,%5 text=%6")
                          .arg(region.confidence, 0, 'f', 1)
                          .arg(region.bounds.x()).arg(region.bounds.y())
                          .arg(region.bounds.width()).arg(region.bounds.height())
                          .arg(region.text.simplified()));
                region.layoutBounds = hasVerticalContainer
                                          ? detectedContainer
                                          : findLightTextContainer(image, region.bounds);
                region.verticalText = true;
                verticalRegions.append(std::move(region));
            }
        } while (verticalIterator->Next(verticalLevel));
    }

    if (verticalRegions.isEmpty())
        return result;

    QVector<OcrTextRegion> mergedRegions;
    for (const OcrTextRegion &region : result.regions) {
        const qint64 regionArea = static_cast<qint64>(region.bounds.width())
                                  * region.bounds.height();
        bool replaced = false;
        for (const OcrTextRegion &verticalRegion : verticalRegions) {
            const QRect overlap = region.bounds.intersected(verticalRegion.bounds);
            const qint64 overlapArea = static_cast<qint64>(overlap.width())
                                       * overlap.height();
            const qint64 verticalArea =
                static_cast<qint64>(verticalRegion.bounds.width())
                * verticalRegion.bounds.height();
            if (overlapArea * 2 >= qMin(regionArea, verticalArea)) {
                replaced = true;
                break;
            }
        }
        if (!replaced)
            mergedRegions.append(region);
    }

    for (OcrTextRegion &verticalRegion : verticalRegions) {
        bool duplicate = false;
        for (const OcrTextRegion &existingRegion : mergedRegions) {
            const QRect overlap = verticalRegion.bounds.intersected(existingRegion.bounds);
            const qint64 overlapArea = static_cast<qint64>(overlap.width())
                                       * overlap.height();
            const qint64 verticalArea =
                static_cast<qint64>(verticalRegion.bounds.width())
                * verticalRegion.bounds.height();
            const qint64 existingArea =
                static_cast<qint64>(existingRegion.bounds.width())
                * existingRegion.bounds.height();
            if (overlapArea * 2 >= qMin(verticalArea, existingArea)) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
            mergedRegions.append(std::move(verticalRegion));
    }
    result.regions = std::move(mergedRegions);

    return result;
}

QString MainWindow::runOcrPreprocessingDiagnostics(
    const QImage &image, const QStringList &languageCodes)
{
    const struct {
        OcrPreprocessingMode mode;
        const char *name;
    } variants[] = {
        {OcrPreprocessingMode::Baseline, "baseline-no-sharpen"},
        {OcrPreprocessingMode::AdaptiveSharpenExperimental,
         "experimental-adaptive-sharpen"},
        {OcrPreprocessingMode::EnlargeThenLightSharpen, "2x-then-light-sharpen"}
    };

    QStringList output;
    for (const auto &variant : variants) {
        QStringList diagnostics;
        const OcrBlockResult result = performOcrBlocks(
            image, languageCodes, variant.mode, &diagnostics);
        output.append(QStringLiteral("=== %1 ===").arg(QString::fromLatin1(variant.name)));
        if (!result.errorMessage.isEmpty()) {
            output.append(QStringLiteral("ERROR: %1").arg(result.errorMessage));
            continue;
        }

        output.append(QStringLiteral("candidate trace:"));
        output.append(diagnostics);
        output.append(QStringLiteral("regions: %1").arg(result.regions.size()));
        for (int index = 0; index < result.regions.size(); ++index) {
            const OcrTextRegion &region = result.regions[index];
            const QRect bounds = region.bounds;
            output.append(QStringLiteral(
                "%1\tconfidence=%2\tbounds=%3,%4,%5,%6\tvertical=%7")
                              .arg(index + 1)
                              .arg(region.confidence, 0, 'f', 1)
                              .arg(bounds.x())
                              .arg(bounds.y())
                              .arg(bounds.width())
                              .arg(bounds.height())
                              .arg(region.verticalText ? QStringLiteral("yes")
                                                       : QStringLiteral("no")));
            output.append(region.text.simplified());
        }
    }

    return output.join(QLatin1Char('\n'));
}

QString MainWindow::runPageTranslationDiagnostics(
    const QImage &image, const QStringList &languageCodes,
    const QString &targetLanguage, const QString &outputPath)
{
    if (image.isNull())
        return "ERROR: input image is empty";
    if (languageCodes.isEmpty())
        return "ERROR: no OCR language was specified";
    if (outputPath.trimmed().isEmpty())
        return "ERROR: output image path is empty";
    if (m_pageTranslationActive)
        return "ERROR: page translation is already active";

    const int targetIndex = m_translationTargetCombo->findData(targetLanguage);
    if (targetIndex < 1)
        return QStringLiteral("ERROR: unsupported target language: %1")
            .arg(targetLanguage);

    m_currentLanguageCodes = languageCodes;
    m_translationTargetCombo->setCurrentIndex(targetIndex);
    customImage->setimage(image);
    m_pageTranslationDiagnostic = true;
    m_pageTranslationDiagnosticOutputPath = QFileInfo(outputPath).absoluteFilePath();
    m_pageTranslationDiagnosticReport.clear();
    m_pageTranslationDiagnosticError.clear();

    QEventLoop loop;
    const QMetaObject::Connection completionConnection =
        connect(this, &MainWindow::pageTranslationFinished,
                &loop, &QEventLoop::quit);
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, this, [this]() {
        if (m_pageTranslationActive)
            finishImageTranslation("整页诊断超过 5 分钟，已停止等待");
    });

    startImageTranslation();
    if (m_pageTranslationActive) {
        timeout.start(5 * 60 * 1000);
        loop.exec();
    }

    disconnect(completionConnection);
    m_pageTranslationDiagnostic = false;
    m_pageTranslationDiagnosticOutputPath.clear();
    if (!m_pageTranslationDiagnosticError.isEmpty()) {
        return QStringLiteral("ERROR: %1\n%2")
            .arg(m_pageTranslationDiagnosticError, m_pageTranslationDiagnosticReport);
    }
    return m_pageTranslationDiagnosticReport;
}

void MainWindow::buildTranslationTextReport()
{
    QStringList report;
    for (const OcrTextRegion &region : m_pageTranslationRegions) {
        if (region.translation.trimmed().isEmpty())
            continue;
        report.append(QStringLiteral("原文: %1").arg(region.text.simplified()));
        report.append(QStringLiteral("译文: %1").arg(region.translation.simplified()));
    }
    m_pageTranslationDiagnosticReport = report.join(QLatin1Char('\n'));
}

QString MainWindow::runTranslationDiagnostics(
    const QImage &image, const QStringList &languageCodes,
    const QString &targetLanguage)
{
    if (image.isNull())
        return QStringLiteral("ERROR: 输入图片为空");
    if (languageCodes.isEmpty())
        return QStringLiteral("ERROR: 未指定 OCR 语言");
    if (targetLanguage.isEmpty())
        return QStringLiteral("ERROR: 未指定译文目标语言");
    const int targetIndex = m_translationTargetCombo->findData(targetLanguage);
    if (targetIndex < 1)
        return QStringLiteral("ERROR: 不支持的目标语言: %1").arg(targetLanguage);
    if (m_pageTranslationActive)
        return QStringLiteral("ERROR: 图片翻译正在处理中");

    m_translationTargetCombo->setCurrentIndex(targetIndex);
    m_pageTranslationDiagnostic = true;
    m_pageTranslationTextOnly = true;
    m_pageTranslationSilent = true;
    m_pageTranslationDiagnosticOutputPath.clear();
    m_pageTranslationDiagnosticReport.clear();
    m_pageTranslationDiagnosticError.clear();

    QEventLoop loop;
    const QMetaObject::Connection completionConnection =
        connect(this, &MainWindow::pageTranslationFinished,
                &loop, &QEventLoop::quit);
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, this, [this]() {
        if (m_pageTranslationActive)
            finishImageTranslation("翻译超过 5 分钟，已停止等待");
    });

    beginImageTranslation(image, languageCodes, targetLanguage);
    if (m_pageTranslationActive) {
        timeout.start(5 * 60 * 1000);
        loop.exec();
    }

    disconnect(completionConnection);
    m_pageTranslationTextOnly = false;
    m_pageTranslationDiagnostic = false;
    m_pageTranslationSilent = false;
    if (!m_pageTranslationDiagnosticError.isEmpty()) {
        return QStringLiteral("ERROR: %1\n%2")
            .arg(m_pageTranslationDiagnosticError, m_pageTranslationDiagnosticReport);
    }
    return m_pageTranslationDiagnosticReport;
}

bool MainWindow::translateUiTexts(const QStringList &sources,
                                  const QString &targetCode,
                                  QMap<QString, QString> &translations,
                                  QString &errorMessage)
{
    translations.clear();
    if (sources.isEmpty())
        return true;

    const QString translationDir = QDir(QCoreApplication::applicationDirPath())
                                       .filePath("translation");
#ifdef Q_OS_WIN
    const QString workerPath = QDir(translationDir).filePath("translation_worker.exe");
#else
    const QString workerPath = QDir(translationDir).filePath("translation_worker");
#endif
    const QString modelDir =
        QDir(translationDir).filePath("nllb-200-distilled-600M-ct2-int8");
    const QString sentencePiecePath = QDir(modelDir).filePath("sentencepiece.bpe.model");
    const QString languageIdPath = QDir(translationDir).filePath("lid.176.ftz");
    if (!QFileInfo(workerPath).isFile() || !QFileInfo(modelDir).isDir()) {
        errorMessage = "翻译模型或原生运行库缺失";
        return false;
    }

    QProcess worker;
    QStringList libraryPaths;
    libraryPaths << QDir(translationDir).filePath("lib");
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
#ifdef Q_OS_WIN
    const QString pathKey = "PATH";
#elif defined(Q_OS_MACOS)
    const QString pathKey = "DYLD_LIBRARY_PATH";
#else
    const QString pathKey = "LD_LIBRARY_PATH";
#endif
    const QString oldLibraryPath = environment.value(pathKey);
    if (!oldLibraryPath.isEmpty())
        libraryPaths << oldLibraryPath;
    environment.insert(pathKey, libraryPaths.join(QDir::listSeparator()));
    worker.setProcessEnvironment(environment);
    worker.start(workerPath, {modelDir, sentencePiecePath, languageIdPath});
    if (!worker.waitForStarted(15000)) {
        errorMessage = "无法启动离线翻译组件";
        return false;
    }

    QByteArray buffer;
    QStringList pendingLines;
    const auto readLines = [&]() {
        buffer.append(worker.readAllStandardOutput());
        int newline = -1;
        while ((newline = buffer.indexOf('\n')) >= 0) {
            const QByteArray line = buffer.left(newline).trimmed();
            buffer.remove(0, newline + 1);
            if (!line.isEmpty())
                pendingLines.append(QString::fromUtf8(line));
        }
    };

    // 等待翻译模型就绪
    bool ready = false;
    QElapsedTimer timer;
    timer.start();
    while (!ready && timer.elapsed() < 60000) {
        // 先处理已缓冲的数据，避免 waitForReadyRead 在数据已就绪时直接返回 false 导致漏读
        readLines();
        for (const QString &line : pendingLines) {
            const QJsonDocument document = QJsonDocument::fromJson(line.toUtf8());
            if (document.isObject() && document.object().value("ready").toBool())
                ready = true;
        }
        pendingLines.clear();
        if (ready)
            break;
        if (worker.state() == QProcess::NotRunning)
            break;
        worker.waitForReadyRead(500);
    }
    if (!ready) {
        qWarning() << "UI translation worker not ready. stderr:"
                   << worker.readAllStandardError();
        worker.kill();
        worker.waitForFinished(2000);
        errorMessage = "翻译模型初始化失败";
        return false;
    }

    // 一次性发送批量请求（beam_size=1 加速）
    QJsonArray batch;
    for (int i = 0; i < sources.size(); ++i) {
        QJsonObject item;
        item.insert("id", i + 1);
        item.insert("text", sources.at(i));
        batch.append(item);
    }
    QJsonObject request;
    request.insert("batch", batch);
    request.insert("target", targetCode);
    request.insert("source", QStringLiteral("zho_Hans"));
    request.insert("beam_size", 1);
    worker.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
    worker.waitForBytesWritten(10000);

    int received = 0;
    timer.restart();
    while (received < sources.size() && timer.elapsed() < 300000) {
        readLines();
        for (const QString &line : pendingLines) {
            const QJsonDocument document = QJsonDocument::fromJson(line.toUtf8());
            if (!document.isObject())
                continue;
            const QJsonObject object = document.object();
            if (object.contains("ready"))
                continue;
            const int id = object.value("id").toInt();
            if (id >= 1 && id <= sources.size()) {
                if (object.value("ok").toBool())
                    translations.insert(sources.at(id - 1),
                                        object.value("translation").toString());
                ++received;
            }
        }
        pendingLines.clear();
        if (received >= sources.size())
            break;
        if (worker.state() == QProcess::NotRunning && worker.bytesAvailable() == 0)
            break;
        worker.waitForReadyRead(500);
    }
    worker.closeWriteChannel();
    worker.waitForFinished(3000);
    if (worker.state() != QProcess::NotRunning) {
        worker.kill();
        worker.waitForFinished(1000);
    }
    if (received < sources.size()) {
        qWarning() << "UI translation incomplete:" << received << "/" << sources.size();
        errorMessage = "界面文字翻译超时";
        return false;
    }
    return true;
}

void MainWindow::applyUiTranslation(const QString &languageCode)
{
    const QString targetCode = sourceLanguageForOcr(QStringList{languageCode});
    if (targetCode.isEmpty()) {
        showFloatingMessage("不支持的语言", 3000);
        return;
    }
    // 第一次翻译前记录所有界面控件的原始中文文本
    if (m_uiOriginalTexts.isEmpty() && m_uiOriginalComboItems.isEmpty()) {
        m_uiOriginalTitle = windowTitle();
        const QList<QAction *> allActions = findChildren<QAction *>();
        for (QAction *action : allActions) {
            if (action && !action->text().trimmed().isEmpty())
                m_uiOriginalTexts.insert(action, action->text());
        }
        const QList<QAbstractButton *> allButtons = findChildren<QAbstractButton *>();
        for (QAbstractButton *button : allButtons) {
            if (button && !button->text().trimmed().isEmpty())
                m_uiOriginalTexts.insert(button, button->text());
        }
        const QList<QLabel *> allLabels = findChildren<QLabel *>();
        for (QLabel *label : allLabels) {
            if (!label || label == folderFileNameLabel || label == folderPositionLabel
                || label == folderSizeLabel)
                continue;
            if (!label->text().trimmed().isEmpty())
                m_uiOriginalTexts.insert(label, label->text());
        }
        const QList<QGroupBox *> allGroups = findChildren<QGroupBox *>();
        for (QGroupBox *group : allGroups) {
            if (group && !group->title().trimmed().isEmpty())
                m_uiOriginalTexts.insert(group, group->title());
        }
        const QList<QComboBox *> allCombos = findChildren<QComboBox *>();
        for (QComboBox *combo : allCombos) {
            if (!combo)
                continue;
            // 字体下拉框包含大量系统字体名，不需要翻译
            if (qobject_cast<QFontComboBox *>(combo))
                continue;
            if (combo->count() > 100)
                continue;
            QStringList items;
            for (int i = 0; i < combo->count(); ++i)
                items.append(combo->itemText(i));
            m_uiOriginalComboItems.insert(combo, items);
        }
    }

    // 目标语言为中文：恢复原始中文界面
    if (targetCode == QLatin1String("zho_Hans")) {
        m_notificationTranslations.clear();
        setWindowTitle(m_uiOriginalTitle);
        for (auto it = m_uiOriginalTexts.constBegin();
             it != m_uiOriginalTexts.constEnd(); ++it) {
            if (QAction *action = qobject_cast<QAction *>(it.key()))
                action->setText(it.value());
            else if (QAbstractButton *button = qobject_cast<QAbstractButton *>(it.key()))
                button->setText(it.value());
            else if (QLabel *label = qobject_cast<QLabel *>(it.key()))
                label->setText(it.value());
            else if (QGroupBox *group = qobject_cast<QGroupBox *>(it.key()))
                group->setTitle(it.value());
        }
        for (auto it = m_uiOriginalComboItems.constBegin();
             it != m_uiOriginalComboItems.constEnd(); ++it) {
            if (QComboBox *combo = qobject_cast<QComboBox *>(it.key())) {
                for (int i = 0; i < it.value().size() && i < combo->count(); ++i)
                    combo->setItemText(i, it.value().at(i));
            }
        }
        showFloatingMessage("界面文字已切换为中文", 2000);
        return;
    }

    // 始终以原始中文文本作为翻译源
    QStringList sources;
    const auto addSource = [&sources](const QString &text) {
        const QString trimmed = text.trimmed();
        if (!trimmed.isEmpty() && !sources.contains(trimmed))
            sources.append(trimmed);
    };
    addSource(m_uiOriginalTitle);
    for (auto it = m_uiOriginalTexts.constBegin();
         it != m_uiOriginalTexts.constEnd(); ++it)
        addSource(it.value());
    for (auto it = m_uiOriginalComboItems.constBegin();
         it != m_uiOriginalComboItems.constEnd(); ++it) {
        for (const QString &text : it.value())
            addSource(text);
    }
    const QStringList notificationTexts = uiNotificationSourceTexts();
    for (const QString &text : notificationTexts)
        addSource(text);
    if (sources.isEmpty())
        return;

    QMap<QString, QString> translations;
    QString errorMessage;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = translateUiTexts(sources, targetCode, translations, errorMessage);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        showFloatingMessage(errorMessage.isEmpty() ? "界面文字翻译失败" : errorMessage, 4000);
        return;
    }

    const auto translated = [&translations](const QString &text) {
        const QString key = text.trimmed();
        const QString result = translations.value(key).trimmed();
        return result.isEmpty() ? text : result;
    };

    setWindowTitle(translated(m_uiOriginalTitle));
    for (auto it = m_uiOriginalTexts.constBegin();
         it != m_uiOriginalTexts.constEnd(); ++it) {
        if (QAction *action = qobject_cast<QAction *>(it.key()))
            action->setText(translated(it.value()));
        else if (QAbstractButton *button = qobject_cast<QAbstractButton *>(it.key()))
            button->setText(translated(it.value()));
        else if (QLabel *label = qobject_cast<QLabel *>(it.key()))
            label->setText(translated(it.value()));
        else if (QGroupBox *group = qobject_cast<QGroupBox *>(it.key()))
            group->setTitle(translated(it.value()));
    }
    for (auto it = m_uiOriginalComboItems.constBegin();
         it != m_uiOriginalComboItems.constEnd(); ++it) {
        if (QComboBox *combo = qobject_cast<QComboBox *>(it.key())) {
            for (int i = 0; i < it.value().size() && i < combo->count(); ++i)
                combo->setItemText(i, translated(it.value().at(i)));
        }
    }

    // 通知窗口消息的译文映射
    m_notificationTranslations.clear();
    for (const QString &text : notificationTexts) {
        const QString key = text.trimmed();
        const QString result = translations.value(key).trimmed();
        if (!result.isEmpty())
            m_notificationTranslations.insert(key, result);
    }

    showFloatingMessage("界面语言已切换", 2000);
}

QStringList MainWindow::currentOcrLanguageCodes() const
{
    return m_currentLanguageCodes;
}

QString MainWindow::currentTranslationTarget() const
{
    return m_translationTargetCombo->currentData().toString();
}

QString MainWindow::translateImageToFile(const QImage &image,
                                         const QStringList &languageCodes,
                                         const QString &targetLanguage,
                                         const QString &outputPath)
{
    if (image.isNull())
        return QStringLiteral("ERROR: 输入图片为空");
    if (languageCodes.isEmpty())
        return QStringLiteral("ERROR: 未指定 OCR 语言");
    if (targetLanguage.isEmpty())
        return QStringLiteral("ERROR: 未指定译文目标语言");
    if (outputPath.trimmed().isEmpty())
        return QStringLiteral("ERROR: 输出图片路径为空");
    if (m_pageTranslationActive)
        return QStringLiteral("ERROR: 图片翻译正在处理中");

    m_pageTranslationDiagnostic = true;
    m_pageTranslationDiagnosticOutputPath = QFileInfo(outputPath).absoluteFilePath();
    m_pageTranslationDiagnosticReport.clear();
    m_pageTranslationDiagnosticError.clear();
    m_pageTranslationSilent = true;

    QEventLoop loop;
    const QMetaObject::Connection completionConnection =
        connect(this, &MainWindow::pageTranslationFinished, &loop, &QEventLoop::quit);
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, this, [this]() {
        if (m_pageTranslationActive)
            finishImageTranslation("整页翻译超过 5 分钟，已停止等待");
    });

    beginImageTranslation(image, languageCodes, targetLanguage);
    if (m_pageTranslationActive) {
        timeout.start(5 * 60 * 1000);
        loop.exec();
    }

    disconnect(completionConnection);
    m_pageTranslationDiagnostic = false;
    m_pageTranslationSilent = false;
    m_pageTranslationDiagnosticOutputPath.clear();
    if (!m_pageTranslationDiagnosticError.isEmpty()) {
        return QStringLiteral("ERROR: %1\n%2")
            .arg(m_pageTranslationDiagnosticError, m_pageTranslationDiagnosticReport);
    }
    return m_pageTranslationDiagnosticReport;
}

void MainWindow::showBatchCompleteNotification()
{
    if (m_notificationWindow)
        showFloatingMessage("任务完成", 3000);
}

void MainWindow::startPreOcr()
{
    const quint64 version = m_imageVersion;
    const QStringList languageCodes = m_currentLanguageCodes;

    QImage inputImage = customImage->getImage();
    if (inputImage.isNull()) {
        return;
    }

    m_preOcrWatcher->setFuture(QtConcurrent::run([this, image = std::move(inputImage), languageCodes, version]() {
        try {
            QString errorMessage;
            const QString recognizedText = performOcr(image, languageCodes, errorMessage);
            // 仅当图像在此期间未发生变化时才写入缓存
            QMetaObject::invokeMethod(this, [this, version, recognizedText]() {
                if (version == m_imageVersion) {
                    m_preOcrCache = recognizedText;
                    m_preOcrCacheVersion = version;
                }
            });
        } catch (const std::exception& e) {
            qDebug() << "Pre-OCR Exception:" << e.what();
        }
    }));
}

void MainWindow::applyOcrResult(const QString &recognizedText)
{
    if (!recognizedText.trimmed().isEmpty()) {
        m_originalOcrText = recognizedText;
        if (m_translationTargetCombo->currentIndex() > 0) {
            translateOcrText();
        } else {
            this->text->setPlainText(recognizedText);
            showFloatingMessage("识别完成", 1000);
        }
    } else {
        m_originalOcrText.clear();
        showFloatingMessage("未识别到文字，请尝试提高图片清晰度", 2000);
    }
}

void MainWindow::startImageTranslation()
{
    if (m_translationTargetCombo->currentIndex() <= 0) {
        showFloatingMessage("请先选择译文目标语言", 2000);
        return;
    }
    beginImageTranslation(customImage->getImage(), m_currentLanguageCodes,
                          m_translationTargetCombo->currentData().toString());
}

void MainWindow::beginImageTranslation(const QImage &source,
                                       const QStringList &languageCodes,
                                       const QString &targetLanguage)
{
    if (m_pageTranslationActive) {
        showFloatingMessage("图片翻译正在处理中，请稍候...", 1500);
        return;
    }

    m_pageTranslationSource = source;
    m_pageTranslationSource.setDevicePixelRatio(1.0);
    if (m_pageTranslationSource.isNull()) {
        showFloatingMessage("当前没有可处理的图片", 2000);
        return;
    }

    m_pageTranslationActive = true;
    m_pageTranslationWaitingForWorker = false;
    m_pageTranslationRequests.clear();
    m_pageTranslationRegions.clear();
    m_pageTranslationError.clear();
    m_pageTranslationTarget = targetLanguage;
    m_pageTranslationLanguageCodes = languageCodes;
    m_pageTranslationImageVersion = m_imageVersion;
    m_applyTranslationButton->setEnabled(false);

    const QImage image = m_pageTranslationSource;
    const QStringList languages = m_pageTranslationLanguageCodes;
    m_regionOcrWatcher->setFuture(QtConcurrent::run([this, image, languages]() {
        return performOcrBlocks(image, languages);
    }));
    if (!m_pageTranslationSilent)
        showFloatingMessage("正在识别文字区域...", 1500);
}

void MainWindow::sendImageTranslationRequests()
{
    if (!m_pageTranslationActive || !m_translationWorkerReady)
        return;
    if (m_translationWorker->state() == QProcess::NotRunning) {
        finishImageTranslation("离线翻译组件未运行");
        return;
    }

    m_pageTranslationRequests.clear();
    for (int i = 0; i < m_pageTranslationRegions.size(); ++i) {
        QJsonObject request;
        const quint64 requestId = ++m_translationRequestId;
        request.insert("id", static_cast<qint64>(requestId));
        request.insert("text", textForTranslation(
                                   m_pageTranslationRegions[i].text,
                                   m_pageTranslationLanguageCodes));
        request.insert("target", m_pageTranslationTarget);
        const QString sourceLanguage = sourceLanguageForOcr(m_pageTranslationLanguageCodes);
        if (!sourceLanguage.isEmpty())
            request.insert("source", sourceLanguage);
        m_pageTranslationRequests.insert(requestId, i);

        const QByteArray payload = QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
        if (m_translationWorker->write(payload) < 0) {
            m_pageTranslationRequests.remove(requestId);
            if (m_pageTranslationError.isEmpty())
                m_pageTranslationError = "无法向离线翻译组件发送请求";
        }
    }

    if (m_pageTranslationRequests.isEmpty()) {
        if (m_pageTranslationError.isEmpty())
            finishImageTranslation("没有可翻译的文字区域");
        else
            finishImageTranslation(m_pageTranslationError);
        return;
    }
    if (!m_pageTranslationSilent)
        showFloatingMessage("正在逐块翻译...", 1500);
}

void MainWindow::startImageInpainting()
{
    if (!m_pageTranslationActive || m_pageTranslationSource.isNull())
        return;
    if (m_imageVersion != m_pageTranslationImageVersion) {
        finishImageTranslation("处理期间图片发生了变化，请重新开始");
        return;
    }

    const QImage source = m_pageTranslationSource;
    const QVector<OcrTextRegion> regions = m_pageTranslationRegions;
    const QString modelPath = QDir(QCoreApplication::applicationDirPath())
                                  .filePath("models/model.onnx");
    m_imageEditWatcher->setFuture(QtConcurrent::run([source, regions, modelPath]() {
        QImage mask(source.size(), QImage::Format_Grayscale8);
        mask.fill(0);
        for (const OcrTextRegion &region : regions) {
            addTextInkMask(mask, source, region.bounds);
        }

        LamaInpainter &inpainter = LamaInpainter::instance();
        if (!inpainter.isReady() && !inpainter.loadModel(modelPath))
            return QImage();
        return inpainter.inpaint(source, mask);
    }));
    if (!m_pageTranslationSilent)
        showFloatingMessage("正在修复原文字背景...", 2000);
}

void MainWindow::showTranslatedImagePreview(const QImage &image)
{
    if (image.size() != m_pageTranslationSource.size()) {
        finishImageTranslation("修复结果尺寸与原图不一致，已取消回贴");
        return;
    }

    QImage translatedImage = image.convertToFormat(QImage::Format_ARGB32);
    QPainter painter(&translatedImage);
    painter.setRenderHint(QPainter::TextAntialiasing);

    for (const OcrTextRegion &region : m_pageTranslationRegions) {
        const QString displayText = region.translation.simplified();
        if (displayText.isEmpty())
            continue;

        const QRect targetBounds = region.layoutBounds.isEmpty()
                                       ? region.bounds : region.layoutBounds;
        const QRect bounds = targetBounds.adjusted(2, 2, -2, -2);
        if (bounds.isEmpty())
            continue;

        QColor averageColor;
        const QImage sample = m_pageTranslationSource.copy(bounds)
                                  .convertToFormat(QImage::Format_RGB32);
        qint64 red = 0;
        qint64 green = 0;
        qint64 blue = 0;
        int samples = 0;
        const int stride = qMax(1, qMin(sample.width(), sample.height()) / 12);
        for (int y = 0; y < sample.height(); y += stride) {
            for (int x = 0; x < sample.width(); x += stride) {
                const QColor color = sample.pixelColor(x, y);
                red += color.red();
                green += color.green();
                blue += color.blue();
                ++samples;
            }
        }
        if (samples > 0) {
            averageColor = QColor(static_cast<int>(red / samples),
                                  static_cast<int>(green / samples),
                                  static_cast<int>(blue / samples));
        }
        const QColor inkColor = averageColor.value() >= 128 ? Qt::black : Qt::white;

        QFont font(QFontDatabase::systemFont(QFontDatabase::GeneralFont));
        font.setStyleHint(region.serif ? QFont::Serif : QFont::SansSerif);
        font.setBold(region.bold);
        font.setItalic(region.italic);
        const qreal referenceLineHeight =
            region.lineCount > 0
                ? static_cast<qreal>(bounds.height()) / region.lineCount
                : bounds.height();
        int pixelSize = qMax(
            8, qRound(referenceLineHeight * (region.lineCount > 0 ? 0.7 : 0.8)));
        const QRect textBounds(0, 0, qMax(1, bounds.width() - 4),
                               qMax(1, bounds.height() - 4));
        const int flags = Qt::AlignCenter | Qt::TextWordWrap;
        while (pixelSize > 8) {
            font.setPixelSize(pixelSize);
            const QSize measuredSize = QFontMetrics(font)
                                           .boundingRect(textBounds, flags,
                                                        displayText).size();
            if (measuredSize.width() <= textBounds.width()
                && measuredSize.height() <= textBounds.height()) {
                break;
            }
            --pixelSize;
        }
        font.setPixelSize(pixelSize);

        painter.save();
        painter.setFont(font);
        painter.setPen(inkColor);
        if (region.verticalText && m_pageTranslationTarget == "jpn_Jpan") {
            const int characterCount = displayText.size();
            int rows = 1;
            int columns = characterCount;
            for (int candidateSize = qMin(bounds.width(), bounds.height());
                 candidateSize > 0; --candidateSize) {
                rows = qMax(1, bounds.height() / candidateSize);
                columns = (characterCount + rows - 1) / rows;
                if (columns * candidateSize <= bounds.width()) {
                    pixelSize = candidateSize;
                    break;
                }
            }
            rows = qMax(1, qMin(rows, characterCount));
            columns = (characterCount + rows - 1) / rows;
            const qreal cellWidth = static_cast<qreal>(bounds.width()) / columns;
            const qreal cellHeight = static_cast<qreal>(bounds.height()) / rows;
            font.setPixelSize(qMax(1, qMin(pixelSize,
                                           qRound(qMin(cellWidth, cellHeight) * 0.85))));
            painter.setFont(font);
            for (int index = 0; index < characterCount; ++index) {
                const int column = index / rows;
                const int row = index % rows;
                const QRectF cell(bounds.right() - (column + 1) * cellWidth + 1,
                                  bounds.top() + row * cellHeight,
                                  cellWidth, cellHeight);
                painter.drawText(cell, Qt::AlignCenter,
                                 displayText.mid(index, 1));
            }
            painter.restore();
            continue;
        }
        painter.drawText(bounds, flags, displayText);
        painter.restore();
    }
    painter.end();

    if (m_pageTranslationDiagnostic) {
        if (!translatedImage.save(m_pageTranslationDiagnosticOutputPath)) {
            finishImageTranslation("无法保存整页诊断结果图片");
            return;
        }

        QStringList report;
        report.append(QStringLiteral("regions: %1")
                          .arg(m_pageTranslationRegions.size()));
        for (int index = 0; index < m_pageTranslationRegions.size(); ++index) {
            const OcrTextRegion &region = m_pageTranslationRegions[index];
            const QRect layoutBounds = region.layoutBounds.isEmpty()
                                           ? region.bounds : region.layoutBounds;
            report.append(QStringLiteral(
                "#%1 confidence=%2 bounds=%3,%4,%5,%6 layout=%7,%8,%9,%10 vertical=%11")
                              .arg(index + 1)
                              .arg(region.confidence, 0, 'f', 1)
                              .arg(region.bounds.x()).arg(region.bounds.y())
                              .arg(region.bounds.width()).arg(region.bounds.height())
                              .arg(layoutBounds.x()).arg(layoutBounds.y())
                              .arg(layoutBounds.width()).arg(layoutBounds.height())
                              .arg(region.verticalText ? QStringLiteral("yes")
                                                       : QStringLiteral("no")));
            report.append(QStringLiteral("OCR: %1").arg(region.text));
            report.append(QStringLiteral("translation: %1").arg(region.translation));
        }
        report.append(QStringLiteral("saved: %1")
                          .arg(m_pageTranslationDiagnosticOutputPath));
        m_pageTranslationDiagnosticReport = report.join(QLatin1Char('\n'));
        finishImageTranslation();
        return;
    }

    QDialog previewDialog(nullptr, Qt::Window | Qt::WindowTitleHint
                                   | Qt::WindowSystemMenuHint
                                   | Qt::WindowMinimizeButtonHint
                                   | Qt::WindowMaximizeButtonHint
                                   | Qt::WindowCloseButtonHint);
    previewDialog.setWindowModality(Qt::ApplicationModal);
    previewDialog.setWindowTitle("译文回贴预览");
    auto *layout = new QVBoxLayout(&previewDialog);
    auto *imageLabel = new QLabel(&previewDialog);
    imageLabel->setAlignment(Qt::AlignCenter);
    imageLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
    imageLabel->setPixmap(QPixmap::fromImage(translatedImage).scaled(
        1100, 720, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    layout->addWidget(imageLabel);

    auto *buttons = new QDialogButtonBox(&previewDialog);
    QPushButton *applyButton = buttons->addButton("应用到当前图片",
                                                   QDialogButtonBox::AcceptRole);
    QPushButton *cancelButton = buttons->addButton(QDialogButtonBox::Cancel);
    connect(applyButton, &QPushButton::clicked, &previewDialog, &QDialog::accept);
    connect(cancelButton, &QPushButton::clicked, &previewDialog, &QDialog::reject);
    layout->addWidget(buttons);
    previewDialog.resize(qMin(1160, width()), qMin(800, height()));
    previewDialog.move(mapToGlobal(rect().center())
                       - QPoint(previewDialog.width() / 2, previewDialog.height() / 2));

    if (previewDialog.exec() == QDialog::Accepted) {
        customImage->applyEditedImage(translatedImage);
        startPreOcr();
    }
    finishImageTranslation();
}

void MainWindow::finishImageTranslation(const QString &errorMessage)
{
    m_pageTranslationActive = false;
    m_pageTranslationWaitingForWorker = false;
    for (auto it = m_pageTranslationRequests.cbegin();
         it != m_pageTranslationRequests.cend(); ++it) {
        m_retiredPageTranslationRequests.insert(it.key());
    }
    m_pageTranslationRequests.clear();
    m_applyTranslationButton->setEnabled(true);
    if (m_pageTranslationDiagnostic && !errorMessage.isEmpty())
        m_pageTranslationDiagnosticError = errorMessage;
    if (!errorMessage.isEmpty() && !m_pageTranslationSilent)
        showFloatingMessage(errorMessage, 3500);
    emit pageTranslationFinished();
}
