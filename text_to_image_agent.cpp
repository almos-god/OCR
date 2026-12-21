#include "text_to_image_agent.h"

#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

#include <vector>
#ifdef OCR_HAVE_WEBP
#include <webp/decode.h>
#endif
#ifdef OCR_HAVE_OPENCV
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#endif

TextToImageAgent::TextToImageAgent(QObject *parent)
    : QObject(parent)
{
    m_clock.start();

    // 免费服务低频额度：Pollinations 匿名层 45s/网络/张（402 FREE_LIMIT 实测，无法绕过）；
    // Horde/Veida 匿名池 429 会静默退避，间隔调到 1s 以尽快占位重试。
    m_providerIntervalMs.insert(QStringLiteral("pollinations"), 45000);
    m_providerIntervalMs.insert(QStringLiteral("aihorde"), 250);
    m_providerIntervalMs.insert(QStringLiteral("veida"), 250);

    // 派发定时器尽量短：只要并发有空位且额度允许，几乎立即把请求发出去。
    m_dispatchTimer.setInterval(50);
    connect(&m_dispatchTimer, &QTimer::timeout, this, &TextToImageAgent::dispatch);

    m_pollTimer.setInterval(2000);
    connect(&m_pollTimer, &QTimer::timeout, this, [this]() {
        for (const QString &id : m_hordeJobs.keys())
            pollHordeJob(id);
        for (const QString &id : m_veidaJobs.keys())
            pollVeidaJob(id);
        if (m_hordeJobs.isEmpty() && m_veidaJobs.isEmpty())
            m_pollTimer.stop();
    });
}

void TextToImageAgent::setMaxConcurrent(int count)
{
    m_maxConcurrent = qBound(1, count, 16);
    dispatch();
}

void TextToImageAgent::cancelAll()
{
    m_pending.clear();
    m_active.clear();
    m_hordeJobs.clear();
    m_veidaJobs.clear();
    if (m_dispatchTimer.isActive())
        m_dispatchTimer.stop();
    if (m_pollTimer.isActive())
        m_pollTimer.stop();
}

void TextToImageAgent::generate(const TextToImageRequest &request)
{
    if (request.prompt.trimmed().isEmpty()) {
        emit error(QStringLiteral("提示词不能为空"));
        return;
    }
    m_pending.append(request);
    dispatch();
    if (!m_active.contains(request.id))
        emit status(QStringLiteral("已加入本地队列，等待并发/服务限频窗口…"));
}

void TextToImageAgent::dispatch()
{
    while (!m_pending.isEmpty() && m_active.size() < m_maxConcurrent) {
        int chosen = -1;
        for (int i = 0; i < m_pending.size(); ++i) {
            const TextToImageRequest &r = m_pending.at(i);
            // 尚未到自动重试时间，先跳过，让后面已就绪的请求先发。
            if (r.retryAfterMs > m_clock.elapsed())
                continue;
            const int interval = m_providerIntervalMs.value(r.provider, 0);
            const qint64 last = m_lastDispatchMs.value(r.provider, -1);
            if (interval <= 0 || last < 0 || (m_clock.elapsed() - last) >= interval) {
                chosen = i;
                break;
            }
        }
        if (chosen < 0)
            break;

        TextToImageRequest req = m_pending.takeAt(chosen);
        m_lastDispatchMs.insert(req.provider, m_clock.elapsed());
        m_active.insert(req.id);
        m_activeRequests.insert(req.id, req);

        if (req.provider == QLatin1String("pollinations"))
            startPollinations(req);
        else if (req.provider == QLatin1String("aihorde"))
            startHorde(req);
        else if (req.provider == QLatin1String("sensenova"))
            startSenseNova(req);
        else if (req.provider == QLatin1String("modelscope"))
            startModelScope(req);
        else if (req.provider == QLatin1String("cloudflare"))
            startCloudflare(req);
        else if (req.provider == QLatin1String("veida"))
            startVeida(req);
        else
            deliverError(req.id, QStringLiteral("未知的文生图服务：%1").arg(req.provider));
    }

    if (!m_pending.isEmpty() && !m_dispatchTimer.isActive())
        m_dispatchTimer.start();
    else if (m_pending.isEmpty() && m_active.isEmpty() && m_dispatchTimer.isActive())
        m_dispatchTimer.stop();
}

void TextToImageAgent::finishRequest(const QString &id)
{
    m_active.remove(id);
    m_activeRequests.remove(id);
    dispatch();
}

void TextToImageAgent::deliverImage(const QString &id, const QImage &image,
                                    const QString &description)
{
    emit imageReady(image, description);
    finishRequest(id);
}

void TextToImageAgent::deliverText(const QString &id, const QString &message)
{
    emit text(message);
    finishRequest(id);
}

