#include "lama_inpainter.h"

#include <QDebug>
#include <QByteArray>
#include <QPainter>
#include <algorithm>
#include <cstring>
#include <vector>

namespace {

// 对二值 mask（>0.5 视为 1）做方形核膨胀，覆盖文字抗锯齿边缘，避免修复后残留描边。
void dilateMask(std::vector<float> &mask, int width, int height, int radius)
{
    if (radius <= 0)
        return;
    std::vector<float> out(mask.size(), 0.0f);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (mask[y * width + x] > 0.5f) {
                for (int dy = -radius; dy <= radius; ++dy) {
                    for (int dx = -radius; dx <= radius; ++dx) {
                        const int ny = y + dy;
                        const int nx = x + dx;
                        if (nx >= 0 && nx < width && ny >= 0 && ny < height)
                            out[ny * width + nx] = 1.0f;
                    }
                }
            }
        }
    }
    mask.swap(out);
}

// 对 mask 做分离式 box blur（多次迭代近似高斯），生成 0~1 连续羽化 alpha。
// 用于输出阶段把 LaMa 结果与原图按 alpha 混合，使修复区边缘平滑过渡、mask 外保持原图颜色。
void featherMask(std::vector<float> &mask, int width, int height, int radius, int iterations)
{
    if (radius <= 0 || iterations <= 0)
        return;
    std::vector<float> tmp(mask.size());
    for (int it = 0; it < iterations; ++it) {
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                float sum = 0.0f;
                int cnt = 0;
                for (int dx = -radius; dx <= radius; ++dx) {
                    const int nx = x + dx;
                    if (nx >= 0 && nx < width) {
                        sum += mask[y * width + nx];
                        ++cnt;
                    }
                }
                tmp[y * width + x] = sum / static_cast<float>(cnt);
            }
        }
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                float sum = 0.0f;
                int cnt = 0;
                for (int dy = -radius; dy <= radius; ++dy) {
                    const int ny = y + dy;
                    if (ny >= 0 && ny < height) {
                        sum += tmp[ny * width + x];
                        ++cnt;
                    }
                }
                mask[y * width + x] = sum / static_cast<float>(cnt);
            }
        }
    }
}

} // namespace

LamaInpainter &LamaInpainter::instance()
{
    static LamaInpainter inst;
    return inst;
}

LamaInpainter::~LamaInpainter()
{
    releaseSession();
}

#ifdef OCR_HAVE_ONNXRUNTIME

void LamaInpainter::releaseSession()
{
    if (!api_)
        return;
    if (session_) {
        api_->ReleaseSession(session_);
        session_ = nullptr;
    }
    if (sessionOptions_) {
        api_->ReleaseSessionOptions(sessionOptions_);
        sessionOptions_ = nullptr;
    }
    if (env_) {
        api_->ReleaseEnv(env_);
        env_ = nullptr;
    }
    // allocator_ 为默认分配器单例，禁止释放。
}

bool LamaInpainter::loadModel(const QString &modelPath)
{
    releaseSession();

    api_ = OrtGetApiBase()->GetApi(ORT_API_VERSION);
    if (!api_)
        return false;

    auto fail = [this](const char *what) -> bool {
        qWarning() << "lama loadModel 失败:" << what;
        releaseSession();
        return false;
    };

    OrtStatus *status = api_->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "lama_inpainter", &env_);
    if (status) {
        if (const char *m = api_->GetErrorMessage(status)) qWarning() << m;
        api_->ReleaseStatus(status);
        return fail("CreateEnv");
    }

    status = api_->CreateSessionOptions(&sessionOptions_);
    if (status) {
        api_->ReleaseStatus(status);
        return fail("CreateSessionOptions");
    }
    api_->SetIntraOpNumThreads(sessionOptions_, 4);
    api_->SetSessionGraphOptimizationLevel(sessionOptions_, ORT_ENABLE_ALL);

#ifdef _WIN32
    // Windows 下 ONNX Runtime 的路径参数为宽字符
    const std::wstring pathWide = modelPath.toStdWString();
    status = api_->CreateSession(env_, pathWide.c_str(), sessionOptions_, &session_);
#else
    const QByteArray pathUtf8 = modelPath.toUtf8();
    status = api_->CreateSession(env_, pathUtf8.constData(), sessionOptions_, &session_);
