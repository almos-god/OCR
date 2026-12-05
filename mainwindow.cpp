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
#include <QJsonDocument>
#include <QJsonObject>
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
#include <QVBoxLayout>
#include <QFontMetrics>
#include <QFontDatabase>
#include <cmath>
#include <memory>
#include "language_selection_dialog.h"
#include "lama_inpainter.h"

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
    connect(m_ocrWatcher, &QFutureWatcher<void>::finished, this, [this]() {
        ui->ocr->setEnabled(true);
    });
    
    // 设置verticalLayoutWidget_2的固定尺寸为宽度160，高度180
    ui->verticalLayoutWidget_2->setFixedSize(160, 180);
    
    // 初始化长宽
    int miderlonger = 1280;
    int miderwider = 720;
    // 设置标题
    setWindowTitle("DrawingPadPro");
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
    viewHeight = this->height()-260; // 获取窗口的高度
    graphicsView->setGeometry(0, 220, viewWidth, viewHeight);

    graphicsView->setStyleSheet("background:transparent;");
    graphicsView->setFrameShape(QFrame::NoFrame); // 设置无边框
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
    statusBar->addPermanentWidget(valueLabel);
    statusBar->addPermanentWidget(slider);
    setStatusBar(statusBar);

    // 连接菜单项的信号和槽
    ui->menu->setIcon(QIcon());
    ui->menu->setTitle("菜单(space)");


    // 为每个 QAction 设置快捷键
    ui->new_window->setShortcut(QKeySequence("Ctrl+N"));  // 新建文件快捷键 Ctrl+N
    ui->open_file->setShortcut(QKeySequence("Ctrl+O"));  // 打开文件快捷键 Ctrl+O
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
    connect(ui->set, &QPushButton::clicked, this, &MainWindow::on_language_selection_triggered);
    ui->set->setGeometry(viewWidth-40,0,viewWidth,40);

    connect(ui->undo, &QAction::triggered, this, [this]() {
        int result = customImage->undoimage();
        if (result == -1) {
            QMessageBox::information(this, "信息", "已是最后一个.");
        }
        this->get_refresh();
    });

    connect(ui->redo, &QAction::triggered, this, [this]() {
        int result = customImage->redoimage();
        if (result == -1) {
            QMessageBox::information(this, "信息", "已是第一个.");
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
        // 设置 customImage 的图像
        customImage->setimage(this->screenshotTool->getScreenshotImage());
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
    viewHeight = this->height()-260; // 获取窗口的高度

    graphicsView->setGeometry(0, 220, viewWidth, viewHeight);
    // 设置 text 控件的位置和大小
    this->text->setGeometry(viewWidth, 220, viewWidth, viewHeight-25);
    updateOcrControlsGeometry();
    // 使用 Lambda 表达式连接按钮的点击事件
    connect(this->close, &QPushButton::clicked, [this]() {
        ui->ocr->setDown(false); // 将 close 按钮设为弹起状态
        viewWidth=(this->width());
        this->text->setGeometry(viewWidth, 220, viewWidth, viewHeight-25);
        updateOcrControlsGeometry();
        graphicsView->setGeometry(0, 220, viewWidth, viewHeight);
        qDebug() << "Close button is unchecked.";
        this->get_refresh();
    });

    connect(this->save, &QPushButton::clicked, [this]() {
        ui->ocr->setDown(true); // 将 close 按钮设为状态
        QString fileName = QFileDialog::getSaveFileName(this, "Save File", "", "Text Files (*.txt)"); // 打开文件保存对话框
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
        ui->ocr->setDown(true); // 将 close 按钮设为状态
        QClipboard *clipboard = QApplication::clipboard();
        clipboard->setText(this->text->toPlainText()); // 将 text 的内容复制到剪切板
        qDebug() << "Text copied to clipboard.";
    });
    connect(m_translationTargetCombo, qOverload<int>(&QComboBox::currentIndexChanged),
            this, [this](int index) {
        ++m_translationRequestId;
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
    const int bottom = ui->ocr->isDown() ? 220 + viewHeight - 25 : viewHeight - 25;

    if (!ui->ocr->isDown()) {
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

    QJsonObject request;
    request.insert("id", static_cast<qint64>(m_translationRequestId));
    request.insert("text", m_originalOcrText);
    request.insert("target", m_translationTargetCombo->currentData().toString());
    m_translationWorker->write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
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
                    startImageInpainting();
                } else {
                    finishImageTranslation(m_pageTranslationError);
                }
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

    viewHeight = this->height()-260; // 获取窗口的高度

    if(ui->ocr->isDown())
    {
        viewWidth=(this->width())/2;
        this->text->setGeometry(viewWidth, 220, viewWidth, viewHeight-25);
    }
    else
    {
        viewWidth=(this->width());
        this->text->setGeometry(viewWidth, 220, viewWidth, viewHeight-25);
    }
    updateOcrControlsGeometry();
    graphicsView->setGeometry(0, 220, viewWidth, viewHeight);
    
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
                }
            });
        }
    }

    for (int i = 0; i < ui->gridLayout_2->count(); ++i) {
        QLayoutItem *item = ui->gridLayout_2->itemAt(i);
        if (QPushButton *button = qobject_cast<QPushButton*>(item->widget())) {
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
            this->filename = QFileDialog::getSaveFileName(this, "Save Image", "", fileFilter);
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

    this->filename = QFileDialog::getSaveFileName(this, "Save anothering Image", "", fileFilter);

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
    QProcess *process = new QProcess(this);
    // 假设画图板程序在当前目录下，根据实际情况修改路径
    process->start("drawing.exe");
}
// 在cpp文件中实现openImage
void MainWindow::openImage()
{
    // 询问用户是否保存修改
    QMessageBox::StandardButton reply = QMessageBox::question(this, "Save Changes", "是否保存修改？",
                                                              QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
    if (reply == QMessageBox::Yes) {
        QString fileFilter = "Image Files (*.png *.jpg *.bmp);;All Files (*)";
        if (this->filename.isNull()) {
            this->filename = QFileDialog::getSaveFileName(this, "Save Image", "", fileFilter);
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
    } else  if(reply==QMessageBox::Cancel){
        return;
    }
    QString fileFilter = "Image Files (*.png *.jpg *.bmp);;All Files (*)";
    this->filename = QFileDialog::getOpenFileName(this, "Open Image", "", fileFilter);
    if (this->filename.isEmpty()) {
        QMessageBox::warning(this, "Error", "No file selected.");
        return;
    }
    QImage Image = QImage(this->filename);
    if (Image.isNull()) {
        QMessageBox::warning(this, "Error", "Failed to load the image.");
    } else {
        customImage->setimage(Image);
        startPreOcr();
    }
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
 * @param timeout 显示时长（毫秒），超时后自动关闭
 *
 * 功能说明：
 * - 创建半透明背景的浮动提示框
 * - 根据文本内容自动调整大小
 * - 在窗口中央偏上位置显示
 * - 超时后自动销毁
 */
void MainWindow::showFloatingMessage(const QString &message, int timeout) {
    // 创建浮动提示框
    QLabel *floatingMessage = new QLabel(this);

    // 设置提示文本和样式
    floatingMessage->setText(message);
    floatingMessage->setStyleSheet(
        "QLabel {"
        "background-color: white; border: 1px solid black; padding: 5px;"
        "   font-weight: bold;"                          // 粗体字
        "   font-size: 14px;"                            // 字体大小
        "}"
        );

    // 设置文本居中对齐和自动换行
    floatingMessage->setAlignment(Qt::AlignCenter);
    floatingMessage->setWordWrap(true);  // 启用自动换行

    // 计算自适应大小
    // 获取文本的理想大小，并添加边距
    QFontMetrics fontMetrics(floatingMessage->font());
    QRect textRect = fontMetrics.boundingRect(
        0, 0,
        this->width() * 0.6,  // 最大宽度为窗口宽度的60%
        0,                    // 高度不限
        Qt::TextWordWrap,     // 支持换行
        message
        );

    // 设置提示框大小（文本大小 + 内边距）
    int width = textRect.width() + 40;   // 文本宽度 + 左右内边距
    int height = textRect.height() + 30; // 文本高度 + 上下内边距

    // 限制最小和最大尺寸 - 修正类型转换问题
    int maxWidth = static_cast<int>(this->width() * 0.7);   // 转换为int类型
    int maxHeight = static_cast<int>(this->height() * 0.3); // 转换为int类型

    width = qMax(200, qMin(width, maxWidth));      // 最小200px，最大窗口70%宽度
    height = qMax(60, qMin(height, maxHeight));    // 最小60px，最大窗口30%高度

    // 计算居中位置（窗口中央偏上20%位置）
    int x = (this->width() - width) / 2;
    int y = this->height() * 0.3 - height / 2;  // 在窗口30%高度位置居中

    // 设置提示框位置和大小
    floatingMessage->setGeometry(x, y, width, height);

    // 设置窗口属性
    floatingMessage->setWindowFlags(Qt::FramelessWindowHint | Qt::ToolTip);  // 无边框，工具提示样式
    floatingMessage->setAttribute(Qt::WA_ShowWithoutActivating);             // 显示时不激活窗口

    // 显示提示框
    floatingMessage->show();
    floatingMessage->raise();   // 置于顶层
    floatingMessage->activateWindow();  // 激活窗口确保可见

    // 设置定时器，超时后自动关闭并销毁提示框
    QTimer::singleShot(timeout, floatingMessage, &QLabel::deleteLater);

    // 可选：添加淡出动画效果（如果timeout足够长）
    if (timeout > 500) {
        QPropertyAnimation *animation = new QPropertyAnimation(floatingMessage, "windowOpacity", floatingMessage);
        animation->setDuration(500);
        animation->setStartValue(1.0); // 起始完全不透明
        animation->setEndValue(0.0);   // 结束完全透明

        // 在定时器结束前500ms启动淡出动画
        QTimer::singleShot(timeout - 500, animation, [animation]() {
            animation->start(QAbstractAnimation::DeleteWhenStopped);
        });
    }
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
void MainWindow::on_language_selection_triggered()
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
}

void MainWindow::on_ocr_clicked() {
    if (m_ocrWatcher->isRunning()) {
        showFloatingMessage("正在识别，请稍候...", 1000);
        return;
    }

    // 1. UI 布局调整逻辑
    if (!ui->ocr->isDown()) {
        ui->ocr->setDown(true);
        viewWidth = this->width() / 2;
        graphicsView->setGeometry(0, 220, viewWidth, viewHeight);
        this->text->setGeometry(viewWidth, 220, viewWidth, viewHeight - 25);
        updateOcrControlsGeometry();
        this->get_refresh();
        customImage->update();
    }

    this->text->clear();
    m_originalOcrText.clear();
    ++m_translationRequestId;
    m_translationPending = false;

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
    QMutexLocker locker(&m_tessMutex);

    if (!initializeTesseract(languageCodes, errorMessage)) {
        return QString();
    }

    m_tessApi->SetPageSegMode(tesseract::PageSegMode::PSM_AUTO);

    QImage grayImage = image.convertToFormat(QImage::Format_Grayscale8);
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

OcrBlockResult MainWindow::performOcrBlocks(const QImage &image,
                                            const QStringList &languageCodes)
{
    OcrBlockResult result;
    if (image.isNull()) {
        result.errorMessage = "识别失败：图片为空";
        return result;
    }

    QMutexLocker locker(&m_tessMutex);
    if (!initializeTesseract(languageCodes, result.errorMessage))
        return result;

    m_tessApi->SetPageSegMode(tesseract::PageSegMode::PSM_AUTO);
    const QImage grayImage = image.convertToFormat(QImage::Format_Grayscale8);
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

    const auto level = tesseract::PageIteratorLevel::RIL_TEXTLINE;
    iterator->Begin();
    do {
        if (iterator->Empty(level))
            continue;

        std::unique_ptr<char[]> lineText(iterator->GetUTF8Text(level));
        if (!lineText)
            continue;

        OcrTextRegion region;
        region.text = QString::fromUtf8(lineText.get()).trimmed();
        if (region.text.isEmpty())
            continue;

        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
        if (!iterator->BoundingBox(level, &left, &top, &right, &bottom))
            continue;

        region.bounds = QRect(left, top, right - left, bottom - top)
                            .intersected(image.rect());
        if (region.bounds.isEmpty())
            continue;
        region.confidence = iterator->Confidence(level);

        int x1 = 0;
        int y1 = 0;
        int x2 = 0;
        int y2 = 0;
        if (iterator->Baseline(level, &x1, &y1, &x2, &y2)) {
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

    return result;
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
    if (m_pageTranslationActive) {
        showFloatingMessage("图片翻译正在处理中，请稍候...", 1500);
        return;
    }
    if (m_translationTargetCombo->currentIndex() <= 0) {
        showFloatingMessage("请先选择译文目标语言", 2000);
        return;
    }

    m_pageTranslationSource = customImage->getImage();
    if (m_pageTranslationSource.isNull()) {
        showFloatingMessage("当前没有可处理的图片", 2000);
        return;
    }

    m_pageTranslationActive = true;
    m_pageTranslationWaitingForWorker = false;
    m_pageTranslationRequests.clear();
    m_pageTranslationRegions.clear();
    m_pageTranslationError.clear();
    m_pageTranslationTarget = m_translationTargetCombo->currentData().toString();
    m_pageTranslationImageVersion = m_imageVersion;
    m_applyTranslationButton->setEnabled(false);

    const QImage image = m_pageTranslationSource;
    const QStringList languages = m_currentLanguageCodes;
    m_regionOcrWatcher->setFuture(QtConcurrent::run([this, image, languages]() {
        return performOcrBlocks(image, languages);
    }));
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
        request.insert("text", m_pageTranslationRegions[i].text);
        request.insert("target", m_pageTranslationTarget);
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
        {
            QPainter painter(&mask);
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::white);
            for (const OcrTextRegion &region : regions) {
                painter.drawRect(region.bounds.adjusted(-4, -4, 4, 4)
                                    .intersected(source.rect()));
            }
        }

        LamaInpainter &inpainter = LamaInpainter::instance();
        if (!inpainter.isReady() && !inpainter.loadModel(modelPath))
            return QImage();
        return inpainter.inpaint(source, mask);
    }));
    showFloatingMessage("正在修复原文字背景...", 2000);
}

void MainWindow::showTranslatedImagePreview(const QImage &image)
{
    QImage translatedImage = image.convertToFormat(QImage::Format_ARGB32);
    QPainter painter(&translatedImage);
    painter.setRenderHint(QPainter::TextAntialiasing);

    for (const OcrTextRegion &region : m_pageTranslationRegions) {
        if (region.translation.trimmed().isEmpty())
            continue;

        const QRect bounds = region.bounds.adjusted(1, 1, -1, -1);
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
        int pixelSize = qMax(8, static_cast<int>(bounds.height() * 0.8));
        const QRect textBounds(0, 0, qMax(1, bounds.width() - 4),
                               qMax(1, bounds.height() - 4));
        const int flags = Qt::AlignCenter | Qt::TextWordWrap;
        while (pixelSize > 8) {
            font.setPixelSize(pixelSize);
            const QSize measuredSize = QFontMetrics(font)
                                           .boundingRect(textBounds, flags,
                                                        region.translation).size();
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
        painter.translate(bounds.center());
        painter.rotate(qBound(-90.0, region.angleDegrees, 90.0));
        painter.drawText(QRect(-bounds.width() / 2, -bounds.height() / 2,
                               bounds.width(), bounds.height()),
                         flags, region.translation);
        painter.restore();
    }
    painter.end();

    QDialog previewDialog(this);
    previewDialog.setWindowTitle("译文回贴预览");
    auto *layout = new QVBoxLayout(&previewDialog);
    auto *imageLabel = new QLabel(&previewDialog);
    imageLabel->setAlignment(Qt::AlignCenter);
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
    if (!errorMessage.isEmpty())
        showFloatingMessage(errorMessage, 3500);
}