void TextToImageAgent::deliverError(const QString &id, const QString &message, bool transient)
{
    // 瞬时失败（网络抖动 / 服务繁忙 / 下载解析失败）自动退回队列，稍后重发，
    // 避免用户手动重新点一次。免费服务低频额度由 provider 间隔继续兜底。
    if (transient && m_activeRequests.contains(id)) {
        TextToImageRequest req = m_activeRequests.take(id);
        if (req.retries < m_maxRetries) {
            req.retries++;
            const int delayMs = 1500 * (1 << (req.retries - 1)); // 1.5s / 3s
            req.retryAfterMs = m_clock.elapsed() + delayMs;
            m_active.remove(id);
            m_pending.append(req);
            emit status(QStringLiteral("%1\n将在 %2 秒后自动重试（第 %3/%4 次）")
                            .arg(message)
                            .arg(delayMs / 1000.0, 0, 'f', 1)
                            .arg(req.retries)
                            .arg(m_maxRetries));
            if (!m_dispatchTimer.isActive())
                m_dispatchTimer.start();
            return;
        }
    }
    emit error(message);
    finishRequest(id);
}

void TextToImageAgent::applyCommonHeaders(QNetworkRequest &request)
{
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("TraeOCR/1.0 (Qt6 image client)"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
}

QString TextToImageAgent::errorFromReply(QNetworkReply *reply, const QString &service)
{
    const int status =
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString networkError = reply->error() != QNetworkReply::NoError
                                     ? reply->errorString()
                                     : QString();
    const QString body = QString::fromUtf8(reply->readAll()).trimmed();
    return formatError(service, status, networkError, body);
}

QString TextToImageAgent::formatError(const QString &service, int status,
                                      const QString &networkError,
                                      const QString &body) const
{
    // 免费服务通常返回 JSON：{"error":{"code":..,"message":..}}，
    // 优先展示其中的 code + message，避免把 fixUrl 等长字段整段糊到界面。
    QString detail;
    const QJsonObject root = QJsonDocument::fromJson(body.toUtf8()).object();
    const QJsonObject errorObj = root.value(QStringLiteral("error")).toObject();
    if (!errorObj.isEmpty()) {
        const QString code = errorObj.value(QStringLiteral("code")).toString();
        const QString msg = errorObj.value(QStringLiteral("message")).toString();
        if (!msg.isEmpty())
            detail = code.isEmpty() ? msg : QStringLiteral("%1：%2").arg(code, msg);
    }
    if (detail.isEmpty()) {
        detail = body;
        if (detail.size() > 300)
            detail = detail.left(300) + QStringLiteral("…");
    }

    QString message = QStringLiteral("%1 请求失败（HTTP %2）").arg(service).arg(status);
    if (!networkError.isEmpty())
        message += QStringLiteral("：%1").arg(networkError);
    if (!detail.isEmpty())
        message += QStringLiteral("\n响应：%1").arg(detail);
    return message;
}

int TextToImageAgent::clampSize(int value, int minValue, int maxValue)
{
    return qBound(minValue, value, maxValue);
}

QString TextToImageAgent::imageToDataUri(const QImage &image)
{
    if (image.isNull())
        return {};
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
}

// 本项目只打包了 jpeg/gif/ico 的 Qt 图片插件，而 AI-Horde 等返回的是 WebP，
// QImage::fromData 会解不出来。系统自带 libwebp，这里统一兜底解码。
static QImage decodeImageBytes(const QByteArray &raw)
{
    if (raw.isEmpty())
        return QImage();

    QImage image = QImage::fromData(raw);
    if (!image.isNull())
        return image;

#ifdef OCR_HAVE_WEBP
    // WebP 兜底（Qt 可能未打包 webp 图片插件，直接走系统 libwebp）。
    int width = 0;
    int height = 0;
    const auto *src = reinterpret_cast<const uint8_t *>(raw.constData());
    const auto len = static_cast<size_t>(raw.size());
    if (WebPGetInfo(src, len, &width, &height) && width > 0 && height > 0) {
        uint8_t *rgba = WebPDecodeRGBA(src, len, &width, &height);
        if (rgba) {
            image = QImage(rgba, width, height, QImage::Format_RGBA8888).copy();
            WebPFree(rgba);
            return image;
        }
    }
#endif

#ifdef OCR_HAVE_OPENCV
    // OpenCV 兜底：覆盖 PNG/JPEG/WebP/BMP/TIFF 等，且不依赖 Qt 图片插件。
    const std::vector<uchar> buf(raw.constData(), raw.constData() + raw.size());
    cv::Mat mat = cv::imdecode(buf, cv::IMREAD_UNCHANGED);
    if (!mat.empty()) {
        if (mat.channels() == 4)
            cv::cvtColor(mat, mat, cv::COLOR_BGRA2RGBA);
        else if (mat.channels() == 3)
            cv::cvtColor(mat, mat, cv::COLOR_BGR2RGB);

        QImage::Format fmt;
        if (mat.channels() == 4)
            fmt = QImage::Format_RGBA8888;
        else if (mat.channels() == 3)
            fmt = QImage::Format_RGB888;
        else
            fmt = QImage::Format_Grayscale8;

        image = QImage(mat.data, mat.cols, mat.rows,
                       static_cast<int>(mat.step), fmt).copy();
        return image;
    }
#endif

    return QImage();
}

void TextToImageAgent::downloadImage(const QUrl &url, const QString &requestId,
                                     const QString &description, int attempt)
{
    QNetworkRequest request(url);
    applyCommonHeaders(request);
    QNetworkReply *reply = m_nam.get(request);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, requestId, description, url, attempt]() {
                const int httpStatus =
                    reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const QString networkError = reply->error() != QNetworkReply::NoError
                                                 ? reply->errorString()
                                                 : QString();
                const QByteArray bytes = reply->readAll();
                reply->deleteLater();

                const bool failed = (httpStatus >= 400 || !networkError.isEmpty());
                const QImage image = failed ? QImage() : decodeImageBytes(bytes);
                if (!image.isNull()) {
                    deliverImage(requestId, image, description);
                    return;
                }

                // 下载/解析失败自动重试，避免因 CDN 抖动误报。
                if (attempt < m_maxRetries) {
                    const int delayMs = 1500 * (attempt + 1);
                    emit status(QStringLiteral("%1 图片获取失败，%2 秒后自动重试（第 %3/%4 次）")
                                    .arg(description)
                                    .arg(delayMs / 1000.0, 0, 'f', 1)
                                    .arg(attempt + 1)
                                    .arg(m_maxRetries));
                    QTimer::singleShot(delayMs, this,
                        [this, url, requestId, description, attempt]() {
                            downloadImage(url, requestId, description, attempt + 1);
                        });
                    return;
                }

                const QString message =
                    formatError(QStringLiteral("图片下载"), httpStatus, networkError,
                                QString::fromUtf8(bytes));
                deliverError(requestId, message.isEmpty() || !failed
                                             ? QStringLiteral("图片下载后无法解析")
                                             : message);
            });
}

