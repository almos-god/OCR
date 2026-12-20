#include "ai_image_chat_dialog.h"

#include "text_to_image_agent.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QTextBrowser>
#include <QUuid>
#include <QVBoxLayout>
#include <QVector>

namespace {

struct Preset
{
    QString provider;
    QString label;
    QString model;
    bool needsKey;
    bool needsAccount;
    int width;
    int height;
};

// 与用户列出的免费/API 服务一一对应，模型 id 可随时在设置里覆盖。
const QVector<Preset> &presets()
{
    static const QVector<Preset> data = {
        {QStringLiteral("pollinations"), QStringLiteral("Pollinations · FLUX（免注册）"),
         QStringLiteral("flux"), false, false, 1024, 1024},
        {QStringLiteral("pollinations"), QStringLiteral("Pollinations · Turbo（免注册）"),
         QStringLiteral("turbo"), false, false, 1024, 1024},
        {QStringLiteral("pollinations"),
         QStringLiteral("Pollinations · Stable Diffusion（免注册）"),
         QStringLiteral("stable-diffusion"), false, false, 1024, 1024},
        {QStringLiteral("aihorde"), QStringLiteral("AI-Horde · Stable Diffusion（可填Key）"),
         QStringLiteral("stable_diffusion"), false, false, 512, 512},
        {QStringLiteral("aihorde"), QStringLiteral("AI-Horde · FLUX Schnell（可填Key）"),
         QStringLiteral("Flux.1-Schnell"), false, false, 512, 512},
        {QStringLiteral("sensenova"), QStringLiteral("商汤 SenseNova · U1.5 Lite（需Key）"),
         QStringLiteral("sensenova-u1.5-lite"), true, false, 1024, 1024},
        {QStringLiteral("modelscope"),
         QStringLiteral("魔搭 ModelScope · FLUX.1-schnell（需Token）"),
         QStringLiteral("AI-ModelScope/FLUX.1-schnell"), true, false, 1024, 1024},
        {QStringLiteral("modelscope"), QStringLiteral("魔搭 ModelScope · Qwen-Image（需Token）"),
         QStringLiteral("Qwen/Qwen-Image"), true, false, 1024, 1024},
        {QStringLiteral("modelscope"), QStringLiteral("魔搭 ModelScope · SDXL-Muse（需Token）"),
         QStringLiteral("AI-ModelScope/sdxl-muse"), true, false, 1024, 1024},
        {QStringLiteral("modelscope"),
         QStringLiteral("魔搭 ModelScope · Z-Image-Turbo（需Token）"),
         QStringLiteral("AI-ModelScope/Z-Image-Turbo"), true, false, 1024, 1024},
        {QStringLiteral("cloudflare"),
         QStringLiteral("Cloudflare · FLUX.1-schnell（需Token）"),
         QStringLiteral("@cf/black-forest-labs/flux-1-schnell"), true, true, 1024, 1024},
        {QStringLiteral("veida"), QStringLiteral("Veida · 免费Key（veida-image-v1）"),
         QStringLiteral("veida-image-v1"), true, false, 1024, 1024},
    };
    return data;
}

} // namespace

