#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QGraphicsPixmapItem>
#include <QGraphicsView>
#include <QRadioButton>
#include <QPointF>
#include "QCustomImage.h"
#include "screenshottool.h"
#include <QSpinBox>
#include <QSlider>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QHBoxLayout>
#include <QGraphicsScene>
#include <QProcess>
#include <QDebug>
#include <QTextEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QFontComboBox>
#include <QGroupBox>
#include <QHash>
#include <QFutureWatcher>
#include <QMutex>
#include <QWaitCondition>
#include <QRect>
#include <QSet>
#include <QVector>
#include <QFileInfoList>
#include "enum_mappings.h"
// Tesseract OCR相关头文件
#include <tesseract/baseapi.h>
//#include "apiwindow.h"
//#include "apiwindow_global.h"

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class NotificationWindow;
class AiImageChatDialog;
class BatchImageTranslateWidget;
class QTimer;

struct OcrTextRegion
{
    QRect bounds;
    QRect layoutBounds;
    QString text;
    QString translation;
    qreal angleDegrees = 0.0;
    float confidence = 0.0f;
    int lineCount = 0;
    qreal sourceGlyphHeight = 0.0;
    bool bold = false;
    bool italic = false;
    bool serif = false;
    bool verticalText = false;
};

struct OcrBlockResult
{
    QVector<OcrTextRegion> regions;
    QString errorMessage;
};

enum class OcrPreprocessingMode
{
    Baseline,
    AdaptiveSharpenExperimental,
    EnlargeThenLightSharpen
};

// 多实例 Tesseract 引擎池：带复杂背景的图片检测出多个气泡/文字区域后，
// 由多个 Tesseract 实例并行识别（实例数上限默认 4，按需惰性创建并复用）。
class TessEnginePool
{
public:
    explicit TessEnginePool(int maxInstances = 4);
    ~TessEnginePool();
    TessEnginePool(const TessEnginePool &) = delete;
    TessEnginePool &operator=(const TessEnginePool &) = delete;

    tesseract::TessBaseAPI *acquire(const QStringList &languageCodes, QString &errorMessage);
    void release(tesseract::TessBaseAPI *api);
    int maxInstances() const { return m_maxInstances; }

private:
    struct Entry
    {
        tesseract::TessBaseAPI *api = nullptr;
        QString tessdataPath;
        QString languages;
        bool busy = false;
        bool failed = false;
    };

    QMutex m_mutex;
    QWaitCondition m_condition;
    QVector<Entry> m_entries;
    int m_maxInstances = 4;
};

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();
    void showFloatingMessage(const QString &message, int timeout);
    void hideFloatingMessage();
    QString runOcrPreprocessingDiagnostics(const QImage &image,
                                          const QStringList &languageCodes);
    QString runPageTranslationDiagnostics(const QImage &image,
                                          const QStringList &languageCodes,
                                          const QString &targetLanguage,
                                          const QString &outputPath);
    // 命令行翻译接口：仅做 OCR + 翻译文本，不回贴图片
    QString runTranslationDiagnostics(const QImage &image,
                                      const QStringList &languageCodes,
                                      const QString &targetLanguage);
    QStringList currentOcrLanguageCodes() const;
    QString currentTranslationTarget() const;
    QString translateImageToFile(const QImage &image,
                                 const QStringList &languageCodes,
                                 const QString &targetLanguage,
                                 const QString &outputPath);
    // 界面语言：将整个软件界面文字翻译为所选语言
    void applyUiTranslation(const QString &languageCode);
    void showBatchCompleteNotification();
    // 在头文件中声明槽函数
public slots:
    void updateGraphicsViewColor(QRadioButton* radioButton1, QRadioButton* radioButton2);
    void get_color_signal(const QColor &c);
    void get_refresh();
    void saveImage(); // 修改为接受bool参数
    void startNewDrawingProcess();
    void openImage();
    // 由命令行（如系统「打开方式」）传入图片路径时直接打开
    void openImageFile(const QString &path);
    void anotheringsaveImage();
    void exitApp();
    void showBoundary();
    void hideBoundary();