// ---------------------------------------------------------------------------
// ① Pollinations.ai：免注册，直接 GET 出图，响应体即图片。
// ---------------------------------------------------------------------------
void TextToImageAgent::startPollinations(const TextToImageRequest &req)
{
    const QString encodedPrompt =
        QString::fromUtf8(QUrl::toPercentEncoding(req.prompt));
    QUrl url(QStringLiteral("https://image.pollinations.ai/prompt/%1")
                 .arg(encodedPrompt));

    QUrlQuery query;
    query.addQueryItem(QStringLiteral("model"), req.model);
    query.addQueryItem(QStringLiteral("width"), QString::number(req.width));
    query.addQueryItem(QStringLiteral("height"), QString::number(req.height));
    if (req.seed >= 0)
        query.addQueryItem(QStringLiteral("seed"), QString::number(req.seed));
    query.addQueryItem(QStringLiteral("nologo"), QStringLiteral("true"));
    url.setQuery(query);

    QNetworkRequest request(url);
    applyCommonHeaders(request);
    QNetworkReply *reply = m_nam.get(request);

    emit submitted(QStringLiteral("已向 Pollinations 提交请求（%1，%2×%3）")
                       .arg(req.model)
                       .arg(req.width)
                       .arg(req.height));
    connect(reply, &QNetworkReply::finished, this, [this, reply, req]() {
        if (reply->error() != QNetworkReply::NoError) {
            deliverError(req.id, errorFromReply(reply, QStringLiteral("Pollinations")),
                         /*transient=*/true);
            reply->deleteLater();
            return;
        }
        const QByteArray bytes = reply->readAll();
        reply->deleteLater();
        const QImage image = decodeImageBytes(bytes);
        if (image.isNull()) {
            deliverError(req.id, QStringLiteral("Pollinations 返回内容无法解析为图片"));
            return;
        }
        deliverImage(req.id, image, QStringLiteral("Pollinations · %1").arg(req.model));
    });
}