#endif
    if (status) {
        if (const char *m = api_->GetErrorMessage(status)) qWarning() << m;
        api_->ReleaseStatus(status);
        return fail("CreateSession");
    }

    api_->GetAllocatorWithDefaultOptions(&allocator_);

    size_t nIn = 0, nOut = 0;
    api_->SessionGetInputCount(session_, &nIn);
    api_->SessionGetOutputCount(session_, &nOut);

    char *name = nullptr;
    if (api_->SessionGetInputName(session_, 0, allocator_, &name) == nullptr && name) {
        inputNameImage_ = name;
        api_->AllocatorFree(allocator_, name);
    } else {
        inputNameImage_ = "image";
    }

    name = nullptr;
    if (nIn > 1 && api_->SessionGetInputName(session_, 1, allocator_, &name) == nullptr && name) {
        inputNameMask_ = name;
        api_->AllocatorFree(allocator_, name);
    } else {
        inputNameMask_ = "mask";
    }

    name = nullptr;
    if (api_->SessionGetOutputName(session_, 0, allocator_, &name) == nullptr && name) {
        outputName_ = name;
        api_->AllocatorFree(allocator_, name);
    } else {
        outputName_ = "painted_image";
    }

    qInfo() << "LaMa 模型加载成功:" << modelPath
            << "输入" << nIn << "输出" << nOut
            << "输入名" << inputNameImage_.c_str() << "/" << inputNameMask_.c_str()
            << "输出名" << outputName_.c_str();
    return true;
}

bool LamaInpainter::isReady() const
{
    return session_ != nullptr && api_ != nullptr;
}

