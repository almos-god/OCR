#ifndef TEXT_TO_IMAGE_AGENT_H
#define TEXT_TO_IMAGE_AGENT_H

#include <QObject>
#include <QImage>
#include <QHash>
#include <QList>
#include <QPointer>
#include <QSet>
#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QTimer>

class QNetworkReply;
class QNetworkRequest;
class QUrl;

// 一次文生图请求的输入参数。
struct TextToImageRequest
{
    QString id;                 // 内部唯一 id，由调用方生成
    QString provider;           // 服务标识：pollinations / aihorde / sensenova / modelscope / cloudflare / veida
    QString model;              // 具体模型 id
    QString prompt;
    int width = 1024;
    int height = 1024;
    int seed = -1;              // -1 表示随机
    QString apiKey;             // 需要 Key/Token 的服务使用
    QString accountId;          // Cloudflare Workers AI 需要
    QImage initImage;           // 非空时按“图生图”提交（原图 + prompt 一起送）
    int retries = 0;            // 已自动重试次数
    qint64 retryAfterMs = 0;    // 单调时钟下最早可再次派发的时间戳（0 表示立即可发）
};

// 一个正在轮询的异步任务（AI-Horde / Veida 等先提交后查询的服务）。
struct TextToImageJob
{
    TextToImageRequest request;
    QString remoteId;           // 服务端返回的任务 id
    int pollCount = 0;
    int lastQueuePos = -1;      // 最近一次上报的队列位置，用于避免每 2 秒刷屏
    int resubmitCount = 0;      // 任务在服务端失效后已自动重新提交的次数
    QPointer<QNetworkReply> submitReply;
    QPointer<QNetworkReply> pollReply;
};

// 文生图 Agent：
//  1. 所有网络 I/O 都在 QNetworkAccessManager 事件循环里异步完成，不阻塞主线程；
//  2. 内置“提交队列 + 并发上限 + 每服务最小间隔”，把免费服务低频额度尽量占住，
//     又避免短时间集中请求触发 429/封禁；
//  3. 提交型服务（AI-Horde / Veida）提交成功即释放本地并发槽位，后台继续轮询取图。
class TextToImageAgent : public QObject
{
    Q_OBJECT

public:
    explicit TextToImageAgent(QObject *parent = nullptr);

    void generate(const TextToImageRequest &request);
    void cancelAll();
    void setMaxConcurrent(int count);

signals:
    // 请求已真正发出（对排队型服务表示已经“占住”了服务端队列）
    void submitted(const QString &message);
    // 本地排队、尺寸修正、轮询等中间状态
    void status(const QString &message);
    // 成功生成图片
    void imageReady(const QImage &image, const QString &description);
    // 文本类返回
    void text(const QString &message);
    // 失败信息（带 HTTP 状态码与响应摘要）
    void error(const QString &message);

private:
    void dispatch();
    void finishRequest(const QString &id);

    void startPollinations(const TextToImageRequest &req);
    void startHorde(const TextToImageRequest &req, int resubmitCount = 0);
    void startSenseNova(const TextToImageRequest &req);
    void startModelScope(const TextToImageRequest &req);
    void startCloudflare(const TextToImageRequest &req);
    void startVeida(const TextToImageRequest &req);

    void handleHordeSubmitFinished(const QString &id);
    void pollHordeJob(const QString &id);
    void handleHordeStatusFinished(const QString &id);

    void handleVeidaSubmitFinished(const QString &id);
    void pollVeidaJob(const QString &id);
    void handleVeidaStatusFinished(const QString &id);

    void downloadImage(const QUrl &url, const QString &requestId,
                       const QString &description, int attempt = 0);
    void deliverImage(const QString &id, const QImage &image, const QString &description);
    void deliverText(const QString &id, const QString &message);
    void deliverError(const QString &id, const QString &message, bool transient = false);
    QString errorFromReply(QNetworkReply *reply, const QString &service);
    QString formatError(const QString &service, int status, const QString &networkError,
                        const QString &body) const;

    void applyCommonHeaders(QNetworkRequest &request);
    static int clampSize(int value, int minValue, int maxValue);
    static QString imageToDataUri(const QImage &image);

    QNetworkAccessManager m_nam;
    QList<TextToImageRequest> m_pending;
    QSet<QString> m_active;
    QHash<QString, TextToImageRequest> m_activeRequests; // 在途请求，供失败自动重试
    QHash<QString, TextToImageJob> m_hordeJobs;
    QHash<QString, TextToImageJob> m_veidaJobs;
    QHash<QString, qint64> m_lastDispatchMs;
    QHash<QString, int> m_providerIntervalMs;
    int m_maxConcurrent = 4;
    int m_maxRetries = 2; // 瞬时失败（网络/繁忙/下载解析）最多自动重试次数
    QTimer m_dispatchTimer;
    QTimer m_pollTimer;
    QElapsedTimer m_clock;
};

#endif // TEXT_TO_IMAGE_AGENT_H
