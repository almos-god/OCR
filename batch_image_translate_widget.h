#ifndef BATCH_IMAGE_TRANSLATE_WIDGET_H
#define BATCH_IMAGE_TRANSLATE_WIDGET_H

#include <QWidget>
#include <QStringList>

class QPushButton;
class QProgressBar;
class MainWindow;

// 批量图片翻译回贴控件：内嵌在主窗口工具区（OCR 按钮右侧），
// 由三个按钮（源文件夹 / 开始 / 另存）加底部进度条组成。
class BatchImageTranslateWidget final : public QWidget
{
    Q_OBJECT

public:
    explicit BatchImageTranslateWidget(MainWindow *mainWindow, QWidget *parent = nullptr);

private slots:
    void chooseSourceFolder();
    void chooseSaveFolder();
    void startBatch();
    void processNextImage();

private:
    void setRunning(bool running);
    QStringList imageFilesInFolder(const QString &folderPath) const;
    QString outputPathFor(const QString &sourceFilePath) const;

    MainWindow *m_mainWindow;
    QPushButton *m_sourceFolderButton;
    QPushButton *m_startButton;
    QPushButton *m_saveFolderButton;
    QProgressBar *m_progressBar;

    QString m_sourceFolder;
    QString m_saveFolder;
    QStringList m_imageFiles;
    int m_currentIndex = 0;
    int m_failedCount = 0;
    bool m_running = false;
};

#endif // BATCH_IMAGE_TRANSLATE_WIDGET_H