// ---------------------------------------------------------------------------
// ② AI-Horde：可选 API Key（匿名用 0000000000），先提交任务再轮询状态。
// ---------------------------------------------------------------------------
void TextToImageAgent::startHorde(const TextToImageRequest &req, int resubmitCount)
{
    TextToImageRequest normalized = req;
    if (normalized.width > 512 || normalized.height > 512) {
        normalized.width = 512;
        normalized.height = 512;
        emit status(QStringLiteral("AI-Horde 已自动调整为 512×512"));
    }

    const QString apiKey = normalized.apiKey.trimmed().isEmpty()
                               ? QStringLiteral("0000000000")
                               : normalized.apiKey.trimmed();
    QNetworkRequest request(
        QUrl(QStringLiteral("https://aihorde.net/api/v2/generate/async")));
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/json"));
    request.setRawHeader("apikey", apiKey.toUtf8());
    applyCommonHeaders(request);

    QJsonObject params;
    params.insert(QStringLiteral("width"), normalized.width);
    params.insert(QStringLiteral("height"), normalized.height);
    params.insert(QStringLiteral("n"), 1);
    if (!normalized.initImage.isNull()) {
        // AI-Horde 的 img2img：source_image 为 base64 data URI，denoising_strength
        // 控制保留原图的比例（0.6 = 保留较多、适度修改）。
        params.insert(QStringLiteral("source_image"),
                      imageToDataUri(normalized.initImage));
        // 0.75：保留底图整体结构的同时，更偏向提示词描述，避免“要小路却冒出个人”。
        params.insert(QStringLiteral("denoising_strength"), 0.75);
    }

    QJsonArray models;
    models.append(normalized.model);

    QJsonObject body;
    body.insert(QStringLiteral("prompt"), normalized.prompt);
    body.insert(QStringLiteral("params"), params);
    body.insert(QStringLiteral("models"), models);

    QNetworkReply *reply =
        m_nam.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));

    TextToImageJob job;
    job.request = normalized;
    job.resubmitCount = resubmitCount;
    job.submitReply = reply;
    m_hordeJobs.insert(normalized.id, job);

    emit submitted(QStringLiteral("已向 AI-Horde 提交排队请求（%1，512×512）")
                       .arg(normalized.model));
    connect(reply, &QNetworkReply::finished, this,
            [this, id = normalized.id]() { handleHordeSubmitFinished(id); });
}

void TextToImageAgent::handleHordeSubmitFinished(const QString &id)
{
    if (!m_hordeJobs.contains(id))
        return;
    TextToImageJob &job = m_hordeJobs[id];
    QNetworkReply *reply = job.submitReply;
    if (!reply) {
        m_hordeJobs.remove(id);
        return;
    }
    job.submitReply.clear();

    if (reply->error() != QNetworkReply::NoError) {
        deliverError(id, errorFromReply(reply, QStringLiteral("AI-Horde 提交")));
        reply->deleteLater();
        m_hordeJobs.remove(id);
        return;
    }
    const QByteArray data = reply->readAll();
    reply->deleteLater();

    const QString remoteId =
        QJsonDocument::fromJson(data).object().value(QStringLiteral("id")).toString();
    if (remoteId.isEmpty()) {
        deliverError(id, QStringLiteral("AI-Horde 提交返回异常：%1")
                             .arg(QString::fromUtf8(data)));
        m_hordeJobs.remove(id);
        return;
    }

    job.remoteId = remoteId;
    emit status(QStringLiteral("AI-Horde 已进入队列，任务 id：%1").arg(remoteId));

    // 提交成功即释放本地并发槽位，后台继续轮询，不占用“占位”名额。
    finishRequest(id);
    if (!m_pollTimer.isActive())
        m_pollTimer.start();
    pollHordeJob(id);
}

void TextToImageAgent::pollHordeJob(const QString &id)
{
    if (!m_hordeJobs.contains(id))
        return;
    TextToImageJob &job = m_hordeJobs[id];
    if (job.remoteId.isEmpty())
        return;
    if (job.pollReply && job.pollReply->isRunning())
        return;

    // 排队型服务：不因“排队超时”重排。重排等于把任务重新丢回队尾，只会越等越靠后；
    // 改为持续轮询，直到任务完成 / 失败 / 被服务端取消。
    job.pollCount++;
    QNetworkRequest request(QUrl(
        QStringLiteral("https://aihorde.net/api/v2/generate/status/%1")
            .arg(job.remoteId)));
    const QString apiKey = job.request.apiKey.trimmed().isEmpty()
                               ? QStringLiteral("0000000000")
                               : job.request.apiKey.trimmed();
    request.setRawHeader("apikey", apiKey.toUtf8());
    applyCommonHeaders(request);
    QNetworkReply *reply = m_nam.get(request);
    job.pollReply = reply;
    connect(reply, &QNetworkReply::finished, this,
            [this, id]() { handleHordeStatusFinished(id); });
}

