#include "mainwindow.h"
#include "./ui_mainwindow.h"
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#endif
#include <QApplication>
#include <QImage>
#include <QScrollArea>
#include <QGraphicsPixmapItem>
#include <QPalette>
#include <QGridLayout>
#include <QHBoxLayout>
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
#include <QButtonGroup>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QMessageBox>
#include <QtConcurrent/QtConcurrent>
#include <QThreadPool>
#include <QCryptographicHash>
#include <QSaveFile>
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
#include <QTextLayout>
#include <QTextOption>
#include <QScreen>
#include <QGuiApplication>
#include <algorithm>
#include <cmath>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>
#include <vector>
#include "language_selection_dialog.h"
#include "lama_inpainter.h"
#include "notification_window.h"
#include "Logger.hpp"

#ifdef OCR_HAVE_OPENCV
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#endif

namespace {

// 缓存结构版本：识别/翻译算法或数据格式变化时递增，旧缓存自动失效
constexpr int kOcrCacheSchemaVersion = 1;
constexpr int kTranslationCacheSchemaVersion = 1;

QString cacheRootDirectory()
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("cache"));
}

QString imageContentHash(const QImage &image)
{
    const QImage canonical = image.convertToFormat(QImage::Format_ARGB32);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArray::number(canonical.width()));
    hash.addData("x");
    hash.addData(QByteArray::number(canonical.height()));
    for (int y = 0; y < canonical.height(); ++y) {
        hash.addData(reinterpret_cast<const char *>(canonical.constScanLine(y)),
                     static_cast<qsizetype>(canonical.width()) * 4);
    }
    return QString::fromLatin1(hash.result().toHex());
}

QString ocrCacheKey(const QString &imageHash, const QStringList &languageCodes,
                    const QString &kind, int mode)
{
    QStringList sortedLanguages = languageCodes;
    sortedLanguages.sort();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData("ocr-cache-v");
    hash.addData(QByteArray::number(kOcrCacheSchemaVersion));
    hash.addData("|");
    hash.addData(kind.toUtf8());
    hash.addData("|");
    hash.addData(QByteArray::number(mode));
    hash.addData("|");
    hash.addData(sortedLanguages.join(QLatin1Char(',')).toUtf8());
    hash.addData("|");
    hash.addData(imageHash.toLatin1());
    return QString::fromLatin1(hash.result().toHex());
}

QJsonObject rectToJsonObject(const QRect &rect)
{
    QJsonObject object;
    object.insert(QStringLiteral("x"), rect.x());
    object.insert(QStringLiteral("y"), rect.y());
    object.insert(QStringLiteral("w"), rect.width());
    object.insert(QStringLiteral("h"), rect.height());
    return object;
}

QRect rectFromJsonObject(const QJsonObject &object)
{
    return QRect(object.value(QStringLiteral("x")).toInt(),
                 object.value(QStringLiteral("y")).toInt(),
                 object.value(QStringLiteral("w")).toInt(),
                 object.value(QStringLiteral("h")).toInt());
}

QJsonObject ocrRegionToJson(const OcrTextRegion &region)
{
    QJsonObject object;
    object.insert(QStringLiteral("bounds"), rectToJsonObject(region.bounds));
    object.insert(QStringLiteral("layoutBounds"), rectToJsonObject(region.layoutBounds));
    object.insert(QStringLiteral("text"), region.text);
    object.insert(QStringLiteral("confidence"), static_cast<double>(region.confidence));
    object.insert(QStringLiteral("lineCount"), region.lineCount);
    object.insert(QStringLiteral("sourceGlyphHeight"), region.sourceGlyphHeight);
    object.insert(QStringLiteral("verticalText"), region.verticalText);
    object.insert(QStringLiteral("bold"), region.bold);
    object.insert(QStringLiteral("italic"), region.italic);
    object.insert(QStringLiteral("serif"), region.serif);
    object.insert(QStringLiteral("angleDegrees"), region.angleDegrees);
    return object;
}

OcrTextRegion ocrRegionFromJson(const QJsonObject &object)
{
    OcrTextRegion region;
    region.bounds = rectFromJsonObject(object.value(QStringLiteral("bounds")).toObject());
    region.layoutBounds =
        rectFromJsonObject(object.value(QStringLiteral("layoutBounds")).toObject());
    region.text = object.value(QStringLiteral("text")).toString();
    region.confidence =
        static_cast<float>(object.value(QStringLiteral("confidence")).toDouble());
    region.lineCount = object.value(QStringLiteral("lineCount")).toInt();
    region.sourceGlyphHeight =
        object.value(QStringLiteral("sourceGlyphHeight")).toDouble();
    region.verticalText = object.value(QStringLiteral("verticalText")).toBool();
    region.bold = object.value(QStringLiteral("bold")).toBool();
    region.italic = object.value(QStringLiteral("italic")).toBool();
    region.serif = object.value(QStringLiteral("serif")).toBool();
    region.angleDegrees = object.value(QStringLiteral("angleDegrees")).toDouble();
    return region;
}

bool loadOcrRegionCacheFile(const QString &key, OcrBlockResult &result)
{
    QFile file(QDir(cacheRootDirectory())
                   .filePath(QStringLiteral("ocr_regions/%1.json").arg(key)));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return false;
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("schema")).toInt() != kOcrCacheSchemaVersion)
        return false;
    const QJsonArray regions = root.value(QStringLiteral("regions")).toArray();
    if (regions.isEmpty())
        return false;
    OcrBlockResult loaded;
    for (const QJsonValue &value : regions)
        loaded.regions.append(ocrRegionFromJson(value.toObject()));
    if (loaded.regions.isEmpty())
        return false;
    result = std::move(loaded);
    return true;
}

void saveOcrRegionCacheFile(const QString &key, const OcrBlockResult &result)
{
    if (result.regions.isEmpty())
        return;
    const QDir dir(QDir(cacheRootDirectory()).filePath(QStringLiteral("ocr_regions")));
    if (!dir.exists() && !QDir().mkpath(dir.absolutePath()))
        return;
    QJsonArray regions;
    for (const OcrTextRegion &region : result.regions)
        regions.append(ocrRegionToJson(region));
    QJsonObject root;
    root.insert(QStringLiteral("schema"), kOcrCacheSchemaVersion);
    root.insert(QStringLiteral("regions"), regions);
    QSaveFile file(dir.filePath(key + QStringLiteral(".json")));
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    file.commit();
}

bool loadOcrTextCacheFile(const QString &key, QString &text)
{
    QFile file(QDir(cacheRootDirectory())
                   .filePath(QStringLiteral("ocr_text/%1.json").arg(key)));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return false;
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("schema")).toInt() != kOcrCacheSchemaVersion)
        return false;
    const QString cachedText = root.value(QStringLiteral("text")).toString();
    if (cachedText.trimmed().isEmpty())
        return false;
    text = cachedText;
    return true;
}

void saveOcrTextCacheFile(const QString &key, const QString &text)
{
    if (text.trimmed().isEmpty())
        return;
    const QDir dir(QDir(cacheRootDirectory()).filePath(QStringLiteral("ocr_text")));
    if (!dir.exists() && !QDir().mkpath(dir.absolutePath()))
        return;
    QJsonObject root;
    root.insert(QStringLiteral("schema"), kOcrCacheSchemaVersion);
    root.insert(QStringLiteral("text"), text);
    QSaveFile file(dir.filePath(key + QStringLiteral(".json")));
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    file.commit();
}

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

// 去掉识别结果首尾的杂符号（如 "、* "、" >"），保留正常标点
QString trimOcrNoise(const QString &text)
{
    static const QRegularExpression leadingNoise(
        QStringLiteral("^[^\\p{L}\\p{N}]+"));
    static const QRegularExpression trailingNoise(
        QStringLiteral("[^\\p{L}\\p{N}。！？!?…]+$"));
    QString cleaned = text.trimmed();
    cleaned.remove(leadingNoise);
    cleaned.remove(trailingNoise);
    return cleaned;
}

// 统计原文文字字号（换算回原图像素）：竖排取每列宽度，横排取每行高度，返回中位数。
// 用于回贴时让译文大小贴近原文字号。
qreal measureSourceGlyphHeight(tesseract::ResultIterator *iterator, qreal scaleX,
                               qreal scaleY, bool vertical, int *lineCountOut = nullptr)
{
    if (!iterator)
        return 0.0;
    std::vector<qreal> sizes;
    const auto level = tesseract::PageIteratorLevel::RIL_TEXTLINE;
    iterator->Begin();
    do {
        if (iterator->Empty(level))
            continue;
        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
        if (!iterator->BoundingBox(level, &left, &top, &right, &bottom))
            continue;
        const qreal size = vertical ? (right - left) * scaleX : (bottom - top) * scaleY;
        if (size >= 3.0)
            sizes.push_back(size);
    } while (iterator->Next(level));
    if (sizes.empty())
        return 0.0;
    std::sort(sizes.begin(), sizes.end());
    if (lineCountOut)
        *lineCountOut = static_cast<int>(sizes.size());
    return sizes[sizes.size() / 2];
}

// 统计文字区域的背景主色：亮度直方图取峰值，再对峰值附近像素求平均色。
// 用于背景纯色化（OCR 预处理）与回贴时的文字底色。
QColor estimateRegionBackgroundColor(const QImage &image, const QRect &region,
                                     int *backgroundLuminance = nullptr)
{
    const QRect bounds = region.intersected(image.rect());
    if (bounds.isEmpty()) {
        if (backgroundLuminance)
            *backgroundLuminance = 255;
        return QColor(Qt::white);
    }
    const QImage sample = image.copy(bounds).convertToFormat(QImage::Format_RGB32);
    const int stride = qMax(1, qMin(sample.width(), sample.height()) / 160);
    std::vector<int> histogram(256, 0);
    for (int y = 0; y < sample.height(); y += stride) {
        const QRgb *line = reinterpret_cast<const QRgb *>(sample.constScanLine(y));
        for (int x = 0; x < sample.width(); x += stride)
            ++histogram[static_cast<size_t>(qGray(line[x]))];
    }
    int peak = 255;
    int peakCount = -1;
    for (int gray = 0; gray < 256; ++gray) {
        if (histogram[static_cast<size_t>(gray)] > peakCount) {
            peakCount = histogram[static_cast<size_t>(gray)];
            peak = gray;
        }
    }
    qint64 red = 0;
    qint64 green = 0;
    qint64 blue = 0;
    qint64 count = 0;
    for (int y = 0; y < sample.height(); y += stride) {
        const QRgb *line = reinterpret_cast<const QRgb *>(sample.constScanLine(y));
        for (int x = 0; x < sample.width(); x += stride) {
            const QRgb pixel = line[x];
            if (qAbs(qGray(pixel) - peak) <= 24) {
                red += qRed(pixel);
                green += qGreen(pixel);
                blue += qBlue(pixel);
                ++count;
            }
        }
    }
    if (backgroundLuminance)
        *backgroundLuminance = peak;
    if (count == 0)
        return QColor(peak, peak, peak);
    return QColor(static_cast<int>(red / count), static_cast<int>(green / count),
                  static_cast<int>(blue / count));
}

// 背景纯色化：把区域内的背景像素统一替换为统计出的纯色，保留文字墨迹。
// 对透明底、渐变底、网点底等背景更友好，便于 OCR 识别与后续回贴。
QImage normalizeRegionBackground(const QImage &region, QColor *backgroundOut = nullptr)
{
    if (region.isNull())
        return region;
    const QImage source = region.convertToFormat(QImage::Format_RGB32);
    int backgroundLuminance = 255;
    const QColor background =
        estimateRegionBackgroundColor(source, source.rect(), &backgroundLuminance);
    if (backgroundOut)
        *backgroundOut = background;
    QImage result = source.copy();
    const bool lightBackground = backgroundLuminance >= 128;
    for (int y = 0; y < result.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            const int luminance = qGray(line[x]);
            const bool isBackground = lightBackground
                                          ? luminance > backgroundLuminance - 64
                                          : luminance < backgroundLuminance + 64;
            if (isBackground)
                line[x] = background.rgb();
        }
    }
    return result;
}