AiImageChatDialog::AiImageChatDialog(QWidget *parent)
    : QDialog(parent)
    , m_agent(new TextToImageAgent(this))
{
    setWindowTitle(QStringLiteral("AI 文生图"));
    resize(880, 640);
    buildUi();

    for (int i = 0; i < presets().size(); ++i) {
        const Preset &preset = presets().at(i);
        AiApiProfile profile;
        profile.name = preset.label;
        profile.provider = preset.provider;
        profile.model = preset.model;
        profile.width = preset.width;
        profile.height = preset.height;
        profile.needsKey = preset.needsKey;
        profile.needsAccount = preset.needsAccount;
        m_services.append(profile);
    }

    loadApiProfiles();
    rebuildServiceList();

    connect(m_sendButton, &QPushButton::clicked, this, &AiImageChatDialog::sendPrompt);
    connect(m_freeSelectButton, &QPushButton::clicked, this, &AiImageChatDialog::requestFreeSelect);
    connect(m_promptEdit, &QLineEdit::returnPressed, this, &AiImageChatDialog::sendPrompt);
    connect(m_serviceList, &QListWidget::currentRowChanged,
            this, &AiImageChatDialog::onServiceChanged);

    connect(m_agent, &TextToImageAgent::submitted, this,
            [this](const QString &message) { appendMessage("系统", message, "#6b7280"); });
    connect(m_agent, &TextToImageAgent::status, this,
            [this](const QString &message) { appendMessage("状态", message, "#6b7280"); });
    connect(m_agent, &TextToImageAgent::error, this,
            [this](const QString &message) { appendMessage("错误", message, "#d64545"); });
    connect(m_agent, &TextToImageAgent::text, this,
            [this](const QString &message) { appendMessage("助手", message, "#111827"); });
    connect(m_agent, &TextToImageAgent::imageReady, this,
            [this](const QImage &image, const QString &description) {
                appendMessage("助手",
                              QStringLiteral("%1：已生成图片并载入画布（可撤销）").arg(description),
                              "#111827");
                QImage finalImage = image;
                if (m_hasSelectedRegion && !m_canvasImage.isNull()) {
                    const QRect clip = m_selectedRegion.intersected(
                        QRect(0, 0, m_canvasImage.width(), m_canvasImage.height()));
                    if (!clip.isEmpty()) {
                        finalImage = m_canvasImage;
                        QPainter painter(&finalImage);
                        painter.drawImage(clip, image.scaled(clip.size(),
                                                            Qt::IgnoreAspectRatio,
                                                            Qt::SmoothTransformation));
                        painter.end();
                    }
                }
                emit imageGenerated(finalImage);
            });

    m_serviceList->setCurrentRow(0);
}

AiImageChatDialog::~AiImageChatDialog()
{
    rememberCurrentProfile();
    saveApiProfiles();
}