void TextToImageAgent::handleHordeStatusFinished(const QString &id)
{
    if (!m_hordeJobs.contains(id))
        return;
    TextToImageJob &job = m_hordeJobs[id];
    QNetworkReply *reply = job.pollReply;
    if (!reply) {
        m_hordeJobs.remove(id);
        return;
    }
    job.pollReply.clear();

    if (reply->error() != QNetworkReply::NoError) {
        const int httpStatus =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (httpStatus == 404) {
            // 任务在服务端已不存在（匿名账号排队中被回收/过期）。此时没有“排队位置”可丢，
            // 自动重新提交有限次数，避免让用户手动再点一次。
            reply->deleteLater();
            if (job.resubmitCount < 2) {
                emit status(QStringLiteral("AI-Horde 任务已失效，自动重新提交（第 %1/2 次）")
                                .arg(job.resubmitCount + 1));
                TextToImageRequest retry = job.request;
                m_hordeJobs.remove(id);
                startHorde(retry, job.resubmitCount + 1);
                return;
            }
            deliverError(id, QStringLiteral("AI-Horde 任务已失效（不存在或已过期），请重新生成"));
            m_hordeJobs.remove(id);
            return;
        }
        if (httpStatus != 429) // 429 表示匿名队列暂时满，静默等待下次轮询
            emit status(errorFromReply(reply, QStringLiteral("AI-Horde 查询状态")));
        reply->deleteLater();
        return;
    }
    const QByteArray data = reply->readAll();
    reply->deleteLater();

    const QJsonObject obj = QJsonDocument::fromJson(data).object();
    if (obj.value(QStringLiteral("faulted")).toBool()) {
        deliverError(id, QStringLiteral("AI-Horde 任务执行失败"));
        m_hordeJobs.remove(id);
        return;
    }
    if (obj.value(QStringLiteral("cancelled")).toBool()) {
        deliverError(id, QStringLiteral("AI-Horde 任务已被服务端取消"));
        m_hordeJobs.remove(id);
        return;
    }
    if (obj.contains(QStringLiteral("is_possible"))
        && !obj.value(QStringLiteral("is_possible")).toBool()) {
        deliverError(id, QStringLiteral("AI-Horde 当前没有可执行该模型的在线工人"));
        m_hordeJobs.remove(id);
        return;
    }
    if (!obj.value(QStringLiteral("done")).toBool()) {
        const int queuePos = obj.value(QStringLiteral("queue_position")).toInt(-1);
        if (queuePos != job.lastQueuePos) {
            job.lastQueuePos = queuePos;
            if (queuePos == 0) {
                emit status(QStringLiteral("AI-Horde 任务已分配工人，正在生成…"));
            } else if (queuePos > 0) {
                QString info = QStringLiteral("AI-Horde 排队中：第 %1 位").arg(queuePos);
                const int waitTime = obj.value(QStringLiteral("wait_time")).toInt(-1);
                const int workers = obj.value(QStringLiteral("worker_count")).toInt(-1);
                if (waitTime >= 0)
                    info += QStringLiteral("，预计等待约 %1 秒").arg(waitTime);
                if (workers >= 0)
                    info += QStringLiteral("（在线工人 %1）").arg(workers);
                emit status(info);
            }
        }
        return;
    }

    const QJsonArray generations =
        obj.value(QStringLiteral("generations")).toArray();
    if (generations.isEmpty()) {
        deliverError(id, QStringLiteral("AI-Horde 任务完成但未返回图片"));
        m_hordeJobs.remove(id);
        return;
    }
    const QString img =
        generations.first().toObject().value(QStringLiteral("img")).toString();
    if (img.isEmpty()) {
        deliverError(id, QStringLiteral("AI-Horde 返回图片为空"));
        m_hordeJobs.remove(id);
        return;
    }

    const QImage image = decodeImageBytes(QByteArray::fromBase64(img.toLatin1()));
    if (image.isNull()) {
        deliverError(id, QStringLiteral("AI-Horde 图片解码失败"));
        m_hordeJobs.remove(id);
        return;
    }
    deliverImage(id, image, QStringLiteral("AI-Horde · %1").arg(job.request.model));
    m_hordeJobs.remove(id);
}

