#ifndef AI_IMAGE_CHAT_DIALOG_H
#define AI_IMAGE_CHAT_DIALOG_H

#include <QDialog>
#include <QHash>
#include <QImage>
#include <QRect>
#include <QVector>

class TextToImageAgent;
class QListWidget;
class QLineEdit;
class QSpinBox;
class QTextBrowser;
class QPushButton;
class QGroupBox;
class QCheckBox;

// 一个可用的文生图服务配置（内置预设或用户自定义服务）。
struct AiApiProfile
{
    QString name;      // 列表显示名，同时作为持久化键
    QString provider;
    QString model;
    QString apiKey;
    QString accountId;
    int width = 1024;
    int height = 1024;
    int seed = -1;
    bool needsKey = false;
    bool needsAccount = false;
};

// 文生图聊天窗口：左侧为服务/模型列表（类 QQ 好友列表），
// 右侧为聊天流 + 提示词输入框 + 发送按钮。
// 生成成功后通过 imageGenerated 信号把图片回传给主窗口，直接替换画布（可撤销）。
class AiImageChatDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AiImageChatDialog(QWidget *parent = nullptr);
    ~AiImageChatDialog() override;

    // 由主窗口注入当前画布图片，作为图生图（img2img）的底图。
    void setCanvasImage(const QImage &image);
    // 主窗口自由选框完成后回传选区（原始画布像素坐标）。
    void setSelectedRegion(const QRect &region);

signals:
    void imageGenerated(const QImage &image);
    // 用户点击「自由选框」，请求主窗口进入画布框选模式。
    void freeSelectRequested();

private slots:
    void sendPrompt();
    void onServiceChanged(int row);
    void addCustomService();
    void requestFreeSelect();

private:
    void buildUi();
    void appendHtml(const QString &html);
    void appendMessage(const QString &author, const QString &text,
                       const QString &color);
    void rebuildServiceList();
    void loadApiProfiles();
    void saveApiProfiles() const;
    void rememberCurrentProfile();
    void applyProfile(int row);
    QString configPath() const;

    TextToImageAgent *m_agent;
    QVector<AiApiProfile> m_services;
    int m_currentRow = -1;
    QListWidget *m_serviceList;
    QGroupBox *m_settingsGroup;
    QLineEdit *m_apiKeyEdit;
    QLineEdit *m_accountIdEdit;
    QLineEdit *m_modelEdit;
    QSpinBox *m_widthSpin;
    QSpinBox *m_heightSpin;
    QSpinBox *m_seedSpin;
    QSpinBox *m_concurrencySpin;
    QTextBrowser *m_log;
    QLineEdit *m_promptEdit;
    QPushButton *m_sendButton;
    QCheckBox *m_useCanvasCheck;
    QPushButton *m_freeSelectButton;
    QImage m_canvasImage;
    QRect m_selectedRegion;
    bool m_hasSelectedRegion = false;
};

#endif // AI_IMAGE_CHAT_DIALOG_H