// 使用体积适中的 NLLB-200 distilled 600M 翻译模型（1.3B 体积多 700MB+，不随包分发）
QString resolveTranslationModelDir(const QString &translationDir)
{
    return QDir(translationDir).filePath("nllb-200-distilled-600M-ct2-int8");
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

QString translationCacheKey(const QString &sourceLanguage,
                            const QString &targetLanguage,
                            const QString &sourceText)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData("translation-cache-v");
    hash.addData(QByteArray::number(kTranslationCacheSchemaVersion));
    hash.addData("|");
    hash.addData(sourceLanguage.toUtf8());
    hash.addData("|");
    hash.addData(targetLanguage.toUtf8());
    hash.addData("|");
    hash.addData(sourceText.toUtf8());
    return QString::fromLatin1(hash.result().toHex());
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

// 日文小字增强：把文字区域高质量放大 3 倍（字高约 14px → 40px，相当于 16pt 以上），
// 用平滑插值保持笔画边缘清晰。实测在此基础上再做硬二值化、加粗膨胀或 gamma 压暗都会
// 引入噪点或丢假名（如「失礼な」丢「な」），所以最终只保留高质量放大这一步。
// 调用前 crop 已做过背景纯色化（normalizeRegionBackground）。
QImage enlargeJapaneseForOcr(const QImage &crop)
{
    if (crop.isNull())
        return crop;
    const QImage gray = crop.convertToFormat(QImage::Format_Grayscale8);
    if (gray.isNull() || gray.width() < 2 || gray.height() < 2)
        return crop;
    const int scale = 3;
    QImage enlarged = gray.scaled(gray.width() * scale, gray.height() * scale,
                                  Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                          .convertToFormat(QImage::Format_Grayscale8);
    enlarged.setDevicePixelRatio(1.0);
    return enlarged;
}

// ---------------------------------------------------------------------------
// 纯 Qt 实现的图像基础操作：在未编译 OpenCV 的平台（如 Windows）上，
// 提供与 OpenCV 版一致的自适应二值化、形态学闭运算与连通域标记，
// 让漫画文字块/文字行检测在 Windows 上也能正常工作。
// ---------------------------------------------------------------------------

struct QtBinaryComponent
{
    QRect bounds;
    int area = 0;
};

QImage adaptiveThresholdInvertedQt(const QImage &gray, int blockSize, double c)
{
    const int width = gray.width();
    const int height = gray.height();
    const int radius = blockSize / 2;
    const double sigma = 0.3 * ((blockSize - 1) * 0.5 - 1.0) + 0.8;
    std::vector<float> kernel(static_cast<size_t>(blockSize));
    double sum = 0.0;
    for (int i = 0; i < blockSize; ++i) {
        const double x = i - radius;
        const double value = std::exp(-(x * x) / (2.0 * sigma * sigma));
        kernel[static_cast<size_t>(i)] = static_cast<float>(value);
        sum += value;
    }
    for (float &value : kernel)
        value = static_cast<float>(value / sum);

    // 水平方向高斯模糊
    std::vector<float> horizontal(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
        const uchar *line = gray.constScanLine(y);
        float *out = &horizontal[static_cast<size_t>(y) * width];
        for (int x = 0; x < width; ++x) {
            float acc = 0.0f;
            for (int k = 0; k < blockSize; ++k) {
                const int sx = std::clamp(x + k - radius, 0, width - 1);
                acc += kernel[static_cast<size_t>(k)] * line[sx];
            }
            out[x] = acc;
        }
    }

    // 垂直方向模糊并二值化（THRESH_BINARY_INV：暗于局部均值的像素置 255）
    QImage binary(width, height, QImage::Format_Grayscale8);
    for (int y = 0; y < height; ++y) {
        uchar *out = binary.scanLine(y);
        const uchar *src = gray.constScanLine(y);
        for (int x = 0; x < width; ++x) {
            float acc = 0.0f;
            for (int k = 0; k < blockSize; ++k) {
                const int sy = std::clamp(y + k - radius, 0, height - 1);
                acc += kernel[static_cast<size_t>(k)]
                       * horizontal[static_cast<size_t>(sy) * width + x];
            }
            out[x] = (src[x] > acc - c) ? 0 : 255;
        }
    }
    return binary;
}

QImage morphologyRectQt(const QImage &src, int kernelWidth, int kernelHeight, bool dilate)
{
    const int width = src.width();
    const int height = src.height();
    const int radiusX = kernelWidth / 2;
    const int radiusY = kernelHeight / 2;

    QImage horizontal(width, height, QImage::Format_Grayscale8);
    for (int y = 0; y < height; ++y) {
        const uchar *line = src.constScanLine(y);
        uchar *out = horizontal.scanLine(y);
        for (int x = 0; x < width; ++x) {
            uchar value = dilate ? 0 : 255;
            const int from = std::max(0, x - radiusX);
            const int to = std::min(width - 1, x + radiusX);
            for (int sx = from; sx <= to; ++sx) {
                if (dilate)
                    value = std::max(value, line[sx]);
                else
                    value = std::min(value, line[sx]);
            }
            out[x] = value;
        }
    }

    QImage output(width, height, QImage::Format_Grayscale8);
    for (int y = 0; y < height; ++y) {
        uchar *out = output.scanLine(y);
        const int from = std::max(0, y - radiusY);
        const int to = std::min(height - 1, y + radiusY);
        for (int x = 0; x < width; ++x) {
            uchar value = dilate ? 0 : 255;
            for (int sy = from; sy <= to; ++sy) {
                const uchar pixel = horizontal.constScanLine(sy)[x];
                if (dilate)
                    value = std::max(value, pixel);
                else
                    value = std::min(value, pixel);
            }
            out[x] = value;
        }
    }
    return output;
}

QImage morphologyCloseRectQt(const QImage &src, int kernelWidth, int kernelHeight)
{
    return morphologyRectQt(morphologyRectQt(src, kernelWidth, kernelHeight, true),
                            kernelWidth, kernelHeight, false);
}

QVector<QtBinaryComponent> connectedComponents8Qt(const QImage &binary)
{
    const int width = binary.width();
    const int height = binary.height();
    std::vector<uchar> visited(static_cast<size_t>(width) * height, 0);
    QVector<QtBinaryComponent> components;
    std::vector<int> stack;
    for (int y = 0; y < height; ++y) {
        const uchar *line = binary.constScanLine(y);
        for (int x = 0; x < width; ++x) {
            const size_t startIndex = static_cast<size_t>(y) * width + x;
            if (line[x] == 0 || visited[startIndex])
                continue;

            int minX = x;
            int maxX = x;
            int minY = y;
            int maxY = y;
            int area = 0;
            stack.clear();
            stack.push_back(static_cast<int>(startIndex));
            visited[startIndex] = 1;
            while (!stack.empty()) {
                const int current = stack.back();
                stack.pop_back();
                const int cx = current % width;
                const int cy = current / width;
                ++area;
                minX = std::min(minX, cx);
                maxX = std::max(maxX, cx);
                minY = std::min(minY, cy);
                maxY = std::max(maxY, cy);
                for (int dy = -1; dy <= 1; ++dy) {
                    const int ny = cy + dy;
                    if (ny < 0 || ny >= height)
                        continue;
                    const uchar *neighborLine = binary.constScanLine(ny);
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int nx = cx + dx;
                        if (nx < 0 || nx >= width)
                            continue;
                        const size_t neighborIndex = static_cast<size_t>(ny) * width + nx;
                        if (neighborLine[nx] != 0 && !visited[neighborIndex]) {
                            visited[neighborIndex] = 1;
                            stack.push_back(static_cast<int>(neighborIndex));
                        }
                    }
                }
            }
            components.append({QRect(minX, minY, maxX - minX + 1, maxY - minY + 1), area});
        }
    }
    return components;
}

QVector<QRect> detectTextBlocksWithOpenCv(const QImage &image,
                                         QStringList *diagnostics)
{
    QVector<QRect> regions;
    const QImage grayImage = image.convertToFormat(QImage::Format_Grayscale8);
    if (grayImage.isNull())
        return regions;

    const int blockSize = qMin(41, qMax(21, (qMin(grayImage.width(), grayImage.height()) / 8) | 1));
    int kernelSize = qBound(9, qRound(qMax(grayImage.width(), grayImage.height()) / 96.0), 25);
    if (kernelSize % 2 == 0)
        ++kernelSize;
    const int minimumArea = qMax(160, kernelSize * kernelSize / 2);

#ifdef OCR_HAVE_OPENCV
    cv::Mat gray(grayImage.height(), grayImage.width(), CV_8UC1,
                 const_cast<uchar *>(grayImage.constBits()),
                 grayImage.bytesPerLine());
    cv::Mat binary;
    cv::adaptiveThreshold(gray, binary, 255, cv::ADAPTIVE_THRESH_GAUSSIAN_C,
                          cv::THRESH_BINARY_INV, blockSize, 12);

    const cv::Mat kernel = cv::getStructuringElement(
        cv::MORPH_RECT, cv::Size(kernelSize, kernelSize));
    cv::Mat joined;
    cv::morphologyEx(binary, joined, cv::MORPH_CLOSE, kernel);

    cv::Mat labels;
    cv::Mat statistics;
    cv::Mat centroids;
    const int componentCount = cv::connectedComponentsWithStats(
        joined, labels, statistics, centroids, 8, CV_32S);
    for (int component = 1; component < componentCount; ++component) {
        const int x = statistics.at<int>(component, cv::CC_STAT_LEFT);
        const int y = statistics.at<int>(component, cv::CC_STAT_TOP);
        const int width = statistics.at<int>(component, cv::CC_STAT_WIDTH);
        const int height = statistics.at<int>(component, cv::CC_STAT_HEIGHT);
        const int area = statistics.at<int>(component, cv::CC_STAT_AREA);
        const qreal aspect = static_cast<qreal>(width) / qMax(1, height);
        if (area < minimumArea || width < 12 || height < 16
            || width > grayImage.width() * 0.95 || height > grayImage.height() * 0.45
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
#else
    const QImage binary = adaptiveThresholdInvertedQt(grayImage, blockSize, 12);
    const QImage joined = morphologyCloseRectQt(binary, kernelSize, kernelSize);
    const QVector<QtBinaryComponent> components = connectedComponents8Qt(joined);
    for (const QtBinaryComponent &component : components) {
        const QRect &bounds = component.bounds;
        const qreal aspect = static_cast<qreal>(bounds.width()) / qMax(1, bounds.height());
        if (component.area < minimumArea || bounds.width() < 12 || bounds.height() < 16
            || bounds.width() > grayImage.width() * 0.95
            || bounds.height() > grayImage.height() * 0.45
            || (aspect > 0.8 && aspect < 1.25)) {
            continue;
        }
        regions.append(bounds);
        if (diagnostics) {
            diagnostics->append(QStringLiteral(
                "OpenCV candidate: bounds=%1,%2,%3,%4")
                                    .arg(bounds.x()).arg(bounds.y())
                                    .arg(bounds.width()).arg(bounds.height()));
        }
    }
#endif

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
    return regions;
}

// 估算整页字形高度中位数（原始像素），用于判断图片分辨率是否偏小、需要先放大
qreal estimateMedianGlyphHeight(const QImage &image)
{
    const QImage gray = image.convertToFormat(QImage::Format_Grayscale8);
    if (gray.isNull())
        return 0.0;
    const QImage binary = adaptiveThresholdInvertedQt(gray, 25, 10);
    const QVector<QtBinaryComponent> components = connectedComponents8Qt(binary);
    std::vector<int> heights;
    for (const QtBinaryComponent &component : components) {
        const QRect &bounds = component.bounds;
        if (component.area < 6 || bounds.height() < 4 || bounds.width() < 2)
            continue;
        if (bounds.height() > bounds.width() * 3.5
            || bounds.width() > bounds.height() * 3.5) {
            continue;
        }
        heights.push_back(bounds.height());
    }
    if (heights.empty())
        return 0.0;
    std::sort(heights.begin(), heights.end());
    return heights[heights.size() / 2];
}

// 版面风格分析：判断图片是「纯色背景上的纯文字」（网页/文档截图）还是「带图案的漫画画面」，
// 并估计文字清晰度。纯文字页面直接整页 OCR，不做气泡/块检测和背景归一化，避免预处理干扰；
// 带图案的画面继续走气泡检测 + 背景擦除流程。
struct PageStyleAnalysis
{
    bool plainTextOnSolidBackground = false;
    bool sharpText = true;
    qreal backgroundFraction = 0.0;
    qreal midtoneFraction = 0.0;
    qreal colorfulness = 0.0;
    int backgroundLuminance = 255;
};

PageStyleAnalysis analyzePageStyle(const QImage &image)
{
    PageStyleAnalysis analysis;
    if (image.isNull())
        return analysis;
    const QImage sample = image.convertToFormat(QImage::Format_RGB32);
    const int stride = qMax(1, qMax(sample.width(), sample.height()) / 400);
    std::vector<qint64> histogram(256, 0);
    qint64 total = 0;
    qint64 colorSum = 0;
    for (int y = 0; y < sample.height(); y += stride) {
        const QRgb *line = reinterpret_cast<const QRgb *>(sample.constScanLine(y));
        for (int x = 0; x < sample.width(); x += stride) {
            const QRgb pixel = line[x];
            ++histogram[static_cast<size_t>(qGray(pixel))];
            colorSum += qMax(qRed(pixel), qMax(qGreen(pixel), qBlue(pixel)))
                        - qMin(qRed(pixel), qMin(qGreen(pixel), qBlue(pixel)));
            ++total;
        }
    }
    if (total <= 0)
        return analysis;

    int peak = 255;
    qint64 peakCount = -1;
    for (int gray = 0; gray < 256; ++gray) {
        if (histogram[static_cast<size_t>(gray)] > peakCount) {
            peakCount = histogram[static_cast<size_t>(gray)];
            peak = gray;
        }
    }

    const bool darkBackground = peak < 128;
    qint64 backgroundCount = 0;
    qint64 inkCount = 0;
    qint64 midtoneCount = 0;
    for (int gray = 0; gray < 256; ++gray) {
        const qint64 count = histogram[static_cast<size_t>(gray)];
        if (qAbs(gray - peak) <= 24)
            backgroundCount += count;
        if (darkBackground ? gray >= peak + 80 : gray <= peak - 80)
            inkCount += count;
        if (darkBackground ? (gray > peak + 20 && gray <= peak + 60)
                           : (gray >= peak - 60 && gray < peak - 20)) {
            midtoneCount += count;
        }
    }

    analysis.backgroundLuminance = peak;
    analysis.backgroundFraction = static_cast<qreal>(backgroundCount) / total;
    analysis.midtoneFraction = static_cast<qreal>(midtoneCount) / total;
    analysis.colorfulness = static_cast<qreal>(colorSum) / total;
    const qreal inkFraction = static_cast<qreal>(inkCount) / total;
    // 纯文字截图：单一背景色占画面绝大部分，墨迹高对比，几乎没有中间调与彩色图案
    analysis.plainTextOnSolidBackground =
        analysis.backgroundFraction >= 0.85
        && inkFraction >= 0.004 && inkFraction <= 0.30
        && analysis.midtoneFraction <= 0.045
        && analysis.colorfulness <= 30.0;
    // 清晰度：抗锯齿/模糊产生的中间调像素相对墨迹越少，文字越清晰
    analysis.sharpText =
        inkCount > 0 && static_cast<qreal>(midtoneCount) <= inkCount * 0.6;
    return analysis;
}

// 竖排日文文字块检测（纯 Qt）：先找单个字形大小的连通域，再按列、按块聚合，
// 避免大核形态学闭运算把文字和周围漫画画面粘连成整块而漏检。
QVector<QRect> detectVerticalTextBlocksQt(const QImage &image,
                                          QStringList *diagnostics)
{
    QVector<QRect> blocks;
    const QImage grayImage = image.convertToFormat(QImage::Format_Grayscale8);
    if (grayImage.isNull())
        return blocks;
    const int width = grayImage.width();
    const int height = grayImage.height();

    const QImage binary = adaptiveThresholdInvertedQt(grayImage, 25, 10);
    const QVector<QtBinaryComponent> components = connectedComponents8Qt(binary);

    struct Glyph
    {
        QRect bounds;
    };
    QVector<Glyph> glyphs;
    const int maxGlyphHeight = qMax(24, qRound(height * 0.12));
    const int maxGlyphWidth = qMax(24, qRound(width * 0.12));
    for (const QtBinaryComponent &component : components) {
        const QRect &bounds = component.bounds;
        if (component.area < 12 || bounds.height() < 8 || bounds.height() > maxGlyphHeight
            || bounds.width() < 4 || bounds.width() > maxGlyphWidth) {
            continue;
        }
        if (bounds.height() > bounds.width() * 3.5
            || bounds.width() > bounds.height() * 3.5) {
            continue;
        }
        glyphs.append({bounds});
    }

    // 大字旁边的小字（假名注音、小号拟声词等）会干扰竖排块检测和 OCR：
    // 以整页字形高度中位数为基准，丢弃明显偏小的字形，只保留大字参与检测
    if (glyphs.size() >= 3) {
        std::vector<int> glyphHeights;
        glyphHeights.reserve(static_cast<size_t>(glyphs.size()));
        for (const Glyph &glyph : glyphs)
            glyphHeights.push_back(glyph.bounds.height());
        std::sort(glyphHeights.begin(), glyphHeights.end());
        const int medianGlyphHeight =
            glyphHeights[static_cast<size_t>(glyphHeights.size() / 2)];
        const int minimumGlyphHeight = qMax(8, qRound(medianGlyphHeight * 0.62));
        QVector<Glyph> largeGlyphs;
        largeGlyphs.reserve(glyphs.size());
        for (const Glyph &glyph : glyphs) {
            if (glyph.bounds.height() >= minimumGlyphHeight)
                largeGlyphs.append(glyph);
        }
        if (!largeGlyphs.isEmpty()) {
            if (diagnostics) {
                diagnostics->append(QStringLiteral(
                    "Vertical glyph size filter: medianHeight=%1 kept=%2/%3")
                                        .arg(medianGlyphHeight)
                                        .arg(largeGlyphs.size())
                                        .arg(glyphs.size()));
            }
            glyphs = largeGlyphs;
        }
    }

    struct Column
    {
        qreal centerX = 0.0;
        int top = 0;
        int bottom = 0;
        int left = 0;
        int right = 0;
        int count = 0;
    };
    std::sort(glyphs.begin(), glyphs.end(), [](const Glyph &first, const Glyph &second) {
        const qreal firstX = first.bounds.center().x();
        const qreal secondX = second.bounds.center().x();
        if (firstX != secondX)
            return firstX < secondX;
        return first.bounds.top() < second.bounds.top();
    });
    QVector<Column> columns;
    for (const Glyph &glyph : glyphs) {
        const QRect &bounds = glyph.bounds;
        const qreal centerX = bounds.center().x();
        int bestColumn = -1;
        qreal bestDistance = std::numeric_limits<qreal>::max();
        for (int i = 0; i < columns.size(); ++i) {
            const Column &column = columns[i];
            const int gap = qMax(0, qMax(column.top, bounds.top())
                                        - qMin(column.bottom, bounds.bottom()) - 1);
            const int columnWidth = column.right - column.left + 1;
            if (qAbs(centerX - column.centerX) <= qMax(5, qRound(columnWidth * 0.75))
                && gap <= qMax(8, qRound(bounds.height() * 0.9))) {
                const qreal distance = gap + qAbs(centerX - column.centerX);
                if (distance < bestDistance) {
                    bestDistance = distance;
                    bestColumn = i;
                }
            }
        }
        if (bestColumn < 0) {
            columns.append({centerX, bounds.top(), bounds.bottom(),
                            bounds.left(), bounds.right(), 1});
        } else {
            Column &column = columns[bestColumn];
            column.centerX = (column.centerX * column.count + centerX) / (column.count + 1);
            column.top = qMin(column.top, bounds.top());
            column.bottom = qMax(column.bottom, bounds.bottom());
            column.left = qMin(column.left, bounds.left());
            column.right = qMax(column.right, bounds.right());
            ++column.count;
        }
    }

    struct ColumnBounds
    {
        QRect bounds;
        int glyphCount = 0;
    };
    QVector<ColumnBounds> goodColumns;
    for (const Column &column : columns) {
        const int columnWidth = column.right - column.left + 1;
        const int columnHeight = column.bottom - column.top + 1;
        if (columnHeight < 20 || columnWidth > width * 0.15)
            continue;
        if (column.count < 2 && columnHeight < 25)
            continue;
        goodColumns.append({QRect(column.left, column.top, columnWidth, columnHeight),
                            column.count});
    }

    struct Block
    {
        QRect bounds;
        int glyphCount = 0;
    };
    QVector<Block> rawBlocks;
    std::sort(goodColumns.begin(), goodColumns.end(),
              [](const ColumnBounds &first, const ColumnBounds &second) {
        if (first.bounds.left() != second.bounds.left())
            return first.bounds.left() < second.bounds.left();
        return first.bounds.top() < second.bounds.top();
    });
    for (const ColumnBounds &column : goodColumns) {
        const QRect &col = column.bounds;
        bool placed = false;
        for (Block &block : rawBlocks) {
            const QRect &existing = block.bounds;
            const int horizontalGap = qMax(
                0, qMax(col.left(), existing.left())
                       - qMin(col.right(), existing.right()) - 1);
            const int verticalGap = qMax(
                0, qMax(col.top(), existing.top())
                       - qMin(col.bottom(), existing.bottom()) - 1);
            const int verticalOverlap = qMax(
                0, qMin(col.bottom(), existing.bottom())
                       - qMax(col.top(), existing.top()) + 1);
            if (horizontalGap <= qMax(10, col.width())
                && (verticalOverlap >= 0.25 * qMin(col.height(), existing.height())
                    || verticalGap <= qMax(10, col.width()))) {
                block.bounds = block.bounds.united(col);
                block.glyphCount += column.glyphCount;
                placed = true;
                break;
            }
        }
        if (!placed)
            rawBlocks.append({col, column.glyphCount});
    }

    for (const Block &block : rawBlocks) {
        const QRect &bounds = block.bounds;
        if (bounds.width() > width * 0.35 || bounds.height() > height * 0.6)
            continue;
        if (block.glyphCount < 2 && bounds.height() < 30)
            continue;
        if (bounds.height() < bounds.width() * 0.8)
            continue;
        blocks.append(bounds);
        if (diagnostics) {
            diagnostics->append(QStringLiteral(
                "Vertical text candidate: bounds=%1,%2,%3,%4 glyphs=%5")
                                    .arg(bounds.x()).arg(bounds.y())
                                    .arg(bounds.width()).arg(bounds.height())
                                    .arg(block.glyphCount));
        }
    }

    std::sort(blocks.begin(), blocks.end(), [](const QRect &first, const QRect &second) {
        if (qAbs(first.top() - second.top()) > qMin(first.height(), second.height()) / 2)
            return first.top() < second.top();
        return first.left() > second.left();
    });
    return blocks;
}

// 检测漫画气泡（纯 Qt）：气泡是由深色轮廓线围住的亮色区域，内部只有深色文字笔画。
// 先把深色轮廓膨胀 2 像素封闭小缺口，再取亮色连通域，最后用“小字形笔画占比”剔除白底画面误检。
// 以整个气泡为识别单元，保证一个气泡只输出一段文字，避免同一气泡内多列/多行文字被拆成多段。
QVector<QRect> detectTextBubblesQt(const QImage &image, QStringList *diagnostics,
                                   bool repairGaps)
{
    QVector<QRect> bubbles;
    const QImage gray = image.convertToFormat(QImage::Format_Grayscale8);
    if (gray.isNull())
        return bubbles;
    const int width = gray.width();
    const int height = gray.height();
    if (width < 32 || height < 32)
        return bubbles;
    const qsizetype pixelCount = static_cast<qsizetype>(width) * height;
    const int brightThreshold = repairGaps ? 195 : 205;

    // 1. repairGaps 模式：自适应阈值提取深色轮廓/笔画作为屏障并膨胀 1 像素，
    //    用于找回轮廓有小缺口、亮色区域与背景连通的气泡；精确模式不做屏障，避免密集文字列把气泡切碎。
    std::vector<uchar> blocked(static_cast<size_t>(pixelCount), 0);
    if (repairGaps) {
        const QImage inkImage = adaptiveThresholdInvertedQt(gray, 25, 10);
        std::vector<uchar> barrier(static_cast<size_t>(pixelCount), 0);
        for (int y = 0; y < height; ++y) {
            const uchar *line = inkImage.constScanLine(y);
            uchar *out = barrier.data() + static_cast<size_t>(y) * width;
            for (int x = 0; x < width; ++x)
                out[x] = line[x] > 0 ? 1 : 0;
        }
        const int barrierRadius = 1;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                if (!barrier[static_cast<size_t>(y) * width + x])
                    continue;
                const int top = qMax(0, y - barrierRadius);
                const int bottom = qMin(height - 1, y + barrierRadius);
                const int left = qMax(0, x - barrierRadius);
                const int right = qMin(width - 1, x + barrierRadius);
                for (int yy = top; yy <= bottom; ++yy) {
                    uchar *out = blocked.data() + static_cast<size_t>(yy) * width;
                    for (int xx = left; xx <= right; ++xx)
                        out[xx] = 1;
                }
            }
        }
    }

    // 2. 亮色且未被屏障覆盖的像素作为候选气泡内部
    std::vector<uchar> freePixel(static_cast<size_t>(pixelCount), 0);
    for (int y = 0; y < height; ++y) {
        const uchar *line = gray.constScanLine(y);
        const uchar *blockedLine = blocked.data() + static_cast<size_t>(y) * width;
        uchar *out = freePixel.data() + static_cast<size_t>(y) * width;
        for (int x = 0; x < width; ++x)
            out[x] = (!blockedLine[x] && line[x] >= brightThreshold) ? 1 : 0;
    }

    std::vector<int> labels(static_cast<size_t>(pixelCount), 0);
    std::vector<int> pending;
    pending.reserve(static_cast<size_t>(pixelCount / 8));
    int nextLabel = 0;
    const qint64 minArea = qMax<qint64>(300, pixelCount / 1200);

    for (int y = 1; y < height - 1; ++y) {
        for (int x = 1; x < width - 1; ++x) {
            const int start = y * width + x;
            if (!freePixel[static_cast<size_t>(start)]
                || labels[static_cast<size_t>(start)] != 0) {
                continue;
            }
            ++nextLabel;
            pending.clear();
            pending.push_back(start);
            labels[static_cast<size_t>(start)] = nextLabel;
            int minX = x;
            int maxX = x;
            int minY = y;
            int maxY = y;
            qint64 area = 0;
            for (size_t cursor = 0; cursor < pending.size(); ++cursor) {
                const int index = pending[cursor];
                const int cx = index % width;
                const int cy = index / width;
                ++area;
                minX = qMin(minX, cx);
                maxX = qMax(maxX, cx);
                minY = qMin(minY, cy);
                maxY = qMax(maxY, cy);
                const int neighborIndices[4] = {
                    cx > 0 ? index - 1 : -1,
                    cx < width - 1 ? index + 1 : -1,
                    cy > 0 ? index - width : -1,
                    cy < height - 1 ? index + width : -1};
                for (const int neighbor : neighborIndices) {
                    if (neighbor < 0 || !freePixel[static_cast<size_t>(neighbor)]
                        || labels[static_cast<size_t>(neighbor)] != 0) {
                        continue;
                    }
                    labels[static_cast<size_t>(neighbor)] = nextLabel;
                    pending.push_back(neighbor);
                }
            }
            if (area < minArea)
                continue;
            const int bw = maxX - minX + 1;
            const int bh = maxY - minY + 1;
            if (bw < 20 || bh < 20)
                continue;
            if (bw > width * 0.75 || bh > height * 0.85)
                continue;
            if (minX <= 1 || minY <= 1 || maxX >= width - 2 || maxY >= height - 2)
                continue;
            const qint64 boxArea = static_cast<qint64>(bw) * bh;
            if (area * 100 < boxArea * 30)
                continue;

            // 3. 分析框内深色笔画：文字气泡应由多个小字形组成，而不是长线条画面
            std::vector<uchar> ink(static_cast<size_t>(boxArea), 0);
            qint64 inkPixels = 0;
            for (int yy = minY; yy <= maxY; ++yy) {
                const uchar *line = gray.constScanLine(yy);
                uchar *out = ink.data() + static_cast<size_t>(yy - minY) * bw;
                for (int xx = minX; xx <= maxX; ++xx) {
                    if (line[xx] < 140) {
                        out[xx - minX] = 1;
                        ++inkPixels;
                    }
                }
            }
            if (inkPixels < 40 || inkPixels * 100 > boxArea * 30)
                continue;

            std::vector<uchar> visited(static_cast<size_t>(boxArea), 0);
            std::vector<int> inkPending;
            qint64 glyphPixels = 0;
            int glyphComponents = 0;
            const int maxGlyphWidth = qMax(14, qRound(bw * 0.4));
            const int maxGlyphHeight = qMax(14, qRound(bh * 0.4));
            for (int iy = 0; iy < bh; ++iy) {
                for (int ix = 0; ix < bw; ++ix) {
                    const int startInk = iy * bw + ix;
                    if (!ink[static_cast<size_t>(startInk)]
                        || visited[static_cast<size_t>(startInk)]) {
                        continue;
                    }
                    visited[static_cast<size_t>(startInk)] = 1;
                    inkPending.clear();
                    inkPending.push_back(startInk);
                    int cMinX = ix;
                    int cMaxX = ix;
                    int cMinY = iy;
                    int cMaxY = iy;
                    qint64 cArea = 0;
                    for (size_t cursor = 0; cursor < inkPending.size(); ++cursor) {
                        const int index = inkPending[cursor];
                        const int cx = index % bw;
                        const int cy = index / bw;
                        ++cArea;
                        cMinX = qMin(cMinX, cx);
                        cMaxX = qMax(cMaxX, cx);
                        cMinY = qMin(cMinY, cy);
                        cMaxY = qMax(cMaxY, cy);
                        for (int oy = -1; oy <= 1; ++oy) {
                            const int ny = cy + oy;
                            if (ny < 0 || ny >= bh)
                                continue;
                            for (int ox = -1; ox <= 1; ++ox) {
                                const int nx = cx + ox;
                                if (nx < 0 || nx >= bw)
                                    continue;
                                const int neighbor = ny * bw + nx;
                                if (!ink[static_cast<size_t>(neighbor)]
                                    || visited[static_cast<size_t>(neighbor)]) {
                                    continue;
                                }
                                visited[static_cast<size_t>(neighbor)] = 1;
                                inkPending.push_back(neighbor);
                            }
                        }
                    }
                    const int cw = cMaxX - cMinX + 1;
                    const int ch = cMaxY - cMinY + 1;
                    if (cArea >= 5 && cw <= maxGlyphWidth && ch <= maxGlyphHeight
                        && cw <= ch * 4 && ch <= cw * 4) {
                        ++glyphComponents;
                        glyphPixels += cArea;
                    }
                }
            }
            if (glyphComponents < 2)
                continue;
            if (glyphPixels * 100 < inkPixels * 55)
                continue;

            const int expansion = repairGaps ? 2 : 0;
            const QRect bounds = QRect(minX, minY, bw, bh)
                                     .adjusted(-expansion, -expansion,
                                               expansion, expansion)
                                     .intersected(image.rect());
            bubbles.append(bounds);
            if (diagnostics) {
                diagnostics->append(QStringLiteral(
                    "Text bubble candidate: bounds=%1,%2,%3,%4 glyphs=%5")
                                        .arg(bounds.x()).arg(bounds.y())
                                        .arg(bounds.width()).arg(bounds.height())
                                        .arg(glyphComponents));
            }
        }
    }

    std::sort(bubbles.begin(), bubbles.end(), [](const QRect &first, const QRect &second) {
        if (qAbs(first.top() - second.top()) > qMin(first.height(), second.height()) / 2)
            return first.top() < second.top();
        return first.left() > second.left();
    });
    return bubbles;
}

QVector<QRect> detectTextLinesWithOpenCv(const QImage &image,
                                         QStringList *diagnostics)
{
    QVector<QRect> lines;
    const QImage grayImage = image.convertToFormat(QImage::Format_Grayscale8);
    if (grayImage.isNull())
        return lines;

    int blockSize = qBound(15, (qMin(grayImage.width(), grayImage.height()) / 24) | 1, 41);
    if (blockSize % 2 == 0)
        ++blockSize;

    struct Component
    {
        QRect bounds;
    };
    QVector<Component> components;
    const int minimumArea = 4;
    const int maximumComponentWidth = qMax(35, qRound(grayImage.width() * 0.23));
    const int maximumComponentHeight = qMax(18, qRound(grayImage.height() * 0.04));

#ifdef OCR_HAVE_OPENCV
    cv::Mat gray(grayImage.height(), grayImage.width(), CV_8UC1,
                 const_cast<uchar *>(grayImage.constBits()),
                 grayImage.bytesPerLine());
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
#else
    const QImage binary = adaptiveThresholdInvertedQt(grayImage, blockSize, 5);
    const QImage closed = morphologyCloseRectQt(binary, 3, 1);
    const QVector<QtBinaryComponent> rawComponents = connectedComponents8Qt(closed);
    for (const QtBinaryComponent &component : rawComponents) {
        const QRect &bounds = component.bounds;
        if (component.area < minimumArea || bounds.width() < 2 || bounds.height() < 3
            || bounds.width() > maximumComponentWidth
            || bounds.height() > maximumComponentHeight
            || bounds.height() > bounds.width() * 2) {
            continue;
        }
        components.append({bounds});
    }
#endif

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
            // 容差参考行高与字形高中的较大值：小笔画（如「こ」的上下两横）也能并入所在行，
            // 否则会被拆成多条假文字行导致标题/正文识别残缺
            const qreal referenceHeight =
                qMax(line.meanHeight, static_cast<qreal>(word.height()));
            const qreal centerTolerance = qMax(4.0, referenceHeight * 0.5);
            if (centerDistance > centerTolerance
                || horizontalGap > qMax(28.0, referenceHeight * 2.5)) {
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

    // 合并同一行内被拆开的片段：小字形（「、」「ゃ」等）中心偏低、排序靠后，
    // 先到的左右片段间距超过阈值会各自成行，这里按垂直中心接近 + 水平间距再合并一次
    bool linesMerged = true;
    while (linesMerged) {
        linesMerged = false;
        for (int i = 0; i < textLines.size() && !linesMerged; ++i) {
            for (int j = i + 1; j < textLines.size(); ++j) {
                const QRect &firstBounds = textLines[i].bounds;
                const QRect &secondBounds = textLines[j].bounds;
                const int horizontalGap = qMax(
                    0, qMax(firstBounds.left(), secondBounds.left())
                           - qMin(firstBounds.right(), secondBounds.right()) - 1);
                const qreal centerDistance =
                    qAbs(textLines[i].centerY - textLines[j].centerY);
                const qreal referenceHeight =
                    qMax(textLines[i].meanHeight, textLines[j].meanHeight);
                if (centerDistance > qMax(4.0, referenceHeight * 0.5)
                    || horizontalGap > qMax(28.0, referenceHeight * 2.5)) {
                    continue;
                }
                TextLineCandidate &first = textLines[i];
                const TextLineCandidate &second = textLines[j];
                const int total = first.componentCount + second.componentCount;
                first.bounds = first.bounds.united(second.bounds);
                first.centerY =
                    (first.centerY * first.componentCount
                     + second.centerY * second.componentCount)
                    / total;
                first.meanHeight =
                    (first.meanHeight * first.componentCount
                     + second.meanHeight * second.componentCount)
                    / total;
                first.componentCount = total;
                textLines.removeAt(j);
                linesMerged = true;
                break;
            }
        }
    }

    for (const TextLineCandidate &candidate : textLines) {
        const QRect &line = candidate.bounds;
        // 放宽行长/行高上限：网页/文档截图里的整行正文通常占画面 60%~95% 宽，
        // 旧的 0.4 宽限制会把整段正文全部丢弃
        if (line.width() < 15 || line.height() < 5
            || line.width() > image.width() * 0.98
            || line.height() > image.height() * 0.15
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
        3, qRound(qMax(source.width(), source.height()) * 2.5 / 512.0), 10);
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
    // 从程序所在目录读取保存的语言设置（避免从不同工作目录启动时读不到而回退为英文）
    QFile file(QDir(QCoreApplication::applicationDirPath()).filePath("language_settings.txt"));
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
    
    // 初始化长宽：读取当前屏幕可用区域自适应，避免小屏（如 1024x768）窗口超出屏幕
    QRect availableGeometry(0, 0, 1600, 720);
    if (QScreen *screen = QGuiApplication::primaryScreen())
        availableGeometry = screen->availableGeometry();
    int miderlonger = qMin(1600, qMax(800, availableGeometry.width() - 40));
    int miderwider = qMin(720, qMax(560, availableGeometry.height() - 90));
    // 设置标题
    setWindowTitle("图像文字转换器");
    setWindowIcon(QIcon(":/new/prefix1/FlatUiPicture.ico"));

    QMainWindow::resize(miderlonger, miderwider);
    move(availableGeometry.x() + qMax(0, (availableGeometry.width() - miderlonger) / 2),
         availableGeometry.y() + qMax(0, (availableGeometry.height() - miderwider) / 2));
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
    ui->set->setToolTip("设置：选择识别语言、查看接口说明、打开使用帮助");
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
        customImage->applySharpenedImage(processed);
        showFloatingMessage("已轻度锐化图片，可撤销", 2000);
    });
    ui->set->setGeometry(viewWidth-40,0,viewWidth,40);

    ui->ai_image->setToolTip("AI 生图：打开文生图窗口，生成图片并替换画布");
    ui->ai_image->setStyleSheet("QPushButton { background-color:white; }");
    connect(ui->ai_image, &QPushButton::clicked, this, &MainWindow::openAiImageDialog);

    // 批量图片翻译回贴控件：加入 groupBox_3 的水平布局，位于 2×2 网格右侧。
    m_batchTranslateWidget = new BatchImageTranslateWidget(this, ui->groupBox_3);
    m_batchTranslateWidget->setFixedSize(214, 82);
    if (auto *groupBox3Layout = qobject_cast<QHBoxLayout *>(ui->groupBox_3->layout())) {
        groupBox3Layout->addWidget(m_batchTranslateWidget, 0, Qt::AlignTop);
    }

    // 文字工具：加在左侧图像工具列顶部，并把原功能按钮网格下移让出空间。
    // 文字工具：放在图片工具列顶部的一个三层控件（第一层标题按钮、第二层字体、第三层文字属性）。
    // 先把原图片工具网格整体下移，与文字工具之间留出间隔。
    ui->groupBox_2->setGeometry(0, 0, 221, 250);
    ui->gridLayoutWidget_2->move(10, 112);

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
    textPanelLayout->setSpacing(1);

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
    propsRow->addWidget(m_textBoldCheck, 1);
    textPanelLayout->addLayout(propsRow);

    // 斜体 / 下划线单独放第三行，避免文字工具面板过挤被裁切。
    auto *styleRow = new QHBoxLayout;
    styleRow->setSpacing(4);
    m_textItalicCheck = new QCheckBox(QStringLiteral("斜体"), m_textPanel);
    m_textUnderlineCheck = new QCheckBox(QStringLiteral("下划线"), m_textPanel);
    styleRow->addWidget(m_textItalicCheck, 1);
    styleRow->addWidget(m_textUnderlineCheck, 1);
    textPanelLayout->addLayout(styleRow);

    m_textPanel->setGeometry(10, 32, 201, 74);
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

    // 延迟时间与截图方式各自独立分组，互不冲突
    QButtonGroup *delayGroup = new QButtonGroup(this);
    delayGroup->addButton(ui->zero);
    delayGroup->addButton(ui->three);
    delayGroup->addButton(ui->five);

    QButtonGroup *shotModeGroup = new QButtonGroup(this);
    shotModeGroup->addButton(ui->areaShot);
    shotModeGroup->addButton(ui->windowShot);

    // 默认：0 秒延迟 + 区域截图
    ui->zero->setChecked(true);
    ui->areaShot->setChecked(true);

    connect(ui->screenshot, &QPushButton::clicked, this, [this]() {
        int delay = 0; // 默认延迟 0 秒
        if (ui->three->isChecked()) {
            delay = 3000; // 3 秒延迟
        } else if (ui->five->isChecked()) {
            delay = 5000; // 5 秒延迟
        }

        const bool windowShot = ui->windowShot->isChecked();

        // 设置延迟
        QTimer::singleShot(delay, this, [this, windowShot]() {
            if (windowShot) {
                this->screenshotTool->startWindowScreenshot(); // 窗口截图
            } else {
                this->screenshotTool->startScreenshot(); // 区域截图
            }
        });
    });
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
            } else {
            }
        }
    });

    connect(this->copy, &QPushButton::clicked, [this]() {
        QClipboard *clipboard = QApplication::clipboard();
        clipboard->setText(this->text->toPlainText()); // 将 text 的内容复制到剪切板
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
        // 全部区域都已翻译过：直接复用缓存结果，无需启动翻译 worker
        if (fillRegionTranslationsFromCache()) {
            if (m_translationCacheDirty)
                saveTranslationCache();
            if (m_pageTranslationTextOnly) {
                buildTranslationTextReport();
                finishImageTranslation();
            } else {
                startImageInpainting();
            }
            return;
        }
        if (!m_translationWorkerReady) {
            startTranslationWorker();
            if (m_translationWorker->state() == QProcess::NotRunning) {
                finishImageTranslation("离线翻译组件未能启动");
                return;
            }
            m_pageTranslationWaitingForWorker = true;
            if (!m_pageTranslationSilent)
                showFloatingMessage("文字区域已识别，正在加载翻译模型...", 0);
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
    if (m_translationCacheDirty)
        saveTranslationCache();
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
    const QString modelDir = resolveTranslationModelDir(translationDir);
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
    m_textTranslationSources.clear();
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
        showFloatingMessage("正在翻译...", 0);
        sendTranslationRequest();
    } else {
        m_translationPending = true;
        showFloatingMessage("正在加载离线翻译模型并翻译...", 0);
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
    m_textTranslationSources.clear();
    QJsonArray batch;
    const QString sourceLanguage = sourceLanguageForOcr(m_currentLanguageCodes);
    const QString targetLanguage = m_translationTargetCombo->currentData().toString();
    bool allCached = true;
    for (int index = 0; index < sourceParts.size(); ++index) {
        const QString sourceText =
            textForTranslation(sourceParts[index].trimmed(), m_currentLanguageCodes);
        QString cached;
        if (lookupTranslationCache(sourceLanguage, targetLanguage, sourceText, cached)) {
            m_textTranslationResults[index] = cached;
            continue;
        }
        allCached = false;
        QJsonObject item;
        const quint64 requestId = ++m_translationRequestId;
        item.insert("id", static_cast<qint64>(requestId));
        item.insert("text", sourceText);
        if (!sourceLanguage.isEmpty())
            item.insert("source", sourceLanguage);
        batch.append(item);
        m_textTranslationRequests.insert(requestId, index);
        m_textTranslationSources.insert(requestId, sourceText);
    }
    if (allCached) {
        text->setPlainText(m_textTranslationResults.join(QLatin1Char('\n')));
        showFloatingMessage("翻译完成", 1200);
        m_textTranslationResults.clear();
        return;
    }
    QJsonObject request;
    request.insert("batch", batch);
    request.insert("target", targetLanguage);
    if (!sourceLanguage.isEmpty())
        request.insert("source", sourceLanguage);
    if (m_translationWorker->write(
            QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n') < 0) {
        m_textTranslationRequests.clear();
        m_textTranslationSources.clear();
        if (m_textTranslationError.isEmpty())
            m_textTranslationError = "无法向离线翻译组件发送请求";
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
                    const QString sourceLanguage =
                        sourceLanguageForOcr(m_pageTranslationLanguageCodes);
                    storeTranslationCache(
                        sourceLanguage, m_pageTranslationTarget,
                        textForTranslation(m_pageTranslationRegions[regionIndex].text,
                                           m_pageTranslationLanguageCodes),
                        translatedText);
                }
            }
            if (m_pageTranslationRequests.isEmpty()) {
                if (m_translationCacheDirty)
                    saveTranslationCache();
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
            const QString sourceText = m_textTranslationSources.take(responseId);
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
                    storeTranslationCache(
                        sourceLanguageForOcr(m_currentLanguageCodes),
                        m_translationTargetCombo->currentData().toString(),
                        sourceText, translatedText);
                }
            }

            if (m_textTranslationRequests.isEmpty()) {
                if (m_translationCacheDirty)
                    saveTranslationCache();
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
                m_textTranslationSources.clear();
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
    // 切换菜单项状态
    showBoundaryAction->setEnabled(false);
    hideBoundaryAction->setEnabled(true);

    customImage->set_expansion(true);
}

void MainWindow::hideBoundary() {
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

    this->get_refresh();
    customImage->update();
}
void MainWindow::showEvent(QShowEvent * /*event*/)
{
#ifdef Q_OS_WIN
    // Windows 11 默认给窗口加圆角，关闭圆角使窗口与设置按钮保持直角风格
    static bool cornersApplied = false;
    if (!cornersApplied) {
        cornersApplied = true;
        const DWORD DWMWA_WINDOW_CORNER_PREFERENCE = 33;
        const DWORD DWMWCP_DONOTROUND = 1;
        DWORD preference = DWMWCP_DONOTROUND;
        DwmSetWindowAttribute(reinterpret_cast<HWND>(winId()),
                              DWMWA_WINDOW_CORNER_PREFERENCE,
                              &preference, sizeof(preference));
    }
#endif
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
                auto it = graphicsStringToEnumMap.find(buttonObjectName);
                if (it != graphicsStringToEnumMap.end()) {
                    all_my_graphics graphicsType = *it;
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
                auto it = functionStringToEnumMap.find(buttonObjectName);
                if (it != functionStringToEnumMap.end()) {
                    all_my_function functionType = *it;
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
            QColor nonConstColor = c;  // 创建一个非const副本
            customImage->setforegroundColor(nonConstColor, foreground_color);
        }
    }
    else
    {
        ui->graphicsView_3->setStyleSheet(QString("background-color:%1").arg(c.name()));
        if(background_color)
        {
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
    if (reply != QMessageBox::Yes)
        return;

    QString target = this->filename;
    if (target.isEmpty()) {
        const QString fileFilter = "Image Files (*.png *.jpg *.bmp);;All Files (*)";
        target = QFileDialog::getSaveFileName(
            this, "Save Image", "", fileFilter, nullptr,
            QFileDialog::DontUseNativeDialog);
        if (target.isEmpty())
            return;
        if (QFileInfo(target).suffix().isEmpty())
            target += QStringLiteral(".png");
    }

    if (!customImage->getImage().save(target)) {
        QMessageBox::warning(this, "Error", "Failed to save the image.");
        return;
    }
    this->filename = target;
    QMessageBox::information(this, "Success", "Image saved successfully.");
}
void MainWindow::anotheringsaveImage()
{
    const QString fileFilter = "Image Files (*.png *.jpg *.bmp);;All Files (*)";

    QString target = QFileDialog::getSaveFileName(
        this, "Save anothering Image", "", fileFilter, nullptr,
        QFileDialog::DontUseNativeDialog);

    if (target.isEmpty())
        return;
    // 非原生保存对话框不会自动补扩展名，缺少后缀时默认按 PNG 保存
    if (QFileInfo(target).suffix().isEmpty())
        target += QStringLiteral(".png");

    if (!customImage->getImage().save(target)) {
        QMessageBox::warning(this, "Error", "Failed to save the image.");
        return;
    }
    this->filename = target;
    QMessageBox::information(this, "Success", "Image saved successfully.");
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
        if (!filename.isEmpty() && QFileInfo(filename).suffix().isEmpty())
            filename += QStringLiteral(".png");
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

void MainWindow::hideFloatingMessage() {
    if (m_notificationWindow)
        m_notificationWindow->hideMessage();
}

TessEnginePool::TessEnginePool(int maxInstances)
    : m_maxInstances(qMax(1, maxInstances))
{
}

TessEnginePool::~TessEnginePool()
{
    for (Entry &entry : m_entries) {
        if (entry.api) {
            entry.api->End();
            delete entry.api;
            entry.api = nullptr;
        }
    }
}

tesseract::TessBaseAPI *TessEnginePool::acquire(const QStringList &languageCodes,
                                               QString &errorMessage)
{
    const QString tessdataPath = TessdataUtils::findPath(languageCodes);
    if (tessdataPath.isEmpty()) {
        errorMessage = "OCR 语言数据缺失，请安装所选语言的 traineddata 文件";
        return nullptr;
    }
    const QString languages = languageCodes.join("+");

    QMutexLocker locker(&m_mutex);
    for (;;) {
        // 1) 复用空闲且语言相同的实例
        for (Entry &entry : m_entries) {
            if (entry.api && !entry.busy && !entry.failed
                && entry.tessdataPath == tessdataPath
                && entry.languages == languages) {
                entry.busy = true;
                return entry.api;
            }
        }
        // 2) 复用空闲但语言不同的实例：切换语言后返回
        for (Entry &entry : m_entries) {
            if (entry.api && !entry.busy && !entry.failed
                && (entry.tessdataPath != tessdataPath
                    || entry.languages != languages)) {
                entry.busy = true;
                entry.tessdataPath = tessdataPath;
                entry.languages = languages;
                tesseract::TessBaseAPI *api = entry.api;
                locker.unlock();
                api->End();
                const bool ok =
                    api->Init(tessdataPath.toUtf8().constData(),
                              languages.toUtf8().constData(),
                              tesseract::OcrEngineMode::OEM_LSTM_ONLY) == 0;
                locker.relock();
                if (!ok) {
                    for (Entry &current : m_entries) {
                        if (current.api == api) {
                            current.failed = true;
                            current.busy = false;
                            break;
                        }
                    }
                    m_condition.wakeOne();
                    errorMessage = "OCR 初始化失败，请检查库文件";
                    return nullptr;
                }
                return api;
            }
        }
        // 3) 未达上限：新建实例（先占位，Init 在锁外进行，允许并发创建）
        if (m_entries.size() < m_maxInstances) {
            Entry entry;
            entry.busy = true;
            entry.tessdataPath = tessdataPath;
            entry.languages = languages;
            m_entries.append(entry);
            const int index = m_entries.size() - 1;
            locker.unlock();
            tesseract::TessBaseAPI *api = new tesseract::TessBaseAPI();
            const bool ok =
                api->Init(tessdataPath.toUtf8().constData(),
                          languages.toUtf8().constData(),
                          tesseract::OcrEngineMode::OEM_LSTM_ONLY) == 0;
            locker.relock();
            m_entries[index].api = api;
            if (!ok) {
                api->End();
                delete api;
                m_entries[index].api = nullptr;
                m_entries[index].busy = false;
                m_entries[index].failed = true;
                m_condition.wakeOne();
                errorMessage = "OCR 初始化失败，请检查库文件";
                return nullptr;
            }
            return api;
        }
        // 4) 所有实例都在使用：等待释放
        m_condition.wait(&m_mutex);
    }
}

void TessEnginePool::release(tesseract::TessBaseAPI *api)
{
    if (!api)
        return;
    QMutexLocker locker(&m_mutex);
    for (Entry &entry : m_entries) {
        if (entry.api == api) {
            entry.busy = false;
            break;
        }
    }
    m_condition.wakeOne();
}

namespace {

// 供并行 OCR 任务独占使用的 Tesseract 实例（RAII）
class PooledTessApi
{
public:
    PooledTessApi(TessEnginePool &pool, const QStringList &languages, QString &errorMessage)
        : m_pool(&pool)
    {
        m_api = m_pool->acquire(languages, errorMessage);
    }
    ~PooledTessApi()
    {
        if (m_api)
            m_pool->release(m_api);
    }
    tesseract::TessBaseAPI *get() const { return m_api; }
    explicit operator bool() const { return m_api != nullptr; }

private:
    TessEnginePool *m_pool = nullptr;
    tesseract::TessBaseAPI *m_api = nullptr;
};

} // namespace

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
            QFile file(QDir(QCoreApplication::applicationDirPath()).filePath("language_settings.txt"));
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
        showFloatingMessage("正在识别，请稍候...", 0);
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

    // QImage uses implicit sharing; this snapshot detaches if the source is later edited.
    QImage inputImage = customImage->getOcrImage();
    if (inputImage.isNull()) {
        showFloatingMessage("识别失败：图像为空", 2000);
        return;
    }

    const QStringList languageCodes = m_currentLanguageCodes;
    const quint64 version = m_imageVersion;
    const QString textCacheKey =
        ocrCacheKey(imageContentHash(inputImage), languageCodes,
                    QStringLiteral("text"), 0);

    // 命中磁盘 OCR 结果缓存：同一图片与语言之前识别过，直接复用
    QString cachedText;
    if (loadOcrTextCacheFile(textCacheKey, cachedText)) {
        m_preOcrCache = cachedText;
        m_preOcrCacheVersion = version;
        applyOcrResult(cachedText);
        return;
    }

    showFloatingMessage("正在识别中，请稍候...", 0);
    ui->ocr->setEnabled(false);

    // 3. 异步执行
    m_ocrWatcher->setFuture(QtConcurrent::run(
        [this, image = std::move(inputImage), languageCodes, version, textCacheKey]() {
        try {
            QString errorMessage;
            const QString recognizedText = performOcr(image, languageCodes, errorMessage);
            if (!errorMessage.isEmpty()) {
                QMetaObject::invokeMethod(this, [this, errorMessage]() {
                    showFloatingMessage(errorMessage, 3000);
                });
                return;
            }
            saveOcrTextCacheFile(textCacheKey, recognizedText);

            // --- 更新 UI ---
            QMetaObject::invokeMethod(this, [this, recognizedText, version]() {
                if (version == m_imageVersion && !recognizedText.trimmed().isEmpty()) {
                    m_preOcrCache = recognizedText;
                    m_preOcrCacheVersion = version;
                }
                applyOcrResult(recognizedText);
            });

        } catch (const std::exception& e) {
            LOG_ERROR(std::string("OCR Exception: ") + e.what());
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
    const bool japanese =
        languageCodes.contains("jpn") || languageCodes.contains("jpn_vert");
    const bool onlyVerticalJapanese =
        languageCodes.contains("jpn_vert") && !languageCodes.contains("jpn");

    QVector<QRect> candidates;
    if (onlyVerticalJapanese) {
        // 竖排日文使用专门的字形-列-块检测，避免整页粘连漏检
        candidates = detectVerticalTextBlocksQt(image, diagnostics);
        if (candidates.isEmpty())
            candidates = detectTextBlocksWithOpenCv(image, diagnostics);
    } else {
        candidates = detectTextBlocksWithOpenCv(image, diagnostics);
    }
    if (candidates.isEmpty())
        return result;

    QMutexLocker locker(&m_tessMutex);

    struct CandidateTask
    {
        QRect candidate;
        bool vertical = false;
        bool valid = false;
        QRect cropBounds;
        QStringList recognitionLanguages;
        bool hasRegion = false;
        OcrTextRegion region;
        QStringList diagnostics;
        QString errorMessage;
    };

    const int taskCount = candidates.size();
    QVector<CandidateTask> tasks(taskCount);
    for (int index = 0; index < taskCount; ++index) {
        CandidateTask &task = tasks[index];
        task.candidate = candidates[index];
        const QRect &candidate = task.candidate;
        const bool vertical = japanese
                              && (candidate.height() >= candidate.width() * 1.15
                                  || onlyVerticalJapanese);
        task.vertical = vertical;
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
        task.recognitionLanguages = recognitionLanguages;

        const bool narrowVertical = vertical && candidate.width() < 80;
        // 竖排窄块水平方向只留少量边距，避免把相邻气泡的文字带进裁剪区造成重复识别
        const int horizontalMargin = narrowVertical
                                         ? qMax(8, candidate.width() / 3)
                                         : qMax(8, candidate.width() / 6);
        const int verticalMargin = narrowVertical
                                       ? qMax(12, candidate.height() / 6)
                                       : qMax(8, candidate.height() / 10);
        const QRect cropBounds = candidate.adjusted(-horizontalMargin,
                                                     -verticalMargin,
                                                     horizontalMargin,
                                                     verticalMargin)
                                     .intersected(image.rect());
        task.cropBounds = cropBounds;
        task.valid = cropBounds.width() >= 3 && cropBounds.height() >= 3;
    }

    // 多个 Tesseract 实例并行识别各候选文字块（复杂背景/多气泡图片提速）
    QThreadPool ocrPool;
    ocrPool.setMaxThreadCount(qMax(1, qMin(m_tessPool.maxInstances(), taskCount)));
    QVector<QFuture<void>> futures;
    futures.reserve(taskCount);
    for (int index = 0; index < taskCount; ++index) {
        futures.append(QtConcurrent::run(
            &ocrPool,
            [this, &image, &languageCodes, mode, japanese, &tasks, index]() {
                CandidateTask &task = tasks[index];
                if (!task.valid)
                    return;
                PooledTessApi api(m_tessPool, task.recognitionLanguages,
                                  task.errorMessage);
                if (!api)
                    return;
                const bool vertical = task.vertical;
                const QRect &cropBounds = task.cropBounds;

                const QImage crop = normalizeRegionBackground(image.copy(cropBounds));
                // 日文小字：先放大到合适字号（约 3 倍）再识别
                const QImage preparedCrop = japanese
                                                ? enlargeJapaneseForOcr(crop)
                                                : prepareImageForOcr(crop, mode);
                if (preparedCrop.isNull())
                    return;
                const QImage grayCrop =
                    preparedCrop.convertToFormat(QImage::Format_Grayscale8);
                const qreal scaleX =
                    static_cast<qreal>(crop.width()) / grayCrop.width();
                const qreal scaleY =
                    static_cast<qreal>(crop.height()) / grayCrop.height();

                tesseract::TessBaseAPI *tess = api.get();
                tess->SetPageSegMode(
                    vertical ? tesseract::PageSegMode::PSM_SINGLE_BLOCK_VERT_TEXT
                             : tesseract::PageSegMode::PSM_SINGLE_BLOCK);
                tess->SetImage(grayCrop.constBits(), grayCrop.width(),
                               grayCrop.height(), 1, grayCrop.bytesPerLine());
                if (tess->Recognize(nullptr) != 0)
                    return;

                std::unique_ptr<tesseract::ResultIterator> iterator(tess->GetIterator());
                if (!iterator)
                    return;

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
                    if (text.size() < 2 || confidence < (vertical ? 40.0 : 45.0))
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
                    return;

                OcrTextRegion region;
                region.text = textForTranslation(
                    recognizedParts.join(vertical ? QString() : QStringLiteral(" ")),
                    languageCodes);
                region.bounds = recognizedBounds;
                region.confidence = weightedConfidence / qMax(1, confidenceWeight);
                region.verticalText = vertical;
                std::unique_ptr<tesseract::ResultIterator> lineIterator(
                    tess->GetIterator());
                if (lineIterator) {
                    int measuredLines = 0;
                    const qreal glyphHeight = measureSourceGlyphHeight(
                        lineIterator.get(), scaleX, scaleY, vertical, &measuredLines);
                    if (glyphHeight > 0.0) {
                        region.sourceGlyphHeight = glyphHeight;
                        if (measuredLines > 0)
                            region.lineCount = measuredLines;
                    }
                }
                if (region.sourceGlyphHeight > 0.0) {
                    task.diagnostics.append(
                        QStringLiteral("OCR region glyph=%1 bounds=%2,%3,%4,%5 vertical=%6")
                            .arg(region.sourceGlyphHeight, 0, 'f', 1)
                            .arg(region.bounds.x()).arg(region.bounds.y())
                            .arg(region.bounds.width()).arg(region.bounds.height())
                            .arg(vertical));
                }
                if (vertical) {
                    region.layoutBounds =
                        findLightTextContainer(image, region.bounds, 5.0);
                }
                if (region.layoutBounds.isEmpty())
                    region.layoutBounds = cropBounds;
                task.region = std::move(region);
                task.hasRegion = true;
            }));
    }
    for (QFuture<void> &future : futures)
        future.waitForFinished();

    QVector<QRect> acceptedCandidates;
    for (int index = 0; index < taskCount; ++index) {
        CandidateTask &task = tasks[index];
        if (diagnostics)
            diagnostics->append(task.diagnostics);
        if (!task.errorMessage.isEmpty() && result.errorMessage.isEmpty())
            result.errorMessage = task.errorMessage;
        if (!task.hasRegion)
            continue;

        const QRect &candidate = task.candidate;
        bool overlapsAccepted = false;
        for (const QRect &accepted : acceptedCandidates) {
            const QRect overlap = candidate.intersected(accepted);
            const qint64 overlapArea = static_cast<qint64>(overlap.width())
                                       * overlap.height();
            const qint64 smallerArea = qMin(
                static_cast<qint64>(accepted.width()) * accepted.height(),
                static_cast<qint64>(candidate.width()) * candidate.height());
            if (smallerArea > 0 && overlapArea * 10 >= smallerArea * 3) {
                overlapsAccepted = true;
                break;
            }
        }
        if (overlapsAccepted)
            continue;

        OcrTextRegion region = std::move(task.region);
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
        if (!duplicate) {
            acceptedCandidates.append(candidate);
            result.regions.append(std::move(region));
        }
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

    // 同一个气泡被检测拆成多个块时合并成一条，按阅读顺序拼接文本，避免重复绘制
    for (int i = 0; i < result.regions.size(); ++i) {
        for (int j = result.regions.size() - 1; j > i; --j) {
            OcrTextRegion &first = result.regions[i];
            OcrTextRegion &second = result.regions[j];
            const QRect firstLayout = first.layoutBounds.isEmpty()
                                          ? first.bounds : first.layoutBounds;
            const QRect secondLayout = second.layoutBounds.isEmpty()
                                           ? second.bounds : second.layoutBounds;
            const QRect overlap = firstLayout.intersected(secondLayout);
            const qint64 overlapArea = static_cast<qint64>(overlap.width())
                                       * overlap.height();
            const qint64 smallerArea = qMin(
                static_cast<qint64>(firstLayout.width()) * firstLayout.height(),
                static_cast<qint64>(secondLayout.width()) * secondLayout.height());
            if (smallerArea <= 0 || overlapArea * 2 < smallerArea)
                continue;

            QString combinedText;
            if (first.verticalText || second.verticalText) {
                combinedText = second.bounds.center().x() > first.bounds.center().x()
                                   ? second.text + first.text
                                   : first.text + second.text;
            } else {
                combinedText = second.bounds.center().y() < first.bounds.center().y()
                                   ? second.text + first.text
                                   : first.text + second.text;
            }
            first.text = combinedText;
            first.bounds = first.bounds.united(second.bounds);
            first.layoutBounds = firstLayout.united(secondLayout);
            first.confidence = qMax(first.confidence, second.confidence);
            first.verticalText = first.verticalText || second.verticalText;
            result.regions.removeAt(j);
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
    struct LineTask
    {
        QRect candidate;
        bool accepted = false;
        RecognizedLine line;
        QStringList diagnostics;
        QString errorMessage;
    };

    const int taskCount = candidates.size();
    QVector<LineTask> tasks(taskCount);
    QThreadPool ocrPool;
    ocrPool.setMaxThreadCount(qMax(1, qMin(m_tessPool.maxInstances(), taskCount)));
    QVector<QFuture<void>> futures;
    futures.reserve(taskCount);
    for (int index = 0; index < taskCount; ++index) {
        futures.append(QtConcurrent::run(
            &ocrPool,
            [this, &image, &languageCodes, mode, &tasks, &candidates, index]() {
                LineTask &task = tasks[index];
                task.candidate = candidates[index];
                const QRect &candidate = task.candidate;
                const QRect cropBounds =
                    candidate.adjusted(-4, -4, 5, 4).intersected(image.rect());
                if (cropBounds.width() < 3 || cropBounds.height() < 3)
                    return;

                PooledTessApi api(m_tessPool, languageCodes, task.errorMessage);
                if (!api)
                    return;

                const QImage preparedCrop = prepareImageForOcr(
                                                normalizeRegionBackground(image.copy(cropBounds)), mode)
                                                .convertToFormat(QImage::Format_Grayscale8);
                if (preparedCrop.isNull())
                    return;
                const int scale = preparedCrop.height() < 24 ? 3 : 2;
                const QImage crop = preparedCrop.scaled(
                    preparedCrop.width() * scale, preparedCrop.height() * scale,
                    Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

                tesseract::TessBaseAPI *tess = api.get();
                tess->SetPageSegMode(tesseract::PageSegMode::PSM_SINGLE_LINE);
                tess->SetImage(crop.constBits(), crop.width(), crop.height(),
                               1, crop.bytesPerLine());
                if (tess->Recognize(nullptr) != 0)
                    return;

                std::unique_ptr<tesseract::ResultIterator> iterator(tess->GetIterator());
                if (!iterator)
                    return;

                const auto level = tesseract::PageIteratorLevel::RIL_TEXTLINE;
                iterator->Begin();
                if (iterator->Empty(level))
                    return;

                std::unique_ptr<char[]> recognizedText(iterator->GetUTF8Text(level));
                if (!recognizedText)
                    return;
                QString text = QString::fromUtf8(recognizedText.get()).simplified();
                // 去掉行首的列表符号/项目符号（・ * ※ ○ 等），避免混入译文
                text.remove(QRegularExpression(QStringLiteral("^[\\s・•*※○●◦◎]\\s*")));
                text.remove(QRegularExpression(QStringLiteral(
                    "^[oO]\\s+(?=[\\p{Han}\\p{Hiragana}\\p{Katakana}])")));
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
                    || (confidence < 40.0 && !(confidence >= 35.0 && letterCount >= 4))
                    || (confidence < 60.0 && (wordCount < 2 || letterCount < 2));
                const bool likelyNoise =
                    confidence < 60.0 && numberCount > 0
                    && numberCount * 3 > letterCount;
                task.diagnostics.append(QStringLiteral(
                    "OpenCV row OCR candidate: confidence=%1 bounds=%2,%3,%4,%5 "
                    "accepted=%6 text=%7")
                                            .arg(confidence, 0, 'f', 1)
                                            .arg(candidate.x()).arg(candidate.y())
                                            .arg(candidate.width()).arg(candidate.height())
                                            .arg(rejected || likelyNoise
                                                     ? QStringLiteral("no")
                                                     : QStringLiteral("yes"))
                                            .arg(text));
                if (rejected || likelyNoise)
                    return;

                task.line = {text, candidate, confidence};
                task.accepted = true;
            }));
    }
    for (QFuture<void> &future : futures)
        future.waitForFinished();

    QVector<RecognizedLine> recognizedLines;
    for (int index = 0; index < taskCount; ++index) {
        LineTask &task = tasks[index];
        if (diagnostics)
            diagnostics->append(task.diagnostics);
        if (!task.errorMessage.isEmpty() && result.errorMessage.isEmpty())
            result.errorMessage = task.errorMessage;
        if (task.accepted)
            recognizedLines.append(task.line);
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
        // 整段正文可能占满宽度且跨多行，只过滤明显异常的大块
        if (group.bounds.width() > image.width() * 0.98
            || group.bounds.height() > image.height() * 0.45) {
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

        // 过滤画面噪点/边框误识别：字母过少且置信度不高、或符号占比过高的整组丢弃
        const qreal groupConfidence = confidenceTotal / qMax(1, confidenceWeight);
        const int groupLetters = text.count(QRegularExpression(QStringLiteral("[\\p{L}]")));
        const int groupNonSpace = text.count(QRegularExpression(QStringLiteral("\\S")));
        if (groupLetters < 3 && groupConfidence < 85.0)
            continue;
        if (groupNonSpace > 0
            && static_cast<qreal>(groupLetters) / groupNonSpace < 0.55) {
            continue;
        }

        OcrTextRegion region;
        region.text = text;
        region.bounds = group.bounds;
        region.layoutBounds = group.bounds.adjusted(-3, -3, 3, 3)
                                  .intersected(image.rect());
        region.confidence =
            confidenceTotal / qMax(1, confidenceWeight);
        region.lineCount = group.lines.size();
        region.sourceGlyphHeight =
            static_cast<qreal>(group.bounds.height()) / qMax(1, region.lineCount);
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

// 以气泡为单位识别：每个气泡整体裁剪、整体识别，一个气泡只输出一段文字。
// 找不到气泡时返回空结果，由调用方回退到原有的块/行检测流程。
OcrBlockResult MainWindow::performOcrBubbleRegions(
    const QImage &image, const QStringList &languageCodes,
    OcrPreprocessingMode mode, QStringList *diagnostics)
{
    OcrBlockResult result;
    QVector<QRect> bubbles = detectTextBubblesQt(image, diagnostics, false);
    const QVector<QRect> repairedBubbles =
        detectTextBubblesQt(image, diagnostics, true);
    for (const QRect &candidate : repairedBubbles) {
        bool duplicate = false;
        for (const QRect &existing : bubbles) {
            const QRect overlap = candidate.intersected(existing);
            const qint64 overlapArea =
                static_cast<qint64>(overlap.width()) * overlap.height();
            const qint64 smallerArea = qMin(
                static_cast<qint64>(candidate.width()) * candidate.height(),
                static_cast<qint64>(existing.width()) * existing.height());
            if (smallerArea > 0 && overlapArea * 2 >= smallerArea) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
            bubbles.append(candidate);
    }
    if (bubbles.isEmpty())
        return result;
    std::sort(bubbles.begin(), bubbles.end(), [](const QRect &first, const QRect &second) {
        if (qAbs(first.top() - second.top()) > qMin(first.height(), second.height()) / 2)
            return first.top() < second.top();
        return first.left() > second.left();
    });

    const bool japanese =
        languageCodes.contains("jpn") || languageCodes.contains("jpn_vert");
    const bool onlyVerticalJapanese =
        languageCodes.contains("jpn_vert") && !languageCodes.contains("jpn");

    QMutexLocker locker(&m_tessMutex);

    struct BubbleTask
    {
        QRect bubble;
        QRect cropBounds;
        bool vertical = false;
        bool valid = false;
        QStringList recognitionLanguages;
        bool hasRegion = false;
        OcrTextRegion region;
        QStringList diagnostics;
        QString errorMessage;
    };

    const int taskCount = bubbles.size();
    QVector<BubbleTask> tasks(taskCount);
    for (int index = 0; index < taskCount; ++index) {
        BubbleTask &task = tasks[index];
        task.bubble = bubbles[index];
        const QRect cropBounds = task.bubble.intersected(image.rect());
        task.cropBounds = cropBounds;
        if (cropBounds.width() < 8 || cropBounds.height() < 8)
            continue;
        const bool vertical = japanese
                              && (task.bubble.height() >= task.bubble.width() * 1.15
                                  || onlyVerticalJapanese);
        task.vertical = vertical;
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
        task.recognitionLanguages = recognitionLanguages;
        task.valid = true;
    }

    // 多个 Tesseract 实例并行识别各气泡（复杂背景图片提速）
    QThreadPool ocrPool;
    ocrPool.setMaxThreadCount(qMax(1, qMin(m_tessPool.maxInstances(), taskCount)));
    QVector<QFuture<void>> futures;
    futures.reserve(taskCount);
    for (int index = 0; index < taskCount; ++index) {
        futures.append(QtConcurrent::run(
            &ocrPool,
            [this, &image, &languageCodes, mode, japanese, &tasks, index]() {
                BubbleTask &task = tasks[index];
                if (!task.valid)
                    return;
                PooledTessApi api(m_tessPool, task.recognitionLanguages,
                                  task.errorMessage);
                if (!api)
                    return;
                const QRect &bubble = task.bubble;
                const QRect &cropBounds = task.cropBounds;
                const bool vertical = task.vertical;

                const QImage preparedCrop =
                    prepareImageForOcr(normalizeRegionBackground(image.copy(cropBounds)), mode);
                if (preparedCrop.isNull())
                    return;
                const QImage grayCrop =
                    preparedCrop.convertToFormat(QImage::Format_Grayscale8);
                const qreal scaleX =
                    static_cast<qreal>(cropBounds.width()) / grayCrop.width();
                const qreal scaleY =
                    static_cast<qreal>(cropBounds.height()) / grayCrop.height();

                tesseract::TessBaseAPI *tess = api.get();
                tess->SetPageSegMode(
                    japanese ? (vertical ? tesseract::PageSegMode::PSM_SINGLE_BLOCK_VERT_TEXT
                                         : tesseract::PageSegMode::PSM_SINGLE_BLOCK)
                             : tesseract::PageSegMode::PSM_SINGLE_BLOCK);
                tess->SetImage(grayCrop.constBits(), grayCrop.width(),
                               grayCrop.height(), 1, grayCrop.bytesPerLine());
                if (tess->Recognize(nullptr) != 0)
                    return;

                std::unique_ptr<tesseract::ResultIterator> iterator(tess->GetIterator());
                if (!iterator)
                    return;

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
                    const QString rawText = QString::fromUtf8(recognizedText.get()).trimmed();
                    const qreal confidence = iterator->Confidence(level);
                    if (confidence < (vertical ? 35.0 : 45.0))
                        continue;
                    // 逐行清理：去掉气泡边缘/尾巴造成的 1~2 个字母的噪声行（如 "TN"、"on"、"ry"）
                    QStringList keptLines;
                    const QStringList rawLines =
                        rawText.split(QRegularExpression(QStringLiteral("[\\r\\n]+")),
                                      Qt::SkipEmptyParts);
                    for (const QString &rawLine : rawLines) {
                        const QString cleanedLine = trimOcrNoise(
                            textForTranslation(rawLine.trimmed(), languageCodes));
                        const int lineLetters =
                            cleanedLine.count(QRegularExpression(QStringLiteral("[\\p{L}]")));
                        if (lineLetters < 3)
                            continue;
                        keptLines.append(cleanedLine);
                    }
                    if (keptLines.isEmpty())
                        continue;
                    const QString text =
                        keptLines.join(vertical ? QString() : QStringLiteral(" "));
                    const int letters =
                        text.count(QRegularExpression(QStringLiteral("[\\p{L}]")));
                    const int nonSpace =
                        text.count(QRegularExpression(QStringLiteral("\\S")));
                    if (nonSpace == 0 || letters * 10 < nonSpace * 5)
                        continue;
                    // 竖排日文气泡里混入的纯拉丁短词通常是噪声（如 "La"）
                    if (vertical && japanese && text.size() <= 3
                        && text.count(QRegularExpression(QStringLiteral("[A-Za-z]")))
                               == nonSpace) {
                        continue;
                    }

                    int left = 0;
                    int top = 0;
                    int right = 0;
                    int bottom = 0;
                    if (!iterator->BoundingBox(level, &left, &top, &right, &bottom))
                        continue;
                    const QRect textBounds(
                        cropBounds.x() + static_cast<int>(std::floor(left * scaleX)),
                        cropBounds.y() + static_cast<int>(std::floor(top * scaleY)),
                        static_cast<int>(std::ceil(right * scaleX))
                            - static_cast<int>(std::floor(left * scaleX)),
                        static_cast<int>(std::ceil(bottom * scaleY))
                            - static_cast<int>(std::floor(top * scaleY)));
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
                    return;

                OcrTextRegion region;
                region.text = trimOcrNoise(textForTranslation(
                    recognizedParts.join(vertical ? QString() : QStringLiteral(" ")),
                    languageCodes));
                if (region.text.size() < 2)
                    return;
                region.bounds = recognizedBounds;
                region.layoutBounds = bubble;
                region.confidence = weightedConfidence / qMax(1, confidenceWeight);
                region.verticalText = vertical;
                region.lineCount = recognizedParts.size();
                std::unique_ptr<tesseract::ResultIterator> lineIterator(
                    tess->GetIterator());
                if (lineIterator) {
                    int measuredLines = 0;
                    const qreal glyphHeight = measureSourceGlyphHeight(
                        lineIterator.get(), scaleX, scaleY, vertical, &measuredLines);
                    if (glyphHeight > 0.0) {
                        region.sourceGlyphHeight = glyphHeight;
                        if (measuredLines > 0)
                            region.lineCount = measuredLines;
                    }
                }
                if (region.sourceGlyphHeight > 0.0) {
                    task.diagnostics.append(
                        QStringLiteral("Bubble region glyph=%1 bounds=%2,%3,%4,%5 vertical=%6")
                            .arg(region.sourceGlyphHeight, 0, 'f', 1)
                            .arg(region.bounds.x()).arg(region.bounds.y())
                            .arg(region.bounds.width()).arg(region.bounds.height())
                            .arg(vertical));
                }
                const int regionLetters =
                    region.text.count(QRegularExpression(QStringLiteral("[\\p{L}]")));
                if (regionLetters <= 2 && region.confidence < 70.0)
                    return;
                task.diagnostics.append(QStringLiteral(
                    "Bubble OCR region: confidence=%1 bubble=%2,%3,%4,%5 text=%6")
                                            .arg(region.confidence, 0, 'f', 1)
                                            .arg(bubble.x()).arg(bubble.y())
                                            .arg(bubble.width()).arg(bubble.height())
                                            .arg(region.text.simplified()));
                task.region = std::move(region);
                task.hasRegion = true;
            }));
    }
    for (QFuture<void> &future : futures)
        future.waitForFinished();

    for (int index = 0; index < taskCount; ++index) {
        BubbleTask &task = tasks[index];
        if (diagnostics)
            diagnostics->append(task.diagnostics);
        if (!task.errorMessage.isEmpty() && result.errorMessage.isEmpty())
            result.errorMessage = task.errorMessage;
        if (task.hasRegion)
            result.regions.append(std::move(task.region));
    }
    // 去除相互重叠的重复气泡（相邻气泡被连成一个亮色区域时会产生包含关系），保留置信度更高的
    std::sort(result.regions.begin(), result.regions.end(),
              [](const OcrTextRegion &first, const OcrTextRegion &second) {
        return first.confidence > second.confidence;
    });
    QVector<OcrTextRegion> dedupedRegions;
    for (const OcrTextRegion &region : result.regions) {
        const QRect layout =
            region.layoutBounds.isEmpty() ? region.bounds : region.layoutBounds;
        bool overlapping = false;
        for (const OcrTextRegion &kept : dedupedRegions) {
            const QRect keptLayout =
                kept.layoutBounds.isEmpty() ? kept.bounds : kept.layoutBounds;
            const QRect overlap = layout.intersected(keptLayout);
            const qint64 overlapArea =
                static_cast<qint64>(overlap.width()) * overlap.height();
            const qint64 smallerArea = qMin(
                static_cast<qint64>(layout.width()) * layout.height(),
                static_cast<qint64>(keptLayout.width()) * keptLayout.height());
            if (smallerArea > 0 && overlapArea * 2 >= smallerArea) {
                overlapping = true;
                break;
            }
        }
        if (!overlapping)
            dedupedRegions.append(region);
    }
    result.regions = dedupedRegions;
    // 恢复阅读顺序：从上到下、从右到左
    std::sort(result.regions.begin(), result.regions.end(),
              [](const OcrTextRegion &first, const OcrTextRegion &second) {
        const QRect firstLayout =
            first.layoutBounds.isEmpty() ? first.bounds : first.layoutBounds;
        const QRect secondLayout =
            second.layoutBounds.isEmpty() ? second.bounds : second.layoutBounds;
        if (qAbs(firstLayout.top() - secondLayout.top())
            > qMin(firstLayout.height(), secondLayout.height()) / 2) {
            return firstLayout.top() < secondLayout.top();
        }
        return firstLayout.left() > secondLayout.left();
    });
    if (result.regions.isEmpty())
        result.errorMessage = "气泡内未识别到文字";
    return result;
}

// 纯色背景的纯文字页面（网页/文档截图）：跳过气泡/块检测与背景归一化，直接整页 OCR。
// 文字清晰时不做任何对比度/锐化处理；只有文字偏模糊时才锐化增强。
// 识别结果不足时返回空结果，由调用方回退到原有的行/块检测流程。
OcrBlockResult MainWindow::performOcrPlainTextPage(
    const QImage &image, const QStringList &languageCodes,
    QStringList *diagnostics)
{
    OcrBlockResult result;
    const PageStyleAnalysis style = analyzePageStyle(image);
    QImage gray = image.convertToFormat(QImage::Format_Grayscale8);
    if (gray.isNull())
        return result;
    if (style.backgroundLuminance < 128)
        gray.invertPixels(QImage::InvertRgb);

    const QImage prepared = style.sharpText
                                ? resizeForOcr(gray)
                                : resizeForOcr(normalizeAndSharpen(gray));
    if (diagnostics) {
        diagnostics->append(QStringLiteral(
            "Plain page OCR: sharp=%1 background=%2")
            .arg(style.sharpText ? QStringLiteral("yes") : QStringLiteral("no"))
            .arg(style.backgroundLuminance));
    }

    QMutexLocker locker(&m_tessMutex);
    if (!initializeTesseract(languageCodes, result.errorMessage)) {
        result.errorMessage.clear();
        return result;
    }
    m_tessApi->SetPageSegMode(tesseract::PageSegMode::PSM_AUTO);
    const QImage grayImage = prepared.convertToFormat(QImage::Format_Grayscale8);
    if (grayImage.isNull()) {
        result.errorMessage.clear();
        return result;
    }
    m_tessApi->SetImage(grayImage.constBits(), grayImage.width(), grayImage.height(),
                        1, grayImage.bytesPerLine());
    if (m_tessApi->Recognize(nullptr) != 0) {
        result.errorMessage.clear();
        return result;
    }
    std::unique_ptr<tesseract::ResultIterator> iterator(m_tessApi->GetIterator());
    if (!iterator) {
        result.errorMessage.clear();
        return result;
    }
    const qreal scaleX = static_cast<qreal>(image.width()) / grayImage.width();
    const qreal scaleY = static_cast<qreal>(image.height()) / grayImage.height();
    qreal pageGlyphHeight = 0.0;
    {
        std::unique_ptr<tesseract::ResultIterator> lineIterator(m_tessApi->GetIterator());
        if (lineIterator) {
            pageGlyphHeight =
                measureSourceGlyphHeight(lineIterator.get(), scaleX, scaleY, false);
        }
    }

    struct PlainLine
    {
        QString text;
        QRect bounds;
        qreal confidence = 0.0;
        int letterCount = 0;
        bool startsWithBullet = false;
    };
    QVector<PlainLine> lines;
    const auto level = tesseract::PageIteratorLevel::RIL_TEXTLINE;
    iterator->Begin();
    do {
        if (iterator->Empty(level))
            continue;
        std::unique_ptr<char[]> rawText(iterator->GetUTF8Text(level));
        if (!rawText)
            continue;
        const QString raw = QString::fromUtf8(rawText.get()).simplified();
        const bool startsWithBullet =
            raw.contains(QRegularExpression(QStringLiteral("^[・•*※○●◦◎]")))
            || raw.contains(QRegularExpression(QStringLiteral(
                "^[oO]\\s+(?=[\\p{Han}\\p{Hiragana}\\p{Katakana}])")));
        QString text = raw;
        text.remove(QRegularExpression(QStringLiteral("^[\\s・•*※○●◦◎]\\s*")));
        text.remove(QRegularExpression(QStringLiteral(
            "^[oO]\\s+(?=[\\p{Han}\\p{Hiragana}\\p{Katakana}])")));
        const int letterCount =
            text.count(QRegularExpression(QStringLiteral("[\\p{L}]")));
        if (text.isEmpty() || letterCount < 1)
            continue;
        const qreal confidence = iterator->Confidence(level);
        if (confidence < 35.0 && letterCount < 4)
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
        const QRect bounds = QRect(mappedLeft, mappedTop,
                                   mappedRight - mappedLeft,
                                   mappedBottom - mappedTop).intersected(image.rect());
        if (bounds.isEmpty())
            continue;
        lines.append({text, bounds, confidence, letterCount, startsWithBullet});
    } while (iterator->Next(level));

    if (lines.isEmpty()) {
        result.errorMessage.clear();
        return result;
    }

    // 行 -> 段落分组：只有上一行铺满到右边界（自动折行）时下一行才并入同一段；
    // 列表项（带项目符号）、短行、行距明显变大时另起一段。
    int contentRight = 0;
    for (const PlainLine &line : lines)
        contentRight = qMax(contentRight, line.bounds.right());

    QVector<QVector<int>> groups;
    for (int index = 0; index < lines.size(); ++index) {
        const PlainLine &line = lines[index];
        if (groups.isEmpty()) {
            groups.append(QVector<int>{index});
            continue;
        }
        const QVector<int> &current = groups.last();
        const PlainLine &previous = lines[current.last()];
        const int gap = line.bounds.top() - previous.bounds.bottom() - 1;
        const qreal referenceHeight = qMax<qreal>(
            qMax(previous.bounds.height(), line.bounds.height()), 1.0);
        const int rightMargin = contentRight - previous.bounds.right();
        const bool wrappedLine =
            rightMargin <= qMax<qreal>(referenceHeight * 1.5, 12.0);
        const bool newParagraph =
            gap > qMax<qreal>(referenceHeight * 1.2, 8.0)
            || line.startsWithBullet
            || !wrappedLine;
        if (newParagraph)
            groups.append(QVector<int>{index});
        else
            groups.last().append(index);
    }

    int totalLetters = 0;
    for (const QVector<int> &group : groups) {
        QStringList parts;
        QRect groupBounds;
        qreal confidenceTotal = 0.0;
        int weightTotal = 0;
        int letterCount = 0;
        for (int index : group) {
            const PlainLine &line = lines[index];
            parts.append(line.text);
            groupBounds = groupBounds.isEmpty() ? line.bounds
                                                : groupBounds.united(line.bounds);
            confidenceTotal += line.confidence * qMax(1, line.letterCount);
            weightTotal += qMax(1, line.letterCount);
            letterCount += line.letterCount;
        }
        if (parts.isEmpty() || groupBounds.isEmpty())
            continue;
        const QString text =
            textForTranslation(parts.join(QLatin1Char(' ')), languageCodes);
        if (text.trimmed().isEmpty())
            continue;

        OcrTextRegion region;
        region.text = text;
        region.bounds = groupBounds;
        region.layoutBounds =
            groupBounds.adjusted(-3, -3, 3, 3).intersected(image.rect());
        region.confidence = confidenceTotal / qMax(1, weightTotal);
        region.lineCount = group.size();
        region.sourceGlyphHeight =
            pageGlyphHeight > 0.0
                ? pageGlyphHeight
                : static_cast<qreal>(groupBounds.height()) / group.size();
        totalLetters += letterCount;
        if (diagnostics) {
            diagnostics->append(QStringLiteral(
                "Plain page OCR region: confidence=%1 bounds=%2,%3,%4,%5 lines=%6 text=%7")
                .arg(region.confidence, 0, 'f', 1)
                .arg(region.bounds.x()).arg(region.bounds.y())
                .arg(region.bounds.width()).arg(region.bounds.height())
                .arg(region.lineCount)
                .arg(region.text.simplified()));
        }
        result.regions.append(std::move(region));
    }

    if (result.regions.isEmpty() || totalLetters < 8) {
        result.regions.clear();
        result.errorMessage.clear();
    }
    return result;
}

OcrBlockResult MainWindow::performOcrBlocks(const QImage &image,
                                            const QStringList &languageCodes,
                                            OcrPreprocessingMode mode,
                                            QStringList *diagnostics)
{
    if (image.isNull() || diagnostics)
        return performOcrBlocksUncached(image, languageCodes, mode, diagnostics);

    const QString key = ocrCacheKey(imageContentHash(image), languageCodes,
                                    QStringLiteral("regions"), static_cast<int>(mode));
    OcrBlockResult cached;
    if (loadOcrRegionCacheFile(key, cached))
        return cached;

    OcrBlockResult result =
        performOcrBlocksUncached(image, languageCodes, mode, nullptr);
    if (result.errorMessage.isEmpty() && !result.regions.isEmpty())
        saveOcrRegionCacheFile(key, result);
    return result;
}

OcrBlockResult MainWindow::performOcrBlocksUncached(const QImage &image,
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

    // 先判断版面：纯色背景上的纯文字（网页/文档截图）直接整页 OCR，
    // 不做气泡/块检测、背景归一化等预处理；带图案/图画背景的漫画才走检测流程。
    const PageStyleAnalysis style = analyzePageStyle(image);
    if (diagnostics) {
        diagnostics->append(QStringLiteral(
            "Page style: plainText=%1 sharp=%2 backgroundFraction=%3 "
            "midtoneFraction=%4 colorfulness=%5")
            .arg(style.plainTextOnSolidBackground ? QStringLiteral("yes")
                                                  : QStringLiteral("no"))
            .arg(style.sharpText ? QStringLiteral("yes") : QStringLiteral("no"))
            .arg(style.backgroundFraction, 0, 'f', 3)
            .arg(style.midtoneFraction, 0, 'f', 3)
            .arg(style.colorfulness, 0, 'f', 1));
    }
    if (style.plainTextOnSolidBackground) {
        OcrBlockResult plainResult =
            performOcrPlainTextPage(image, languageCodes, diagnostics);
        if (!plainResult.regions.isEmpty())
            return plainResult;
        if (diagnostics) {
            diagnostics->append(QStringLiteral(
                "纯文字整页 OCR 未命中，回退到文字行/块检测流程"));
        }
    }

    // 非日文漫画优先按气泡识别：一个气泡输出一段完整文字，避免气泡内文字被拆成多段。
    // 日文竖排仍走原有的块/列检测 + 气泡合并流程（气泡检测对密集竖排文字不稳定）。
    if (!languageCodes.contains("jpn") && !languageCodes.contains("jpn_vert")) {
        OcrBlockResult bubbleResult =
            performOcrBubbleRegions(image, languageCodes, mode, diagnostics);
        if (!bubbleResult.regions.isEmpty())
            return bubbleResult;
    }

    if (languageCodes.contains("jpn") || languageCodes.contains("jpn_vert")) {
        // 图片分辨率偏小（截图、缩小后的图片）时先自动放大再检测/识别，
        // 否则竖排字形连通域会被最小尺寸过滤掉，导致漏气泡、识别乱码。
        QImage ocrImage = image;
        qreal ocrScale = 1.0;
        const qreal glyphHeight = estimateMedianGlyphHeight(image);
        if (glyphHeight > 0.0 && glyphHeight < 9.0) {
            ocrScale = qBound<qreal>(1.0, 12.0 / glyphHeight, 2.0);
            if (ocrScale > 1.05) {
                ocrImage = image.scaled(qRound(image.width() * ocrScale),
                                        qRound(image.height() * ocrScale),
                                        Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                ocrImage.setDevicePixelRatio(1.0);
            } else {
                ocrScale = 1.0;
            }
        }
        if (diagnostics && ocrScale > 1.0) {
            diagnostics->append(QStringLiteral("Small image upscaled x%1 (glyph=%2px)")
                                    .arg(ocrScale, 0, 'f', 2)
                                    .arg(glyphHeight, 0, 'f', 1));
        }
        OcrBlockResult croppedResult;
        // 横排日文（网页/文档/横排漫画）走文字行检测：能完整识别整行正文与大标题；
        // 行检测没有结果时再回退到原来的块检测流程。
        const bool horizontalJapanese =
            languageCodes.contains("jpn") && !languageCodes.contains("jpn_vert");
        if (horizontalJapanese) {
            croppedResult = performOcrTextLinesFromOpenCv(
                ocrImage, languageCodes, mode, diagnostics);
        }
        if (croppedResult.regions.isEmpty()) {
            croppedResult = performOcrBlocksFromOpenCvCandidates(
                ocrImage, languageCodes, mode, diagnostics);
        }
        if (ocrScale > 1.0) {
            const auto mapBack = [ocrScale](const QRect &rect) {
                return QRect(qRound(rect.x() / ocrScale), qRound(rect.y() / ocrScale),
                             qRound(rect.width() / ocrScale),
                             qRound(rect.height() / ocrScale));
            };
            for (OcrTextRegion &region : croppedResult.regions) {
                region.bounds = mapBack(region.bounds);
                if (!region.layoutBounds.isEmpty())
                    region.layoutBounds = mapBack(region.layoutBounds);
                region.sourceGlyphHeight /= ocrScale;
            }
        }
        if (!croppedResult.errorMessage.isEmpty()
            || !croppedResult.regions.isEmpty()) {
            return croppedResult;
        }
    } else if (languageCodes.contains("eng")) {
        OcrBlockResult lineResult = performOcrTextLinesFromOpenCv(
            image, languageCodes, mode, diagnostics);
        if (!lineResult.regions.isEmpty())
            return lineResult;
        if (diagnostics)
            diagnostics->append(QStringLiteral(
                "OpenCV 文字行检测未命中，回退到 Tesseract 整页识别"));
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
    const QString modelDir = resolveTranslationModelDir(translationDir);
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

    QImage inputImage = customImage->getOcrImage();
    if (inputImage.isNull()) {
        return;
    }

    const QString textCacheKey =
        ocrCacheKey(imageContentHash(inputImage), languageCodes,
                    QStringLiteral("text"), 0);

    // 命中磁盘 OCR 结果缓存：同一图片与语言之前识别过，直接复用
    QString cachedText;
    if (loadOcrTextCacheFile(textCacheKey, cachedText)) {
        m_preOcrCache = cachedText;
        m_preOcrCacheVersion = version;
        return;
    }

    m_preOcrWatcher->setFuture(QtConcurrent::run(
        [this, image = std::move(inputImage), languageCodes, version, textCacheKey]() {
        try {
            QString errorMessage;
            const QString recognizedText = performOcr(image, languageCodes, errorMessage);
            saveOcrTextCacheFile(textCacheKey, recognizedText);
            // 仅当图像在此期间未发生变化时才写入缓存
            QMetaObject::invokeMethod(this, [this, version, recognizedText]() {
                if (version == m_imageVersion) {
                    m_preOcrCache = recognizedText;
                    m_preOcrCacheVersion = version;
                }
            });
        } catch (const std::exception& e) {
            LOG_ERROR(std::string("Pre-OCR Exception: ") + e.what());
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
    beginImageTranslation(customImage->getOcrImage(), m_currentLanguageCodes,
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
        showFloatingMessage("正在识别文字区域...", 0);
}

void MainWindow::loadTranslationCache()
{
    if (m_translationCacheLoaded)
        return;
    m_translationCacheLoaded = true;
    QFile file(QDir(cacheRootDirectory()).filePath(QStringLiteral("translations.json")));
    if (!file.open(QIODevice::ReadOnly))
        return;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return;
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("schema")).toInt() != kTranslationCacheSchemaVersion)
        return;
    const QJsonObject entries = root.value(QStringLiteral("entries")).toObject();
    for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
        const QString translation = it.value().toString();
        if (!translation.trimmed().isEmpty())
            m_translationCache.insert(it.key(), translation);
    }
}

void MainWindow::saveTranslationCache()
{
    const QDir dir(cacheRootDirectory());
    if (!dir.exists() && !QDir().mkpath(dir.absolutePath()))
        return;
    QJsonObject entries;
    for (auto it = m_translationCache.constBegin(); it != m_translationCache.constEnd(); ++it)
        entries.insert(it.key(), it.value());
    QJsonObject root;
    root.insert(QStringLiteral("schema"), kTranslationCacheSchemaVersion);
    root.insert(QStringLiteral("entries"), entries);
    QSaveFile file(dir.filePath(QStringLiteral("translations.json")));
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (file.commit())
        m_translationCacheDirty = false;
}

bool MainWindow::lookupTranslationCache(const QString &sourceLanguage,
                                        const QString &targetLanguage,
                                        const QString &sourceText,
                                        QString &translation)
{
    if (sourceText.trimmed().isEmpty())
        return false;
    loadTranslationCache();
    const QString key = translationCacheKey(sourceLanguage, targetLanguage, sourceText);
    const auto it = m_translationCache.constFind(key);
    if (it == m_translationCache.constEnd() || it.value().trimmed().isEmpty())
        return false;
    translation = it.value();
    return true;
}

void MainWindow::storeTranslationCache(const QString &sourceLanguage,
                                       const QString &targetLanguage,
                                       const QString &sourceText,
                                       const QString &translation)
{
    if (sourceText.trimmed().isEmpty() || translation.trimmed().isEmpty())
        return;
    loadTranslationCache();
    const QString key = translationCacheKey(sourceLanguage, targetLanguage, sourceText);
    if (m_translationCache.value(key) == translation)
        return;
    m_translationCache.insert(key, translation);
    m_translationCacheDirty = true;
    if (!m_translationCacheSaveTimer) {
        m_translationCacheSaveTimer = new QTimer(this);
        m_translationCacheSaveTimer->setSingleShot(true);
        connect(m_translationCacheSaveTimer, &QTimer::timeout,
                this, &MainWindow::saveTranslationCache);
    }
    m_translationCacheSaveTimer->start(800);
}

bool MainWindow::fillRegionTranslationsFromCache()
{
    if (m_pageTranslationRegions.isEmpty())
        return false;
    const QString sourceLanguage = sourceLanguageForOcr(m_pageTranslationLanguageCodes);
    bool allCached = true;
    for (OcrTextRegion &region : m_pageTranslationRegions) {
        const QString sourceText =
            textForTranslation(region.text, m_pageTranslationLanguageCodes);
        QString cached;
        if (lookupTranslationCache(sourceLanguage, m_pageTranslationTarget,
                                   sourceText, cached)) {
            region.translation = cached;
        } else {
            allCached = false;
        }
    }
    return allCached;
}

void MainWindow::sendImageTranslationRequests()
{
    if (!m_pageTranslationActive)
        return;

    m_pageTranslationRequests.clear();
    m_pageTranslationError.clear();

    // 将所有未命中缓存的文字区域合并成一个批量请求，worker 端会并行翻译整个批次
    QJsonArray batch;
    const QString sourceLanguage = sourceLanguageForOcr(m_pageTranslationLanguageCodes);
    for (int i = 0; i < m_pageTranslationRegions.size(); ++i) {
        const QString sourceText = textForTranslation(
            m_pageTranslationRegions[i].text, m_pageTranslationLanguageCodes);
        QString cached;
        if (lookupTranslationCache(sourceLanguage, m_pageTranslationTarget,
                                   sourceText, cached)) {
            m_pageTranslationRegions[i].translation = cached;
            continue;
        }
        QJsonObject item;
        const quint64 requestId = ++m_translationRequestId;
        item.insert("id", static_cast<qint64>(requestId));
        item.insert("text", sourceText);
        if (!sourceLanguage.isEmpty())
            item.insert("source", sourceLanguage);
        batch.append(item);
        m_pageTranslationRequests.insert(requestId, i);
    }

    if (batch.isEmpty()) {
        // 所有区域都命中翻译缓存：无需启动或等待翻译 worker
        if (!m_pageTranslationRegions.isEmpty()) {
            if (m_translationCacheDirty)
                saveTranslationCache();
            if (m_pageTranslationTextOnly) {
                buildTranslationTextReport();
                finishImageTranslation();
            } else {
                startImageInpainting();
            }
            return;
        }
        finishImageTranslation("没有可翻译的文字区域");
        return;
    }

    if (!m_translationWorkerReady)
        return;
    if (m_translationWorker->state() == QProcess::NotRunning) {
        finishImageTranslation("离线翻译组件未运行");
        return;
    }

    QJsonObject request;
    request.insert("batch", batch);
    request.insert("target", m_pageTranslationTarget);
    if (!sourceLanguage.isEmpty())
        request.insert("source", sourceLanguage);

    const QByteArray payload = QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
    if (m_translationWorker->write(payload) < 0) {
        m_pageTranslationRequests.clear();
        finishImageTranslation("无法向离线翻译组件发送请求");
        return;
    }
    if (!m_pageTranslationSilent)
        showFloatingMessage("正在逐块翻译...", 0);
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
    const QString modelDir = QDir(QCoreApplication::applicationDirPath()).filePath("models");
    m_imageEditWatcher->setFuture(QtConcurrent::run([source, regions, modelDir]() {
        LamaInpainter &inpainter = LamaInpainter::instance();
        if (!inpainter.isReady()) {
            QString modelPath = QDir(modelDir).filePath("lama_fp32.onnx");
            if (!QFileInfo::exists(modelPath))
                modelPath = QDir(modelDir).filePath("model.onnx");
            if (!inpainter.loadModel(modelPath))
                return QImage();
        }

        // 按文字区域逐个裁剪成正方形后修复，避免整页缩到 512 导致文字周围模糊
        // （实测多会话并行会争抢内存带宽且额外会话加载慢，反而更慢，故保持串行）
        QImage working = source.convertToFormat(QImage::Format_RGB888);
        const QRect imageRect = working.rect();
        bool anyProcessed = false;

        for (const OcrTextRegion &region : regions) {
            const QRect bounds = region.bounds.intersected(imageRect);
            if (bounds.isEmpty())
                continue;

            const int margin = qMax(24, qMax(bounds.width(), bounds.height()) / 2);
            int cropSide = qMax(bounds.width(), bounds.height()) + margin * 2;
            cropSide = qMin(cropSide, qMax(imageRect.width(), imageRect.height()));
            cropSide = qMax(cropSide, 32);
            const QPoint center = bounds.center();
            QRect crop(center.x() - cropSide / 2, center.y() - cropSide / 2,
                       cropSide, cropSide);
            if (crop.left() < imageRect.left())
                crop.moveLeft(imageRect.left());
            if (crop.top() < imageRect.top())
                crop.moveTop(imageRect.top());
            if (crop.right() > imageRect.right())
                crop.moveRight(imageRect.right());
            if (crop.bottom() > imageRect.bottom())
                crop.moveBottom(imageRect.bottom());

            const QImage cropImage = working.copy(crop);
            QImage cropMask(crop.size(), QImage::Format_Grayscale8);
            cropMask.fill(0);
            addTextInkMask(cropMask, cropImage, bounds.translated(-crop.topLeft()));

            bool hasMask = false;
            for (int y = 0; y < cropMask.height() && !hasMask; ++y) {
                const uchar *line = cropMask.constScanLine(y);
                for (int x = 0; x < cropMask.width(); ++x) {
                    if (line[x] != 0) {
                        hasMask = true;
                        break;
                    }
                }
            }
            if (!hasMask)
                continue;

            const QImage repaired = inpainter.inpaint(cropImage, cropMask);
            if (repaired.isNull())
                continue;

            QPainter painter(&working);
            painter.drawImage(crop.topLeft(), repaired);
            painter.end();
            anyProcessed = true;
        }

        Q_UNUSED(anyProcessed);
        return working;
    }));
    if (!m_pageTranslationSilent)
        showFloatingMessage("正在修复原文字背景...", 0);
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

        const QColor averageColor =
            estimateRegionBackgroundColor(m_pageTranslationSource, bounds);
        const QColor inkColor = averageColor.value() >= 128 ? Qt::black : Qt::white;

        QFont font(QFontDatabase::systemFont(QFontDatabase::GeneralFont));
        font.setStyleHint(region.serif ? QFont::Serif : QFont::SansSerif);
        font.setBold(region.bold);
        font.setItalic(region.italic);
        const qreal referenceLineHeight =
            region.lineCount > 0
                ? static_cast<qreal>(bounds.height()) / region.lineCount
                : bounds.height();
        // 译文大小贴近原文字号，但不低于可读下限（过小会发糊、不像打印字）
        constexpr int kMinReadablePixelSize = 12;
        const qreal baseSize = region.sourceGlyphHeight > 3.0
                                   ? region.sourceGlyphHeight * 0.82
                                   : referenceLineHeight * 0.45;
        int pixelSize = qMax(kMinReadablePixelSize, qRound(baseSize));
        // 同时限制最大字号不超过气泡宽度的 1/4，避免短句被撑成超大字
        pixelSize = qMin(pixelSize,
                         qMax(kMinReadablePixelSize, qRound(bounds.width() / 4.0)));
        const int flags = Qt::AlignCenter | Qt::TextWordWrap;
        auto measureLayout = [&](const QFont &candidateFont, qreal widthLimit,
                                 qreal *maxLineWidth) {
            QTextLayout layout(displayText, candidateFont);
            QTextOption option;
            option.setAlignment(Qt::AlignCenter);
            option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            layout.setTextOption(option);
            qreal totalHeight = 0.0;
            qreal widest = 0.0;
            layout.beginLayout();
            for (;;) {
                QTextLine line = layout.createLine();
                if (!line.isValid())
                    break;
                line.setLineWidth(widthLimit);
                totalHeight += line.height();
                widest = qMax(widest, line.naturalTextWidth());
            }
            layout.endLayout();
            if (maxLineWidth)
                *maxLineWidth = widest;
            return totalHeight;
        };
        while (pixelSize > kMinReadablePixelSize) {
            font.setPixelSize(pixelSize);
            if (measureLayout(font, qMax(1, bounds.width() - 4), nullptr)
                <= qMax(1, bounds.height() - 4)) {
                break;
            }
            --pixelSize;
        }
        font.setPixelSize(pixelSize);

        // 最小可读字号仍放不下时扩大底板（最多扩到原气泡 1.8 倍，且不超出图片），
        // 不再把字缩到 6~8px 导致发糊
        qreal widestLine = 0.0;
        const qreal textHeight =
            measureLayout(font, qMax(1, bounds.width() - 4), &widestLine);
        const int neededWidth =
            qMax(bounds.width(), static_cast<int>(std::ceil(widestLine)) + 8);
        const int neededHeight =
            qMax(bounds.height(), static_cast<int>(std::ceil(textHeight)) + 8);
        const int drawWidth =
            qMin(neededWidth, qMax(bounds.width(), qRound(bounds.width() * 1.8)));
        const int drawHeight =
            qMin(neededHeight, qMax(bounds.height(), qRound(bounds.height() * 1.8)));
        QRect drawBounds(bounds.center().x() - drawWidth / 2,
                         bounds.center().y() - drawHeight / 2,
                         drawWidth, drawHeight);
        drawBounds = drawBounds.intersected(image.rect());
        if (drawBounds.isEmpty())
            drawBounds = bounds;

        // 回贴前用统计出的纯色背景填盖文字区域，避免渐变/网点/透明背景影响译文可读性
        painter.fillRect(drawBounds, averageColor);
        painter.save();
        painter.setFont(font);
        painter.setPen(inkColor);
        if (region.verticalText && m_pageTranslationTarget == "jpn_Jpan") {
            const int characterCount = displayText.size();
            int rows = 1;
            int columns = characterCount;
            for (int candidateSize = qMin(drawBounds.width(), drawBounds.height());
                 candidateSize > 0; --candidateSize) {
                rows = qMax(1, drawBounds.height() / candidateSize);
                columns = (characterCount + rows - 1) / rows;
                if (columns * candidateSize <= drawBounds.width()) {
                    pixelSize = candidateSize;
                    break;
                }
            }
            rows = qMax(1, qMin(rows, characterCount));
            columns = (characterCount + rows - 1) / rows;
            const qreal cellWidth = static_cast<qreal>(drawBounds.width()) / columns;
            const qreal cellHeight = static_cast<qreal>(drawBounds.height()) / rows;
            font.setPixelSize(qMax(1, qMin(pixelSize,
                                           qRound(qMin(cellWidth, cellHeight) * 0.85))));
            painter.setFont(font);
            for (int index = 0; index < characterCount; ++index) {
                const int column = index / rows;
                const int row = index % rows;
                const QRectF cell(drawBounds.right() - (column + 1) * cellWidth + 1,
                                  drawBounds.top() + row * cellHeight,
                                  cellWidth, cellHeight);
                painter.drawText(cell, Qt::AlignCenter,
                                 displayText.mid(index, 1));
            }
            painter.restore();
            continue;
        }
        painter.drawText(drawBounds, flags, displayText);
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

    // 预览对话框是模态窗口，弹出前先隐藏常驻通知
    hideFloatingMessage();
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
    if (m_translationCacheDirty)
        saveTranslationCache();
    m_applyTranslationButton->setEnabled(true);
    if (m_pageTranslationDiagnostic && !errorMessage.isEmpty())
        m_pageTranslationDiagnosticError = errorMessage;
    hideFloatingMessage();
    if (!m_pageTranslationSilent) {
        if (!errorMessage.isEmpty())
            showFloatingMessage(errorMessage, 3500);
        else if (!m_pageTranslationDiagnostic)
            showFloatingMessage("翻译完成", 1500);
    }
    emit pageTranslationFinished();
}
