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
#include <QTabWidget>
#include <QHBoxLayout>
#include <QGraphicsScene>
#include <QProcess>
#include <QDebug>
#include <QTextEdit>
#include <QComboBox>
#include <QHash>
#include <QFutureWatcher>
#include <QMutex>
#include <QRect>
#include <QSet>
#include <QVector>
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

struct OcrTextRegion
{
    QRect bounds;
    QRect layoutBounds;
    QString text;
    QString translation;
    qreal angleDegrees = 0.0;
    float confidence = 0.0f;
    int lineCount = 0;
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

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();
    void showFloatingMessage(const QString &message, int timeout);
    QString runOcrPreprocessingDiagnostics(const QImage &image,
                                          const QStringList &languageCodes);
    QString runPageTranslationDiagnostics(const QImage &image,
                                          const QStringList &languageCodes,
                                          const QString &targetLanguage,
                                          const QString &outputPath);
    // 在头文件中声明槽函数
public slots:
    void updateGraphicsViewColor(QRadioButton* radioButton1, QRadioButton* radioButton2);
    void get_color_signal(const QColor &c);
    void get_refresh();
    void saveImage(); // 修改为接受bool参数
    void startNewDrawingProcess();
    void openImage();
    void anotheringsaveImage();
    void exitApp();
    void showBoundary();
    void hideBoundary();

signals:
    void pageTranslationFinished();

protected:
    void resizeEvent(QResizeEvent *event);
    void showEvent(QShowEvent * /*event*/);

private slots:
    void on_ocr_clicked();
    void showLanguageSelectionDialog();
    void onImageChanged();
    void startImageTranslation();

private:
    void contextMenuEvent(QContextMenuEvent *event);
    bool initializeTesseract(const QStringList &languageCodes, QString &errorMessage);
    QString performOcr(const QImage &image, const QStringList &languageCodes, QString &errorMessage);
    OcrBlockResult performOcrBlocks(
        const QImage &image, const QStringList &languageCodes,
        OcrPreprocessingMode mode = OcrPreprocessingMode::Baseline,
        QStringList *diagnostics = nullptr);
    OcrBlockResult performOcrBlocksFromOpenCvCandidates(
        const QImage &image, const QStringList &languageCodes,
        OcrPreprocessingMode mode, QStringList *diagnostics);
    OcrBlockResult performOcrTextLinesFromOpenCv(
        const QImage &image, const QStringList &languageCodes,
        OcrPreprocessingMode mode, QStringList *diagnostics);
    void startPreOcr();
    void applyOcrResult(const QString &recognizedText);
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
    QString m_pageTranslationError;
    quint64 m_pageTranslationImageVersion = 0;
    bool m_pageTranslationActive = false;
    bool m_pageTranslationWaitingForWorker = false;
    bool m_pageTranslationDiagnostic = false;
    QString m_pageTranslationDiagnosticOutputPath;
    QString m_pageTranslationDiagnosticReport;
    QString m_pageTranslationDiagnosticError;
    bool m_ocrPanelOpen = false;

    // Tesseract API 实例（作为成员变量，避免重复创建和销毁）
    tesseract::TessBaseAPI* m_tessApi;
    QString m_tessdataPath;
    QString m_tessLanguages;

    // 预识别缓存与图像版本控制
    QMutex m_tessMutex;
    quint64 m_imageVersion = 0;
    QString m_preOcrCache;
    quint64 m_preOcrCacheVersion = 0;

    void updateOcrControlsGeometry();
    void startTranslationWorker();
    void translateOcrText();
    void sendTranslationRequest();
    void handleTranslationWorkerOutput();
};
#endif // MAINWINDOW_H