// ---------------------------------------------------------------------------
// ③ 商汤 SenseNova U1.5 Lite：OpenAI 兼容图像接口，需要 Key。
// ---------------------------------------------------------------------------
void TextToImageAgent::startSenseNova(const TextToImageRequest &req)
{
    if (req.apiKey.trimmed().isEmpty()) {
        deliverError(req.id, QStringLiteral("商汤 SenseNova 需要填写 API Key"));
        return;
    }

    int w = clampSize(req.width, 512, 4096);
    int h = clampSize(req.height, 512, 4096);
    w = w / 32 * 32;
    h = h / 32 * 32;
    if (w != req.width || h != req.height)
        emit status(QStringLiteral("SenseNova 尺寸已修正为 %1×%2（32 的倍数）").arg(w).arg(h));

    QNetworkRequest request(
        QUrl(QStringLiteral("https://token.sensenova.cn/v1/images/generations")));
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/json"));
    request.setRawHeader("Authorization", "Bearer " + req.apiKey.trimmed().toUtf8());
    applyCommonHeaders(request);

    QJsonObject body;
    body.insert(QStringLiteral("model"), req.model);
    body.insert(QStringLiteral("prompt"), req.prompt);
    body.insert(QStringLiteral("size"), QStringLiteral("%1x%2").arg(w).arg(h));
    body.insert(QStringLiteral("watermark"), false);
    body.insert(QStringLiteral("response_format"), QStringLiteral("b64_json"));

    QNetworkReply *reply =
        m_nam.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    emit submitted(QStringLiteral("已向商汤 SenseNova 提交请求（%1，%2×%3）")
                       .arg(req.model)
                       .arg(w)
                       .arg(h));
    connect(reply, &QNetworkReply::finished, this, [this, reply, req]() {
        if (reply->error() != QNetworkReply::NoError) {
            deliverError(req.id, errorFromReply(reply, QStringLiteral("SenseNova")),
                         /*transient=*/true);
            reply->deleteLater();
            return;
        }
        const QByteArray data = reply->readAll();
        reply->deleteLater();

        const QJsonArray arr =
            QJsonDocument::fromJson(data).object().value(QStringLiteral("data")).toArray();
        if (arr.isEmpty()) {
            deliverError(req.id, QStringLiteral("SenseNova 返回为空：%1")
                                     .arg(QString::fromUtf8(data)));
            return;
        }
        const QJsonObject item = arr.first().toObject();
        const QString b64 = item.value(QStringLiteral("b64_json")).toString();
        if (!b64.isEmpty()) {
            const QImage image = decodeImageBytes(QByteArray::fromBase64(b64.toLatin1()));
            if (image.isNull()) {
                deliverError(req.id, QStringLiteral("SenseNova 图片解码失败"));
                return;
            }
            deliverImage(req.id, image, QStringLiteral("SenseNova · %1").arg(req.model));
            return;
        }
        const QString url = item.value(QStringLiteral("url")).toString();
        if (!url.isEmpty()) {
            downloadImage(QUrl(url), req.id, QStringLiteral("SenseNova · %1").arg(req.model));
            return;
        }
        deliverError(req.id, QStringLiteral("SenseNova 返回中未找到图片"));
    });
}

// ---------------------------------------------------------------------------
// ④ 魔搭 ModelScope API-Inference：需要 Token。
// ---------------------------------------------------------------------------
void TextToImageAgent::startModelScope(const TextToImageRequest &req)
{
    if (req.apiKey.trimmed().isEmpty()) {
        deliverError(req.id, QStringLiteral("魔搭 ModelScope 需要填写 API Token"));
        return;
    }

    QNetworkRequest request(QUrl(
        QStringLiteral("https://api-inference.modelscope.cn/v1/images/generations")));
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/json"));
    request.setRawHeader("Authorization", "Bearer " + req.apiKey.trimmed().toUtf8());
    applyCommonHeaders(request);

    QJsonObject body;
    body.insert(QStringLiteral("model"), req.model);
    body.insert(QStringLiteral("prompt"), req.prompt);
    body.insert(QStringLiteral("size"),
                QStringLiteral("%1x%2").arg(req.width).arg(req.height));

    QNetworkReply *reply =
        m_nam.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    emit submitted(QStringLiteral("已向魔搭 ModelScope 提交请求（%1）").arg(req.model));
    connect(reply, &QNetworkReply::finished, this, [this, reply, req]() {
        if (reply->error() != QNetworkReply::NoError) {
            deliverError(req.id, errorFromReply(reply, QStringLiteral("ModelScope")),
                         /*transient=*/true);
            reply->deleteLater();
            return;
        }
        const QByteArray data = reply->readAll();
        reply->deleteLater();

        const QJsonArray arr =
            QJsonDocument::fromJson(data).object().value(QStringLiteral("data")).toArray();
        if (arr.isEmpty()) {
            deliverError(req.id, QStringLiteral("ModelScope 返回为空：%1")
                                     .arg(QString::fromUtf8(data)));
            return;
        }
        const QJsonObject item = arr.first().toObject();
        const QString b64 = item.value(QStringLiteral("b64_json")).toString();
        if (!b64.isEmpty()) {
            const QImage image = decodeImageBytes(QByteArray::fromBase64(b64.toLatin1()));
            if (image.isNull()) {
                deliverError(req.id, QStringLiteral("ModelScope 图片解码失败"));
                return;
            }
            deliverImage(req.id, image, QStringLiteral("ModelScope · %1").arg(req.model));
            return;
        }
        const QString url = item.value(QStringLiteral("url")).toString();
        if (!url.isEmpty()) {
            downloadImage(QUrl(url), req.id, QStringLiteral("ModelScope · %1").arg(req.model));
            return;
        }
        deliverError(req.id, QStringLiteral("ModelScope 返回中未找到图片"));
    });
}