signals:
    void pageTranslationFinished();

protected:
    void resizeEvent(QResizeEvent *event);
    void showEvent(QShowEvent * /*event*/);
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void on_ocr_clicked();
    void showLanguageSelectionDialog();
    void onImageChanged();
    void startImageTranslation();
    void openImageFolder();
    void showFolderImage(int index);
    void updateFolderStatus();
    bool confirmSaveBeforeReplacingImage();
    void openAiImageDialog();
    void beginAiFreeSelect();
    void activateTextTool();

private:
    void contextMenuEvent(QContextMenuEvent *event);
    bool initializeTesseract(const QStringList &languageCodes, QString &errorMessage);
    QString performOcr(const QImage &image, const QStringList &languageCodes, QString &errorMessage);
    OcrBlockResult performOcrBlocks(
        const QImage &image, const QStringList &languageCodes,
        OcrPreprocessingMode mode = OcrPreprocessingMode::Baseline,
        QStringList *diagnostics = nullptr);
    OcrBlockResult performOcrBlocksUncached(
        const QImage &image, const QStringList &languageCodes,
        OcrPreprocessingMode mode, QStringList *diagnostics);
    OcrBlockResult performOcrBubbleRegions(
        const QImage &image, const QStringList &languageCodes,
        OcrPreprocessingMode mode, QStringList *diagnostics);
    OcrBlockResult performOcrBlocksFromOpenCvCandidates(
        const QImage &image, const QStringList &languageCodes,
        OcrPreprocessingMode mode, QStringList *diagnostics);
    OcrBlockResult performOcrTextLinesFromOpenCv(
        const QImage &image, const QStringList &languageCodes,
        OcrPreprocessingMode mode, QStringList *diagnostics);
    OcrBlockResult performOcrPlainTextPage(
        const QImage &image, const QStringList &languageCodes,
        QStringList *diagnostics);
    void startPreOcr();
    void applyOcrResult(const QString &recognizedText);
    void beginImageTranslation(const QImage &source,
                               const QStringList &languageCodes,
                               const QString &targetLanguage);
    void sendImageTranslationRequests();
    void startImageInpainting();
    void showTranslatedImagePreview(const QImage &image);
    void finishImageTranslation(const QString &errorMessage = QString());
    Ui::MainWindow *ui;
    NotificationWindow *m_notificationWindow = nullptr;
    QPixmap *pix;
    QCustomImage* customImage;
    QGraphicsView* graphicsView;
    QGraphicsScene* scene;

    int viewWidth ;
    int viewHeight ;
    QSlider *slider;
    QLabel *valueLabel;
    QLabel *folderFileNameLabel = nullptr;
    QLabel *folderPositionLabel = nullptr;
    QLabel *folderSizeLabel = nullptr;
    QPushButton *folderPrevButton = nullptr;
    QPushButton *folderNextButton = nullptr;
    QFileInfoList m_folderImages;
    int m_folderImageIndex = -1;
    QTabWidget *tabWidget;
    QHBoxLayout *layout;

    int intred;
    int intblue;
    int intgreen;

    bool foreground_color;
    bool background_color;
    int linewidth;
    QString filename;
    QAction *showBoundaryAction; // "显示边界" 菜单项
    QAction *hideBoundaryAction; // "隐藏边界" 菜单项
    QAction  *showMenuAction;

    ScreenshotTool *screenshotTool; // 截图工具
    AiImageChatDialog *m_aiImageDialog = nullptr;
    BatchImageTranslateWidget *m_batchTranslateWidget = nullptr; // 批量图片翻译回贴控件

    QPushButton *m_textToolButton = nullptr;
    QGroupBox *m_textPanel = nullptr;
    QFontComboBox *m_textFontCombo = nullptr;
    QSpinBox *m_textSizeSpin = nullptr;
    QCheckBox *m_textBoldCheck = nullptr;
    QCheckBox *m_textItalicCheck = nullptr;
    QCheckBox *m_textUnderlineCheck = nullptr;

    QPushButton* close;
    QPushButton* save;
    QPushButton* copy;
    QPushButton* m_applyTranslationButton;
    QTextEdit* text;
    QComboBox* m_translationTargetCombo;
    QProcess* m_translationWorker;
    QByteArray m_translationOutputBuffer;
    QString m_originalOcrText;
    quint64 m_translationRequestId = 0;
    QHash<quint64, int> m_textTranslationRequests;
    QStringList m_textTranslationResults;
    QString m_textTranslationError;
    bool m_translationWorkerReady = false;
    bool m_translationPending = false;
    
    // 当前选中的OCR语言代码列表
    QStringList m_currentLanguageCodes;
    
    QFutureWatcher<void> *m_ocrWatcher;
    QFutureWatcher<void> *m_preOcrWatcher;
    QFutureWatcher<OcrBlockResult> *m_regionOcrWatcher;
    QFutureWatcher<QImage> *m_imageEditWatcher;

    QImage m_pageTranslationSource;
    QVector<OcrTextRegion> m_pageTranslationRegions;
    QHash<quint64, int> m_pageTranslationRequests;
    QSet<quint64> m_retiredPageTranslationRequests;
    QString m_pageTranslationTarget;
    QStringList m_pageTranslationLanguageCodes;
    QString m_pageTranslationError;
    quint64 m_pageTranslationImageVersion = 0;
    bool m_pageTranslationActive = false;
    bool m_pageTranslationWaitingForWorker = false;
    bool m_pageTranslationDiagnostic = false;
    bool m_pageTranslationSilent = false;
    QString m_pageTranslationDiagnosticOutputPath;
    QString m_pageTranslationDiagnosticReport;
    QString m_pageTranslationDiagnosticError;
    bool m_pageTranslationTextOnly = false; // 命令行翻译接口：只输出文本不回贴
    void buildTranslationTextReport();
    bool translateUiTexts(const QStringList &sources, const QString &targetCode,
                          QMap<QString, QString> &translations,
                          QString &errorMessage);
    // 通知窗口消息：收集待翻译文案并按当前界面语言翻译显示
    static QStringList uiNotificationSourceTexts();
    QString translateNotificationText(const QString &message) const;
    QHash<QString, QString> m_notificationTranslations;
    // 界面翻译前保存的原始中文文本，用于重复切换语言
    QHash<QObject *, QString> m_uiOriginalTexts;
    QHash<QObject *, QStringList> m_uiOriginalComboItems;
    QString m_uiOriginalTitle;
    bool m_ocrPanelOpen = false;

    // Tesseract API 实例（作为成员变量，避免重复创建和销毁）
    tesseract::TessBaseAPI* m_tessApi;
    TessEnginePool m_tessPool;
    QString m_tessdataPath;
    QString m_tessLanguages;

    // 预识别缓存与图像版本控制
    QMutex m_tessMutex;
    quint64 m_imageVersion = 0;
    QString m_preOcrCache;
    quint64 m_preOcrCacheVersion = 0;

    // 持久化翻译缓存：按（源语言、目标语言、原文）复用已翻译结果
    bool fillRegionTranslationsFromCache();
    bool lookupTranslationCache(const QString &sourceLanguage,
                                const QString &targetLanguage,
                                const QString &sourceText,
                                QString &translation);
    void storeTranslationCache(const QString &sourceLanguage,
                               const QString &targetLanguage,
                               const QString &sourceText,
                               const QString &translation);
    void loadTranslationCache();
    void saveTranslationCache();
    QHash<QString, QString> m_translationCache;
    QHash<quint64, QString> m_textTranslationSources;
    bool m_translationCacheLoaded = false;
    bool m_translationCacheDirty = false;
    QTimer *m_translationCacheSaveTimer = nullptr;

    void updateOcrControlsGeometry();
    void startTranslationWorker();
    void translateOcrText();
    void sendTranslationRequest();
    void handleTranslationWorkerOutput();
};
#endif // MAINWINDOW_H