void AiImageChatDialog::buildUi()
{
    auto *root = new QHBoxLayout(this);

    // 左侧：服务 / 模型列表（类好友列表）。
    auto *left = new QVBoxLayout;
    left->addWidget(new QLabel(QStringLiteral("<b>服务 / 模型</b>"), this));
    m_serviceList = new QListWidget(this);
    m_serviceList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_serviceList->setTextElideMode(Qt::ElideNone);
    m_serviceList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    left->addWidget(m_serviceList, 1);

    auto *addButton = new QPushButton(QStringLiteral("＋ 新增 API"), this);
    addButton->setToolTip(QStringLiteral("添加一个自定义 API 服务，配置会保存到本地二进制文件"));
    left->addWidget(addButton);
    root->addLayout(left);

    connect(addButton, &QPushButton::clicked, this, &AiImageChatDialog::addCustomService);

    // 右侧：设置 + 聊天流 + 输入区。
    auto *right = new QVBoxLayout;

    m_settingsGroup = new QGroupBox(QStringLiteral("生成设置（模型/Key/尺寸）"), this);
    m_settingsGroup->setCheckable(true);
    m_settingsGroup->setChecked(false);
    auto *form = new QFormLayout(m_settingsGroup);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_modelEdit = new QLineEdit(this);
    m_modelEdit->setPlaceholderText(QStringLiteral("模型 id（可覆盖预设值）"));
    form->addRow(QStringLiteral("模型 ID"), m_modelEdit);

    m_apiKeyEdit = new QLineEdit(this);
    m_apiKeyEdit->setEchoMode(QLineEdit::Password);
    m_apiKeyEdit->setPlaceholderText(QStringLiteral("免注册服务可留空"));
    form->addRow(QStringLiteral("API Key / Token"), m_apiKeyEdit);

    m_accountIdEdit = new QLineEdit(this);
    m_accountIdEdit->setPlaceholderText(QStringLiteral("Cloudflare Account ID（仅 Cloudflare 需要）"));
    form->addRow(QStringLiteral("Account ID"), m_accountIdEdit);

    auto *sizeRow = new QHBoxLayout;
    m_widthSpin = new QSpinBox(this);
    m_widthSpin->setRange(256, 4096);
    m_widthSpin->setValue(1024);
    m_heightSpin = new QSpinBox(this);
    m_heightSpin->setRange(256, 4096);
    m_heightSpin->setValue(1024);
    m_seedSpin = new QSpinBox(this);
    m_seedSpin->setRange(-1, 2147483647);
    m_seedSpin->setValue(-1);
    m_seedSpin->setSpecialValueText(QStringLiteral("随机"));
    sizeRow->addWidget(new QLabel(QStringLiteral("宽"), this));
    sizeRow->addWidget(m_widthSpin);
    sizeRow->addWidget(new QLabel(QStringLiteral("高"), this));
    sizeRow->addWidget(m_heightSpin);
    sizeRow->addWidget(new QLabel(QStringLiteral("种子"), this));
    sizeRow->addWidget(m_seedSpin);
    sizeRow->addStretch(1);
    form->addRow(QStringLiteral("尺寸"), sizeRow);

    m_concurrencySpin = new QSpinBox(this);
    m_concurrencySpin->setRange(1, 8);
    m_concurrencySpin->setValue(4);
    m_concurrencySpin->setToolTip(QStringLiteral("同时提交的请求数（占位并发上限）"));
    form->addRow(QStringLiteral("并发数"), m_concurrencySpin);

    right->addWidget(m_settingsGroup);

    m_log = new QTextBrowser(this);
    m_log->setOpenExternalLinks(false);
    m_log->setReadOnly(true);
    right->addWidget(m_log, 1);

    m_useCanvasCheck = new QCheckBox(QStringLiteral("附带当前画布图修改（图生图）"), this);
    m_useCanvasCheck->setChecked(true);
    m_useCanvasCheck->setToolTip(QStringLiteral("发送时把软件当前画布图片作为底图，连同提示词一起提交修改"));
    m_freeSelectButton = new QPushButton(QStringLiteral("自由选框"), this);
    m_freeSelectButton->setToolTip(QStringLiteral("在画布上框选一块区域，只把框内内容发给 AI 修改，返回后只回贴框内区域"));
    auto *canvasRow = new QHBoxLayout;
    canvasRow->addWidget(m_useCanvasCheck, 1);
    canvasRow->addWidget(m_freeSelectButton, 0);
    right->addLayout(canvasRow);

    auto *inputRow = new QHBoxLayout;
    m_promptEdit = new QLineEdit(this);
    m_promptEdit->setPlaceholderText(QStringLiteral("输入提示词，例如：a cute cat, oil painting"));
    m_sendButton = new QPushButton(QStringLiteral("发送"), this);
    m_sendButton->setDefault(true);
    inputRow->addWidget(m_promptEdit, 1);
    inputRow->addWidget(m_sendButton);
    right->addLayout(inputRow);

    root->addLayout(right, 1);

    connect(m_concurrencySpin, &QSpinBox::valueChanged, this, [this](int value) {
        m_agent->setMaxConcurrent(value);
    });
}

void AiImageChatDialog::sendPrompt()
{
    const QString prompt = m_promptEdit->text().trimmed();
    if (prompt.isEmpty())
        return;

    const int row = m_serviceList->currentRow();
    if (row < 0 || row >= m_services.size())
        return;

    const AiApiProfile &profile = m_services.at(row);
    appendMessage("我", prompt, "#2c7be5");
    m_promptEdit->clear();

    TextToImageRequest request;
    request.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    request.provider = profile.provider;
    request.model =
        m_modelEdit->text().trimmed().isEmpty() ? profile.model : m_modelEdit->text().trimmed();
    request.prompt = prompt;
    request.width = m_widthSpin->value();
    request.height = m_heightSpin->value();
    request.seed = m_seedSpin->value();
    request.apiKey = m_apiKeyEdit->text().trimmed();
    request.accountId = m_accountIdEdit->text().trimmed();
    if (m_useCanvasCheck->isChecked() && !m_canvasImage.isNull()) {
        if (m_hasSelectedRegion) {
            const QRect clip = m_selectedRegion.intersected(
                QRect(0, 0, m_canvasImage.width(), m_canvasImage.height()));
            if (!clip.isEmpty())
                request.initImage = m_canvasImage.copy(clip);
        } else {
            request.initImage = m_canvasImage;
        }
    }

    m_agent->generate(request);
}