// ---------------------------------------------------------------------------
// ⑤ Cloudflare Workers AI：需要 Account ID + API Token，结果 base64。
// ---------------------------------------------------------------------------
void TextToImageAgent::startCloudflare(const TextToImageRequest &req)
{
    if (req.accountId.trimmed().isEmpty() || req.apiKey.trimmed().isEmpty()) {
        deliverError(req.id, QStringLiteral("Cloudflare Workers AI 需要填写 Account ID 和 API Token"));
        return;
    }
    // Cloudflare Account ID 是 32 位十六进制字符串（在控制台右上角查看），不是模型名。
    static const QRegularExpression accountRe(QStringLiteral("^[0-9a-fA-F]{32}$"));
    if (!accountRe.match(req.accountId.trimmed()).hasMatch()) {
        deliverError(req.id,
                     QStringLiteral("Cloudflare Account ID 格式不对：应为 32 位十六进制"
                                    "（Cloudflare 控制台右上角账户 ID），不是模型名"));
        return;
    }

    const QString modelEncoded =
        QString::fromUtf8(QUrl::toPercentEncoding(req.model));
    const QUrl url(QStringLiteral(
                       "https://api.cloudflare.com/client/v4/accounts/%1/ai/run/%2")
                       .arg(req.accountId.trimmed(), modelEncoded));

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/json"));
    request.setRawHeader("Authorization", "Bearer " + req.apiKey.trimmed().toUtf8());
    applyCommonHeaders(request);

    QJsonObject body;
    body.insert(QStringLiteral("prompt"), req.prompt);

    QNetworkReply *reply =
        m_nam.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    emit submitted(QStringLiteral("已向 Cloudflare Workers AI 提交请求（%1）").arg(req.model));
    connect(reply, &QNetworkReply::finished, this, [this, reply, req]() {
        if (reply->error() != QNetworkReply::NoError) {
            deliverError(req.id, errorFromReply(reply, QStringLiteral("Cloudflare")),
                         /*transient=*/true);
            reply->deleteLater();
            return;
        }
        const QByteArray data = reply->readAll();
        reply->deleteLater();

        const QString image = QJsonDocument::fromJson(data)
                                  .object()
                                  .value(QStringLiteral("result"))
                                  .toObject()
                                  .value(QStringLiteral("image"))
                                  .toString();
        if (image.isEmpty()) {
            deliverError(req.id, QStringLiteral("Cloudflare 返回中未找到图片：%1")
                                     .arg(QString::fromUtf8(data)));
            return;
        }
        const QImage decoded =
            decodeImageBytes(QByteArray::fromBase64(image.toLatin1()));
        if (decoded.isNull()) {
            deliverError(req.id, QStringLiteral("Cloudflare 图片解码失败"));
            return;
        }
        deliverImage(req.id, decoded, QStringLiteral("Cloudflare · %1").arg(req.model));
    });
}

// ---------------------------------------------------------------------------
// ⑥ Veida：需免费 API Key（veida.ai/settings/apikeys），先提交再轮询。
//    0.2 版接口：POST /api/ai/generate + POST /api/ai/query，Authorization: Bearer。
// ---------------------------------------------------------------------------
void TextToImageAgent::startVeida(const TextToImageRequest &req)
{
    const QString apiKey = req.apiKey.trimmed();
    if (apiKey.isEmpty()) {
        deliverError(req.id,
                     QStringLiteral("Veida 需要免费 API Key：请到 "
                                    "https://veida.ai/settings/apikeys 创建，"
                                    "并在「API Key / Token」中填写后重试。"));
        return;
    }

    QNetworkRequest request(QUrl(QStringLiteral("https://veida.ai/api/ai/generate")));
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/json"));
    request.setRawHeader("Authorization", ("Bearer " + apiKey).toUtf8());
    applyCommonHeaders(request);

    QJsonObject options;
    options.insert(QStringLiteral("aspect_ratio"), QStringLiteral("1:1"));
    options.insert(QStringLiteral("size"), QStringLiteral("1:1"));

    QJsonObject body;
    body.insert(QStringLiteral("provider"), QStringLiteral("auto"));
    body.insert(QStringLiteral("mediaType"), QStringLiteral("image"));
    body.insert(QStringLiteral("model"), QStringLiteral("veida-image-v1"));
    body.insert(QStringLiteral("scene"), QStringLiteral("text-to-image"));
    body.insert(QStringLiteral("prompt"), req.prompt);
    body.insert(QStringLiteral("options"), options);

    QNetworkReply *reply =
        m_nam.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));

    TextToImageJob job;
    job.request = req;
    job.request.apiKey = apiKey;
    job.submitReply = reply;
    m_veidaJobs.insert(req.id, job);

    emit submitted(QStringLiteral("已向 Veida 提交请求（%1）").arg(req.model));
    connect(reply, &QNetworkReply::finished, this,
            [this, id = req.id]() { handleVeidaSubmitFinished(id); });
}

