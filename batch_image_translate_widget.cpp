#include "batch_image_translate_widget.h"

#include "mainwindow.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

BatchImageTranslateWidget::BatchImageTranslateWidget(MainWindow *mainWindow, QWidget *parent)
    : QWidget(parent)
    , m_mainWindow(mainWindow)
{
    m_sourceFolderButton = new QPushButton("源文件夹", this);
    m_startButton = new QPushButton("开始", this);
    m_saveFolderButton = new QPushButton("另存", this);

    m_sourceFolderButton->setToolTip("选择要批量处理的图片所在文件夹");
    m_startButton->setToolTip("开始批量处理");
    m_saveFolderButton->setToolTip("可选：将处理后的回贴图另存到指定文件夹，文件名与源文件相同");

    for (QPushButton *button : {m_sourceFolderButton, m_startButton, m_saveFolderButton}) {
        button->setStyleSheet("QPushButton { background-color:white; }");
        button->setFocusPolicy(Qt::NoFocus);
    }

    auto *buttonLayout = new QHBoxLayout;
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    buttonLayout->setSpacing(2);
    buttonLayout->addWidget(m_sourceFolderButton, 1);
    buttonLayout->addWidget(m_startButton, 0);
    buttonLayout->addWidget(m_saveFolderButton, 0);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 1);
    m_progressBar->setValue(0);
    m_progressBar->setFormat("0 / 0");
    m_progressBar->setTextVisible(true);

    auto *titleLabel = new QLabel(QStringLiteral("图片语言转换"), this);
    titleLabel->setAlignment(Qt::AlignCenter);
    titleLabel->setStyleSheet("font-weight:bold;");

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(2);
    mainLayout->addWidget(titleLabel);
    mainLayout->addLayout(buttonLayout);
    mainLayout->addWidget(m_progressBar);

    connect(m_sourceFolderButton, &QPushButton::clicked,
            this, &BatchImageTranslateWidget::chooseSourceFolder);
    connect(m_saveFolderButton, &QPushButton::clicked,
            this, &BatchImageTranslateWidget::chooseSaveFolder);
    connect(m_startButton, &QPushButton::clicked,
            this, &BatchImageTranslateWidget::startBatch);
}

void BatchImageTranslateWidget::chooseSourceFolder()
{
    const QString folder = QFileDialog::getExistingDirectory(
        this, "选择源文件夹", m_sourceFolder,
        QFileDialog::ShowDirsOnly | QFileDialog::DontUseNativeDialog);
    if (folder.isEmpty())
        return;
    m_sourceFolder = folder;
    m_sourceFolderButton->setText(QDir(folder).dirName());
    m_sourceFolderButton->setToolTip(folder);
}

void BatchImageTranslateWidget::chooseSaveFolder()
{
    const QString folder = QFileDialog::getExistingDirectory(
        this, "选择另存文件夹", m_saveFolder,
        QFileDialog::ShowDirsOnly | QFileDialog::DontUseNativeDialog);
    if (folder.isEmpty())
        return;
    m_saveFolder = folder;
    m_saveFolderButton->setText(QDir(folder).dirName());
    m_saveFolderButton->setToolTip(folder);
}

void BatchImageTranslateWidget::startBatch()
{
    if (m_running)
        return;
    if (m_sourceFolder.isEmpty()) {
        QMessageBox::information(this, "批量翻译", "请先选择源文件夹");
        return;
    }

    m_imageFiles = imageFilesInFolder(m_sourceFolder);
    if (m_imageFiles.isEmpty()) {
        QMessageBox::information(this, "批量翻译", "源文件夹中没有可读取的图片");
        return;
    }
    if (m_mainWindow->currentTranslationTarget().isEmpty()) {
        QMessageBox::information(this, "批量翻译", "请先在主窗口选择译文目标语言");
        return;
    }

    m_currentIndex = 0;
    m_failedCount = 0;
    m_progressBar->setRange(0, m_imageFiles.size());
    m_progressBar->setValue(0);
    m_progressBar->setFormat(QString("0 / %1").arg(m_imageFiles.size()));
    setRunning(true);

    QTimer::singleShot(0, this, &BatchImageTranslateWidget::processNextImage);
}

void BatchImageTranslateWidget::processNextImage()
{
    if (m_currentIndex >= m_imageFiles.size()) {
        setRunning(false);
        m_progressBar->setValue(m_imageFiles.size());
        m_progressBar->setFormat(QString("%1 / %1").arg(m_imageFiles.size()));
        if (m_mainWindow)
            m_mainWindow->showBatchCompleteNotification();
        return;
    }

    const int total = m_imageFiles.size();
    const QString sourcePath = m_imageFiles.at(m_currentIndex);

    QImageReader reader(sourcePath);
    const QImage image = reader.read();
    if (!image.isNull()) {
        const QString outputPath = outputPathFor(sourcePath);
        const QString report = m_mainWindow->translateImageToFile(
            image, m_mainWindow->currentOcrLanguageCodes(),
            m_mainWindow->currentTranslationTarget(), outputPath);
        if (report.startsWith("ERROR:"))
            ++m_failedCount;
    } else {
        ++m_failedCount;
    }

    ++m_currentIndex;
    m_progressBar->setValue(m_currentIndex);
    m_progressBar->setFormat(QString("%1 / %2").arg(m_currentIndex).arg(total));

    QTimer::singleShot(0, this, &BatchImageTranslateWidget::processNextImage);
}

void BatchImageTranslateWidget::setRunning(bool running)
{
    m_running = running;
    m_sourceFolderButton->setEnabled(!running);
    m_startButton->setEnabled(!running);
    m_saveFolderButton->setEnabled(!running);
    m_startButton->setText(running ? "处理中" : "开始");
}

QStringList BatchImageTranslateWidget::imageFilesInFolder(const QString &folderPath) const
{
    const QDir directory(folderPath);
    const QFileInfoList entries = directory.entryInfoList(
        QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
    QStringList files;
    for (const QFileInfo &entry : entries) {
        QImageReader reader(entry.filePath());
        if (reader.canRead())
            files.append(entry.filePath());
    }
    return files;
}

QString BatchImageTranslateWidget::outputPathFor(const QString &sourceFilePath) const
{
    const QString fileName = QFileInfo(sourceFilePath).fileName();
    if (!m_saveFolder.isEmpty())
        return QDir(m_saveFolder).filePath(fileName);
    return sourceFilePath;
}