void AiImageChatDialog::setCanvasImage(const QImage &image)
{
    m_canvasImage = image;
    m_selectedRegion = QRect();
    m_hasSelectedRegion = false;
}

void AiImageChatDialog::setSelectedRegion(const QRect &region)
{
    m_selectedRegion = region;
    m_hasSelectedRegion = region.isValid() && !region.isEmpty();
    if (m_hasSelectedRegion) {
        appendMessage("系统",
                      QStringLiteral("已框选区域：(x=%1, y=%2) %3×%4")
                          .arg(region.x())
                          .arg(region.y())
                          .arg(region.width())
                          .arg(region.height()),
                      "#6b7280");
    }
}

void AiImageChatDialog::requestFreeSelect()
{
    emit freeSelectRequested();
}

void AiImageChatDialog::onServiceChanged(int row)
{
    if (row < 0 || row >= m_services.size())
        return;

    if (m_currentRow >= 0 && m_currentRow < m_services.size())
        rememberCurrentProfile();

    m_currentRow = row;
    applyProfile(row);
}

void AiImageChatDialog::appendHtml(const QString &html)
{
    m_log->append(html);
    QScrollBar *bar = m_log->verticalScrollBar();
    if (bar)
        bar->setValue(bar->maximum());
}

void AiImageChatDialog::appendMessage(const QString &author, const QString &text,
                                      const QString &color)
{
    // 错误信息里可能包含多行响应，用 <br> 保留换行。
    QString escaped = text.toHtmlEscaped();
    escaped.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    appendHtml(QStringLiteral("<p><b style='color:%1'>%2</b>：%3</p>")
                   .arg(color, author.toHtmlEscaped(), escaped));
}

static QDataStream &operator<<(QDataStream &out, const AiApiProfile &p)
{
    out << p.name << p.provider << p.model << p.apiKey << p.accountId
        << p.width << p.height << p.seed << p.needsKey << p.needsAccount;
    return out;
}

static QDataStream &operator>>(QDataStream &in, AiApiProfile &p)
{
    in >> p.name >> p.provider >> p.model >> p.apiKey >> p.accountId
       >> p.width >> p.height >> p.seed >> p.needsKey >> p.needsAccount;
    return in;
}

QString AiImageChatDialog::configPath() const
{
    // API 配置集中存到一个二进制文件，不额外开文本配置文件。
    return QCoreApplication::applicationDirPath() + QStringLiteral("/ai_image_config.bin");
}

void AiImageChatDialog::rebuildServiceList()
{
    const bool wasBlocked = m_serviceList->signalsBlocked();
    m_serviceList->blockSignals(true);
    m_serviceList->clear();
    for (int i = 0; i < m_services.size(); ++i) {
        const AiApiProfile &profile = m_services.at(i);
        auto *item = new QListWidgetItem(profile.name, m_serviceList);
        item->setData(Qt::UserRole, i);
        item->setToolTip(QStringLiteral("模型：%1").arg(profile.model));
    }
    m_serviceList->blockSignals(wasBlocked);

    // 服务名较长，按内容自适应列宽，避免被固定宽度截断显示不完全。
    const int scrollbarWidth = m_serviceList->verticalScrollBar()
                                   ? m_serviceList->verticalScrollBar()->sizeHint().width()
                                   : 0;
    m_serviceList->setFixedWidth(m_serviceList->sizeHintForColumn(0)
                                 + m_serviceList->frameWidth() * 2
                                 + scrollbarWidth
                                 + 12);
}