void TextToImageAgent::handleVeidaSubmitFinished(const QString &id)
{
    if (!m_veidaJobs.contains(id))
        return;
    TextToImageJob &job = m_veidaJobs[id];
    QNetworkReply *reply = job.submitReply;
    if (!reply) {
        m_veidaJobs.remove(id);
        return;
    }
    job.submitReply.clear();

    if (reply->error() != QNetworkReply::NoError) {
        deliverError(id, errorFromReply(reply, QStringLiteral("Veida 提交")));
        reply->deleteLater();
        m_veidaJobs.remove(id);
        return;
    }
    const QByteArray data = reply->readAll();
    reply->deleteLater();

    const QJsonObject root = QJsonDocument::fromJson(data).object();
    const int code = root.value(QStringLiteral("code")).toInt(-1);
    if (code != 0) {
        const QString message = root.value(QStringLiteral("message")).toString();
        deliverError(id, message.isEmpty()
                             ? QStringLiteral("Veida 提交返回异常：%1")
                                   .arg(QString::fromUtf8(data))
                             : QStringLiteral("Veida 提交失败：%1").arg(message));
        m_veidaJobs.remove(id);
        return;
    }

    const QJsonObject d = root.value(QStringLiteral("data")).toObject();
    if (d.value(QStringLiteral("wall")).toBool()) {
        deliverError(id, QStringLiteral("Veida 额度不足（%1）")
                             .arg(d.value(QStringLiteral("reason"))
                                      .toString(QStringLiteral("quota"))));
        m_veidaJobs.remove(id);
        return;
    }

    const QString remoteId = d.value(QStringLiteral("id")).toString();
    if (remoteId.isEmpty()) {
        deliverError(id, QStringLiteral("Veida 提交返回异常：%1")
                             .arg(QString::fromUtf8(data)));
        m_veidaJobs.remove(id);
        return;
    }

    job.remoteId = remoteId;
    emit status(QStringLiteral("Veida 已进入队列，任务 id：%1").arg(remoteId));

    finishRequest(id);
    if (!m_pollTimer.isActive())
        m_pollTimer.start();
    pollVeidaJob(id);
}

void TextToImageAgent::pollVeidaJob(const QString &id)
{
    if (!m_veidaJobs.contains(id))
        return;
    TextToImageJob &job = m_veidaJobs[id];
    if (job.remoteId.isEmpty())
        return;
    if (job.pollReply && job.pollReply->isRunning())
        return;
    // 排队型服务：持续轮询直到出图 / 失败，不再因查询超时重排。
    job.pollCount++;
    QNetworkRequest request(QUrl(QStringLiteral("https://veida.ai/api/ai/query")));
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/json"));
    request.setRawHeader("Authorization",
                         ("Bearer " + job.request.apiKey.trimmed()).toUtf8());
    applyCommonHeaders(request);

    QJsonObject body;
    body.insert(QStringLiteral("taskId"), job.remoteId);

    QNetworkReply *reply =
        m_nam.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    job.pollReply = reply;
    connect(reply, &QNetworkReply::finished, this,
            [this, id]() { handleVeidaStatusFinished(id); });
}

void TextToImageAgent::handleVeidaStatusFinished(const QString &id)
{
    if (!m_veidaJobs.contains(id))
        return;
    TextToImageJob &job = m_veidaJobs[id];
    QNetworkReply *reply = job.pollReply;
    if (!reply) {
        m_veidaJobs.remove(id);
        return;
    }
    job.pollReply.clear();

    if (reply->error() != QNetworkReply::NoError) {
        emit status(errorFromReply(reply, QStringLiteral("Veida 查询状态")));
        reply->deleteLater();
        return;
    }
    const QByteArray data = reply->readAll();
    reply->deleteLater();

    const QJsonObject root = QJsonDocument::fromJson(data).object();
    const int code = root.value(QStringLiteral("code")).toInt(-1);
    if (code != 0) {
        // 查询途中偶发网络抖动返回非 0，这里不立即判死，留待下一轮重查。
        return;
    }

    const QJsonObject d = root.value(QStringLiteral("data")).toObject();
    const QString status = d.value(QStringLiteral("status")).toString().toLower();
    const QJsonArray images = d.value(QStringLiteral("images")).toArray();
    const QJsonArray cleanImages = d.value(QStringLiteral("cleanImages")).toArray();

    if (!cleanImages.isEmpty()) {
        const QString imageUrl = cleanImages.first().toString();
        if (!imageUrl.isEmpty()) {
            downloadImage(QUrl(imageUrl), id,
                          QStringLiteral("Veida · %1").arg(job.request.model));
            m_veidaJobs.remove(id);
            return;
        }
    }
    if (!images.isEmpty()) {
        const QString imageUrl = images.first().toString();
        if (!imageUrl.isEmpty()) {
            downloadImage(QUrl(imageUrl), id,
                          QStringLiteral("Veida · %1").arg(job.request.model));
            m_veidaJobs.remove(id);
            return;
        }
    }
    if (status == QLatin1String("failed") || status == QLatin1String("error")) {
        deliverError(id, QStringLiteral("Veida 任务被内容过滤拒绝或执行失败"));
        m_veidaJobs.remove(id);
        return;
    }
    // pending / processing：等待下一次轮询。
}