QImage LamaInpainter::inpaint(const QImage &image, const QImage &maskGray)
{
    if (!isReady() || image.isNull() || maskGray.isNull())
        return QImage();

    const int W = kModelSize;
    const int H = kModelSize;
    const int HW = H * W;

    OrtValue *inputImg = nullptr;
    OrtValue *inputMask = nullptr;
    OrtValue *output = nullptr;
    OrtMemoryInfo *memInfo = nullptr;

    auto fail = [&](const char *what) -> QImage {
        qWarning() << "lama inpaint 失败:" << what;
        if (inputImg) api_->ReleaseValue(inputImg);
        if (inputMask) api_->ReleaseValue(inputMask);
        if (output) api_->ReleaseValue(output);
        if (memInfo) api_->ReleaseMemoryInfo(memInfo);
        return QImage();
    };

    if (image.size() != maskGray.size())
        return fail("image and mask dimensions do not match");

    // Fit the page into the model canvas without distorting its aspect ratio.
    const QImage source = image.convertToFormat(QImage::Format_RGB888);
    if (source.isNull())
        return fail("image convertToFormat");
    const qreal scale = qMin(static_cast<qreal>(W) / source.width(),
                             static_cast<qreal>(H) / source.height());
    const QSize fittedSize(qMax(1, qRound(source.width() * scale)),
                           qMax(1, qRound(source.height() * scale)));
    const QRect fittedRect((W - fittedSize.width()) / 2,
                           (H - fittedSize.height()) / 2,
                           fittedSize.width(), fittedSize.height());
    QImage img(W, H, QImage::Format_RGB888);
    img.fill(source.pixel(0, 0));
    {
        QPainter painter(&img);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(fittedRect, source);
    }

    std::vector<float> inputTensor(3 * HW);
    for (int y = 0; y < H; ++y) {
        const uchar *line = img.constScanLine(y);
        for (int x = 0; x < W; ++x) {
            inputTensor[0 * HW + y * W + x] = line[x * 3 + 0] / 255.0f; // R
            inputTensor[1 * HW + y * W + x] = line[x * 3 + 1] / 255.0f; // G
            inputTensor[2 * HW + y * W + x] = line[x * 3 + 2] / 255.0f; // B
        }
    }

    // Scale the mask through the same fitted rectangle so its coordinates stay aligned.
    const QImage sourceMask = maskGray.convertToFormat(QImage::Format_Grayscale8);
    if (sourceMask.isNull())
        return fail("mask convertToFormat");
    QImage mask(W, H, QImage::Format_Grayscale8);
    mask.fill(0);
    {
        QPainter painter(&mask);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
        painter.drawImage(fittedRect, sourceMask);
    }

    std::vector<float> maskTensor(HW, 0.0f);
    for (int y = 0; y < H; ++y) {
        const uchar *line = mask.constScanLine(y);
        for (int x = 0; x < W; ++x) {
            if (line[x] > 0)
                maskTensor[y * W + x] = 1.0f;
        }
    }
    dilateMask(maskTensor, W, H, 4);

    // 生成羽化 alpha（膨胀后的二值 mask 模糊），用于输出阶段与原图混合
    std::vector<float> alpha = maskTensor;
    featherMask(alpha, W, H, 3, 3);

    // 3. 构造 tensor
    OrtStatus *status = api_->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &memInfo);
    if (status) {
        api_->ReleaseStatus(status);
        return fail("CreateCpuMemoryInfo");
    }

    const int64_t imgShape[4] = {1, 3, H, W};
    const int64_t maskShape[4] = {1, 1, H, W};

    status = api_->CreateTensorWithDataAsOrtValue(
        memInfo, inputTensor.data(), inputTensor.size() * sizeof(float),
        imgShape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &inputImg);
    if (status) {
        api_->ReleaseStatus(status);
        return fail("CreateTensor image");
    }

    status = api_->CreateTensorWithDataAsOrtValue(
        memInfo, maskTensor.data(), maskTensor.size() * sizeof(float),
        maskShape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &inputMask);
    if (status) {
        api_->ReleaseStatus(status);
        return fail("CreateTensor mask");
    }

    // 4. 推理
    const char *inputNames[2] = {inputNameImage_.c_str(), inputNameMask_.c_str()};
    const OrtValue *inputs[2] = {inputImg, inputMask};
    const char *outputNames[1] = {outputName_.c_str()};

    status = api_->Run(session_, nullptr, inputNames, inputs, 2, outputNames, 1, &output);
    if (status) {
        if (const char *m = api_->GetErrorMessage(status)) qWarning() << m;
        api_->ReleaseStatus(status);
        return fail("Run");
    }

    // 5. 取输出并写回 QImage
    float *outData = nullptr;
    status = api_->GetTensorMutableData(output, reinterpret_cast<void **>(&outData));
    if (status) {
        api_->ReleaseStatus(status);
        return fail("GetTensorMutableData");
    }

    // 不同来源的 LaMa ONNX 模型输出量纲不同：有的为 0~1，有的为 0~255，按最大值自动判断
    float maxOutput = 0.0f;
    const int64_t totalValues = static_cast<int64_t>(3) * HW;
    for (int64_t i = 0; i < totalValues; ++i)
        maxOutput = std::max(maxOutput, outData[i]);
    const float outputScale = maxOutput > 2.0f ? (1.0f / 255.0f) : 1.0f;

    QImage result(W, H, QImage::Format_RGB888);
    for (int y = 0; y < H; ++y) {
        uchar *line = result.scanLine(y);
        for (int x = 0; x < W; ++x) {
            float r = outData[0 * HW + y * W + x] * outputScale;
            float g = outData[1 * HW + y * W + x] * outputScale;
            float b = outData[2 * HW + y * W + x] * outputScale;
            r = std::min(1.0f, std::max(0.0f, r));
            g = std::min(1.0f, std::max(0.0f, g));
            b = std::min(1.0f, std::max(0.0f, b));
            line[x * 3 + 0] = static_cast<uchar>(r * 255.0f);
            line[x * 3 + 1] = static_cast<uchar>(g * 255.0f);
            line[x * 3 + 2] = static_cast<uchar>(b * 255.0f);
        }
    }

    QImage alphaImage(W, H, QImage::Format_Grayscale8);
    for (int y = 0; y < H; ++y) {
        uchar *line = alphaImage.scanLine(y);
        for (int x = 0; x < W; ++x)
            line[x] = static_cast<uchar>(alpha[y * W + x] * 255.0f);
    }

    api_->ReleaseValue(inputImg);
    api_->ReleaseValue(inputMask);
    api_->ReleaseValue(output);
    api_->ReleaseMemoryInfo(memInfo);

    // Crop away model padding before scaling back to the original page dimensions.
    const QImage restored = result.copy(fittedRect).scaled(
        image.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QImage fullAlpha = alphaImage.copy(fittedRect).scaled(
        image.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QImage composite(image.size(), QImage::Format_RGB888);
    for (int y = 0; y < image.height(); ++y) {
        const uchar *sourceLine = source.constScanLine(y);
        const uchar *restoredLine = restored.constScanLine(y);
        const uchar *alphaLine = fullAlpha.constScanLine(y);
        uchar *outputLine = composite.scanLine(y);
        for (int x = 0; x < image.width(); ++x) {
            const float a = alphaLine[x] / 255.0f;
            for (int channel = 0; channel < 3; ++channel) {
                outputLine[x * 3 + channel] = static_cast<uchar>(
                    restoredLine[x * 3 + channel] * a
                    + sourceLine[x * 3 + channel] * (1.0f - a));
            }
        }
    }
    return composite;
}

#else

void LamaInpainter::releaseSession()
{
}

bool LamaInpainter::loadModel(const QString &modelPath)
{
    Q_UNUSED(modelPath);
    qWarning() << "LaMa 图像修复不可用：当前平台未链接 ONNX Runtime";
    return false;
}

bool LamaInpainter::isReady() const
{
    return false;
}

QImage LamaInpainter::inpaint(const QImage &image, const QImage &maskGray)
{
    Q_UNUSED(image);
    Q_UNUSED(maskGray);
    return QImage();
}

#endif