void AiImageChatDialog::loadApiProfiles()
{
    QFile file(configPath());
    if (!file.open(QIODevice::ReadOnly))
        return;
    QDataStream in(&file);
    QVector<AiApiProfile> saved;
    in >> saved;
    file.close();
    if (in.status() != QDataStream::Ok)
        return;

    // 内置服务：按名称恢复用户保存过的 Key / 模型 / 尺寸。
    for (AiApiProfile &service : m_services) {
        for (const AiApiProfile &s : saved) {
            if (s.name == service.name) {
                service.model = s.model;
                service.apiKey = s.apiKey;
                service.accountId = s.accountId;
                service.width = s.width;
                service.height = s.height;
                service.seed = s.seed;
                break;
            }
        }
    }

    // 非内置名称视为用户自定义服务，追加到列表。
    for (const AiApiProfile &s : saved) {
        bool builtin = false;
        for (const AiApiProfile &service : m_services) {
            if (service.name == s.name) {
                builtin = true;
                break;
            }
        }
        if (!builtin)
            m_services.append(s);
    }
}

void AiImageChatDialog::saveApiProfiles() const
{
    QFile file(configPath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    QDataStream out(&file);
    out << m_services;
    file.close();
}

void AiImageChatDialog::rememberCurrentProfile()
{
    if (m_currentRow < 0 || m_currentRow >= m_services.size())
        return;
    AiApiProfile &profile = m_services[m_currentRow];
    const QString model = m_modelEdit->text().trimmed();
    if (!model.isEmpty())
        profile.model = model;
    profile.apiKey = m_apiKeyEdit->text().trimmed();
    profile.accountId = m_accountIdEdit->text().trimmed();
    profile.width = m_widthSpin->value();
    profile.height = m_heightSpin->value();
    profile.seed = m_seedSpin->value();
}

void AiImageChatDialog::applyProfile(int row)
{
    const AiApiProfile &profile = m_services.at(row);
    m_modelEdit->setText(profile.model);
    m_apiKeyEdit->setText(profile.apiKey);
    m_accountIdEdit->setText(profile.accountId);
    m_widthSpin->setValue(profile.width);
    m_heightSpin->setValue(profile.height);
    m_seedSpin->setValue(profile.seed);
    m_apiKeyEdit->setPlaceholderText(profile.needsKey
                                         ? QStringLiteral("该服务需要填写 API Key / Token")
                                         : QStringLiteral("免注册服务可留空"));
    m_accountIdEdit->setEnabled(profile.needsAccount);
    if (profile.needsKey || profile.needsAccount)
        m_settingsGroup->setChecked(true);
}

void AiImageChatDialog::addCustomService()
{
    const QString name = QInputDialog::getText(
        this, QStringLiteral("新增 API 服务"), QStringLiteral("服务名称（用于列表显示）"))
                              .trimmed();
    if (name.isEmpty())
        return;

    for (const AiApiProfile &s : m_services) {
        if (s.name == name) {
            QMessageBox::warning(this, QStringLiteral("新增 API 服务"),
                                 QStringLiteral("已存在同名服务，请换一个名称。"));
            return;
        }
    }

    const QString provider = QInputDialog::getItem(
        this, QStringLiteral("新增 API 服务"), QStringLiteral("选择服务提供方"),
        {QStringLiteral("pollinations"), QStringLiteral("aihorde"),
         QStringLiteral("sensenova"), QStringLiteral("modelscope"),
         QStringLiteral("cloudflare"), QStringLiteral("veida")},
        0, false);
    if (provider.isEmpty())
        return;

    bool ok = false;
    const QString model = QInputDialog::getText(
        this, QStringLiteral("新增 API 服务"), QStringLiteral("模型 ID"),
        QLineEdit::Normal, QString(), &ok);
    if (!ok)
        return;

    rememberCurrentProfile();

    AiApiProfile profile;
    profile.name = name;
    profile.provider = provider;
    profile.model = model;
    profile.apiKey = m_apiKeyEdit->text().trimmed();
    profile.accountId = m_accountIdEdit->text().trimmed();
    profile.width = m_widthSpin->value();
    profile.height = m_heightSpin->value();
    profile.seed = m_seedSpin->value();
    profile.needsKey = (provider != QLatin1String("pollinations")
                        && provider != QLatin1String("aihorde"));
    profile.needsAccount = (provider == QLatin1String("cloudflare"));
    m_services.append(profile);
    saveApiProfiles();

    rebuildServiceList();
    m_serviceList->setCurrentRow(m_services.size() - 1);
    m_settingsGroup->setChecked(true);
}
