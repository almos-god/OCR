#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <ctranslate2/translator.h>
#include <fasttext/fasttext.h>
#include <sentencepiece_processor.h>

#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

constexpr int kMaxSentenceChars = 160; // 单句最大字符数，过长时按逗号/空格再切分
constexpr int kSentenceBatchSize = 24; // 每次送入模型的句子数量

QString nllbSourceLanguage(const QString &label)
{
    static const std::unordered_map<std::string, std::string> languageCodes = {
        {"en", "eng_Latn"}, {"zh", "zho_Hans"}, {"fr", "fra_Latn"},
        {"de", "deu_Latn"}, {"es", "spa_Latn"}, {"it", "ita_Latn"},
        {"ja", "jpn_Jpan"}, {"ko", "kor_Hang"}, {"ru", "rus_Cyrl"},
        {"ar", "arb_Arab"}, {"hi", "hin_Deva"}, {"pt", "por_Latn"},
        {"nl", "nld_Latn"}, {"sv", "swe_Latn"}, {"pl", "pol_Latn"},
        {"tr", "tur_Latn"}, {"vi", "vie_Latn"}
    };

    const std::string fastTextLabel = label.toStdString();
    const std::string prefix = "__label__";
    if (fastTextLabel.compare(0, prefix.size(), prefix) != 0) {
        return {};
    }

    const auto it = languageCodes.find(fastTextLabel.substr(prefix.size()));
    return it == languageCodes.end()
        ? QString()
        : QString::fromStdString(it->second);
}

bool isSupportedNllbSourceLanguage(const QString &language)
{
    static const std::vector<std::string> supportedLanguages = {
        "eng_Latn", "zho_Hans", "zho_Hant", "fra_Latn", "deu_Latn",
        "spa_Latn", "ita_Latn", "jpn_Jpan", "kor_Hang", "rus_Cyrl",
        "arb_Arab", "hin_Deva", "por_Latn", "nld_Latn", "swe_Latn",
        "pol_Latn", "tur_Latn", "vie_Latn"
    };
    const std::string sourceLanguage = language.toStdString();
    return std::find(supportedLanguages.begin(), supportedLanguages.end(),
                     sourceLanguage) != supportedLanguages.end();
}

bool isCjkTarget(const QString &targetLanguage)
{
    return targetLanguage == "zho_Hans" || targetLanguage == "zho_Hant"
        || targetLanguage == "jpn_Jpan" || targetLanguage == "kor_Hang";
}

bool isSentenceTerminator(QChar c)
{
    return c == u'。' || c == u'！' || c == u'？' || c == u'!' || c == u'?'
        || c == u'；' || c == u';' || c == u'…' || c == u'.';
}

bool isClosingBracket(QChar c)
{
    return c == u'”' || c == u'」' || c == u'』' || c == u'）' || c == u')'
        || c == u'"' || c == u'\'';
}

// 把文本按句末标点/换行切分成句子，并对超长句子按逗号/空格再限制长度
QStringList splitSentences(const QString &text)
{
    QStringList sentences;
    QString current;
    const QString simplified = text.trimmed();

    auto flush = [&]() {
        const QString trimmed = current.trimmed();
        if (!trimmed.isEmpty())
            sentences.append(trimmed);
        current.clear();
    };

    for (int i = 0; i < simplified.size(); ++i) {
        const QChar c = simplified.at(i);
        if (c == u'\n' || c == u'\r') {
            flush();
            continue;
        }
        current.append(c);
        if (!isSentenceTerminator(c))
            continue;

        // 英文句点只有在后面是空白/结尾时才断句，避免拆开小数、缩写
        bool boundary = true;
        if (c == u'.') {
            boundary = (i + 1 >= simplified.size()) || simplified.at(i + 1).isSpace();
        }
        if (!boundary)
            continue;

        // 连续标点（如 “！？”、“……”）合并进当前句
        while (i + 1 < simplified.size() && isSentenceTerminator(simplified.at(i + 1))) {
            ++i;
            current.append(simplified.at(i));
        }
        // 紧跟的右引号/括号归入当前句
        while (i + 1 < simplified.size() && isClosingBracket(simplified.at(i + 1))) {
            ++i;
            current.append(simplified.at(i));
        }
        flush();
    }
    flush();

    // 过长的句子按逗号/空格再切分，限制每句长度
    QStringList limited;
    for (const QString &sentence : sentences) {
        if (sentence.size() <= kMaxSentenceChars) {
            limited.append(sentence);
            continue;
        }
        int start = 0;
        while (start < sentence.size()) {
            int end = static_cast<int>(qMin<qsizetype>(start + kMaxSentenceChars,
                                                       sentence.size()));
            if (end < sentence.size()) {
                int cut = end;
                for (int i = end - 1; i > start + kMaxSentenceChars / 3; --i) {
                    const QChar c = sentence.at(i);
                    if (c == u'，' || c == u',' || c == u'、' || c == u'：'
                        || c == u':' || c.isSpace()) {
                        cut = i + 1;
                        break;
                    }
                }
                end = cut;
            }
            const QString piece = sentence.mid(start, end - start).trimmed();
            if (!piece.isEmpty())
                limited.append(piece);
            start = end;
        }
    }
    return limited;
}

// 折叠模型卡死时产生的连续重复字符：
// 标点重复只保留一个（省略号/破折号保留两个），非标点字符连续 >=3 个时视为循环折叠成一个，
// 正常叠词（如“哈哈”“谢谢”“看看”）保留。
QString collapseRepeats(const QString &text)
{
    QString out;
    out.reserve(text.size());
    const qsizetype length = text.size();
    qsizetype index = 0;
    while (index < length) {
        const QChar c = text.at(index);
        qsizetype runEnd = index + 1;
        while (runEnd < length && text.at(runEnd) == c)
            ++runEnd;
        const qsizetype runLength = runEnd - index;
        if (c.isPunct()) {
            if (c == u'…' || c == u'—')
                out.append(QString(qMin<qsizetype>(runLength, 2), c));
            else
                out.append(c);
        } else {
            out.append(QString(runLength >= 3 ? 1 : runLength, c));
        }
        index = runEnd;
    }
    return out;
}

// 折叠短语级别的循环重复：如“雪、雪、雪、雪、”或“我爱你我爱你我爱你”连续重复 >=3 次只保留一次
QString collapsePhraseLoops(const QString &text)
{
    const qsizetype length = text.size();
    QString out;
    out.reserve(length);
    qsizetype index = 0;
    while (index < length) {
        bool collapsed = false;
        for (qsizetype unit = 1; unit <= 24 && index + unit * 3 <= length; ++unit) {
            const QString piece = text.mid(index, unit);
            qsizetype repeats = 1;
            while (index + (repeats + 1) * unit <= length
                   && text.mid(index + repeats * unit, unit) == piece) {
                ++repeats;
            }
            if (repeats >= 3) {
                out.append(piece);
                index += repeats * unit;
                collapsed = true;
                break;
            }
        }
        if (!collapsed) {
            out.append(text.at(index));
            ++index;
        }
    }
    return out;
}

QString normalizeSpacing(const QString &text, bool cjkTarget, bool fullWidthPunctuation)
{
    QString result = text.simplified();
    if (cjkTarget) {
        static const QRegularExpression spaceBetweenCjk(
            QStringLiteral("(?<=[\\x{2E80}-\\x{9FFF}\\x{F900}-\\x{FAFF}\\x{FF00}-\\x{FFEF}\\x{3000}-\\x{30FF}])"
                           "\\s+"
                           "(?=[\\x{2E80}-\\x{9FFF}\\x{F900}-\\x{FAFF}\\x{FF00}-\\x{FFEF}\\x{3000}-\\x{30FF}])"));
        result.remove(spaceBetweenCjk);
    }
    static const QRegularExpression spaceBeforePunct(
        QStringLiteral("\\s+([，。！？；：、,.!?;:])"));
    result.replace(spaceBeforePunct, QStringLiteral("\\1"));
    if (fullWidthPunctuation) {
        result.replace(u',', u'，');
        result.replace(u'!', u'！');
        result.replace(u'?', u'？');
        result.replace(u';', u'；');
        result.replace(u':', u'：');
        static const QRegularExpression decimalDot(
            QStringLiteral("(?<=[0-9])\\.(?=[0-9])"));
        QString protectedText = result;
        protectedText.replace(decimalDot, QStringLiteral("\x01"));
        protectedText.replace(u'.', u'。');
        protectedText.replace(QStringLiteral("\x01"), QStringLiteral("."));
        result = protectedText;
    }
    return result;
}

// 合并步骤：把逐句译文拼成连贯的一段，并补齐句间标点/空格
QString mergeSentences(const QStringList &sentences, const QString &targetLanguage)
{
    const bool cjkTarget = isCjkTarget(targetLanguage);
    const bool fullWidthPunctuation = targetLanguage == "zho_Hans"
        || targetLanguage == "zho_Hant" || targetLanguage == "jpn_Jpan";
    QString merged;
    for (const QString &raw : sentences) {
        const QString sentence = collapsePhraseLoops(collapseRepeats(raw.trimmed()));
        if (sentence.isEmpty())
            continue;
        if (!merged.isEmpty()) {
            const QChar last = merged.at(merged.size() - 1);
            const bool endsWithPunct = last.isPunct() || last == u'。'
                || last == u'！' || last == u'？' || last == u'…';
            if (endsWithPunct) {
                if (!cjkTarget && (last == u'.' || last == u'!' || last == u'?'))
                    merged.append(QLatin1Char(' '));
            } else {
                merged.append(cjkTarget ? QStringLiteral("。") : QStringLiteral(". "));
            }
        }
        merged.append(sentence);
    }
    return normalizeSpacing(merged, cjkTarget, fullWidthPunctuation);
}

QString applyNameCorrection(const QString &translation, const QString &text,
                            const QString &sourceLanguage, const QString &targetLanguage)
{
    QString corrected = translation;
    if (sourceLanguage == "jpn_Jpan"
        && (targetLanguage == "zho_Hans" || targetLanguage == "zho_Hant")
        && (text.contains("魔導国") || text.contains("魔导国")
            || text.contains("魔道国"))) {
        const QString canonicalName = targetLanguage == "zho_Hant"
                                          ? QStringLiteral("魔導國")
                                          : QStringLiteral("魔导国");
        corrected.replace("魔术界", canonicalName);
        corrected.replace("魔術界", canonicalName);
        corrected.replace("魔法世界", canonicalName);
    }
    return corrected;
}

// 批量翻译：把每条文本按句切分，所有句子合并成一个批次送进模型并行翻译，
// 最后逐条合并句子得到连贯译文。
std::vector<QJsonObject> translateItems(
    const QJsonArray &items,
    const QString &targetLanguage,
    const QString &requestedSource,
    int beamSize,
    ctranslate2::Translator &translator,
    sentencepiece::SentencePieceProcessor &sentencePiece,
    fasttext::FastText &languageDetector)
{
    std::vector<QJsonObject> responses(items.size());
    if (targetLanguage.isEmpty()) {
        for (int i = 0; i < items.size(); ++i) {
            responses[i] = QJsonObject{{"id", items.at(i).toObject().value("id")},
                                       {"ok", false},
                                       {"error", "翻译文本或目标语言为空"}};
        }
        return responses;
    }

    struct ItemState {
        QJsonValue id;
        QString text;
        QString sourceLanguage;
        QStringList sentences;
        QStringList translated;
        bool valid = false;
    };
    std::vector<ItemState> states(items.size());

    // 1. 校验、确定原文语言、分句
    for (int i = 0; i < items.size(); ++i) {
        const QJsonObject item = items.at(i).toObject();
        ItemState &state = states[i];
        state.id = item.value("id");
        state.text = item.value("text").toString();
        if (state.text.trimmed().isEmpty()) {
            responses[i] = QJsonObject{{"id", state.id}, {"ok", false},
                                       {"error", "翻译文本或目标语言为空"}};
            continue;
        }

        QString sourceLanguage = item.value("source").toString();
        if (sourceLanguage.isEmpty())
            sourceLanguage = requestedSource;
        if (!sourceLanguage.isEmpty()
            && !isSupportedNllbSourceLanguage(sourceLanguage)) {
            responses[i] = QJsonObject{{"id", state.id}, {"ok", false},
                                       {"error", "指定的原文语言不受支持"}};
            continue;
        }
        if (sourceLanguage.isEmpty()) {
            std::istringstream languageInput(state.text.simplified().toStdString());
            std::vector<std::pair<fasttext::real, std::string>> predictions;
            if (!languageDetector.predictLine(languageInput, predictions, 1, 0.0f)
                || predictions.empty()) {
                responses[i] = QJsonObject{{"id", state.id}, {"ok", false},
                                           {"error", "无法识别原文语言"}};
                continue;
            }
            sourceLanguage = nllbSourceLanguage(
                QString::fromStdString(predictions.front().second));
        }
        if (sourceLanguage.isEmpty()) {
            responses[i] = QJsonObject{{"id", state.id}, {"ok", false},
                                       {"error", "暂不支持识别出的原文语言"}};
            continue;
        }

        state.sourceLanguage = sourceLanguage;
        state.sentences = splitSentences(state.text);
        if (state.sentences.isEmpty())
            state.sentences.append(state.text.trimmed());
        state.translated = QStringList(state.sentences.size(), QString());
        state.valid = true;
    }

    // 2. 按条（气泡）分词：每个气泡的句子单独成组，后续由线程池按气泡并行翻译
    std::vector<std::vector<std::vector<std::string>>> itemTokens(items.size());
    for (int i = 0; i < items.size(); ++i) {
        if (!states[i].valid)
            continue;
        for (int j = 0; j < states[i].sentences.size(); ++j) {
            std::vector<std::string> pieces;
            if (!sentencePiece.Encode(states[i].sentences.at(j).toStdString(), &pieces).ok()) {
                responses[i] = QJsonObject{{"id", states[i].id}, {"ok", false},
                                           {"error", "原文分词失败"}};
                states[i].valid = false;
                break;
            }
            std::vector<std::string> sourceTokens;
            sourceTokens.reserve(pieces.size() + 2);
            sourceTokens.insert(sourceTokens.end(), pieces.begin(), pieces.end());
            sourceTokens.emplace_back("</s>");
            sourceTokens.push_back(states[i].sourceLanguage.toStdString());
            itemTokens[i].push_back(std::move(sourceTokens));
        }
        if (!states[i].valid)
            itemTokens[i].clear();
    }

    // 3. 将所有气泡的句子汇总后分批送入模型：跨气泡合批能提升批处理效率，
    //    避免每个气泡单独调用一次 translate_batch 造成的排队与批利用率不足。
    struct PendingSentence
    {
        int itemIndex = 0;
        int sentenceIndex = 0;
        std::vector<std::string> tokens;
    };
    std::vector<PendingSentence> pending;
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        if (!states[i].valid)
            continue;
        for (int j = 0; j < static_cast<int>(itemTokens[i].size()); ++j)
            pending.push_back({i, j, std::move(itemTokens[i][j])});
    }

    for (int offset = 0; offset < static_cast<int>(pending.size());
         offset += kSentenceBatchSize) {
        const int count = std::min<int>(
            kSentenceBatchSize, static_cast<int>(pending.size()) - offset);
        std::vector<std::vector<std::string>> sourceBatch;
        sourceBatch.reserve(count);
        size_t maxTokens = 1;
        for (int k = 0; k < count; ++k) {
            sourceBatch.push_back(pending[offset + k].tokens);
            maxTokens = std::max(maxTokens, pending[offset + k].tokens.size());
        }
        const std::vector<std::vector<std::string>> targetPrefix(
            count, std::vector<std::string>{targetLanguage.toStdString()});

        ctranslate2::TranslationOptions options;
        options.max_input_length = maxTokens;
        options.max_decoding_length = std::min<size_t>(
            512, std::max<size_t>(64, maxTokens * 2 + 16));
        options.beam_size = static_cast<size_t>(std::max(1, beamSize));
        options.repetition_penalty = 1.15f;
        options.no_repeat_ngram_size = 3;

        std::vector<ctranslate2::TranslationResult> results;
        try {
            results = translator.translate_batch(sourceBatch, targetPrefix, options);
        } catch (const std::exception &) {
            continue;
        }
        for (int k = 0; k < count; ++k) {
            if (k >= static_cast<int>(results.size())
                || results[k].hypotheses.empty()) {
                continue;
            }
            std::vector<std::string> translatedPieces = results[k].hypotheses.front();
            if (!translatedPieces.empty()
                && translatedPieces.front() == targetLanguage.toStdString()) {
                translatedPieces.erase(translatedPieces.begin());
            }
            translatedPieces.erase(
                std::remove_if(translatedPieces.begin(), translatedPieces.end(),
                               [](const std::string &piece) {
                    return piece == "</s>" || piece.rfind("__", 0) == 0;
                }),
                translatedPieces.end());

            std::string translatedText;
            if (!sentencePiece.Decode(translatedPieces, &translatedText).ok())
                continue;
            const PendingSentence &pendingSentence = pending[offset + k];
            states[pendingSentence.itemIndex]
                .translated[pendingSentence.sentenceIndex] =
                QString::fromStdString(translatedText);
        }
    }

    // 4. 最终合并：逐句译文拼成连贯文本并做标点/空格/重复字清理
    for (int i = 0; i < items.size(); ++i) {
        ItemState &state = states[i];
        if (!state.valid || responses[i].contains("ok"))
            continue;

        bool hasResult = false;
        for (const QString &text : state.translated) {
            if (!text.trimmed().isEmpty()) {
                hasResult = true;
                break;
            }
        }
        if (!hasResult) {
            responses[i] = QJsonObject{{"id", state.id}, {"ok", false},
                                       {"error", "翻译模型未返回结果"}};
            continue;
        }

        QString translation = mergeSentences(state.translated, targetLanguage);
        translation = applyNameCorrection(translation, state.text,
                                          state.sourceLanguage, targetLanguage);
        responses[i] = QJsonObject{{"id", state.id}, {"ok", true},
                                   {"translation", translation}};
    }

    return responses;
}

void writeResponse(const QJsonObject &response)
{
    const QByteArray json = QJsonDocument(response).toJson(QJsonDocument::Compact);
    std::cout.write(json.constData(), json.size());
    std::cout.put('\n');
    std::cout.flush();
}

}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc != 4) {
        writeResponse({{"ready", false}, {"error", "翻译组件启动参数无效"}});
        return 2;
    }

    try {
        // 跨气泡合批后一次 translate_batch 就能吃满多线程，默认单副本 + 约 3/4 核心数的线程；
        // 仍可通过 TRANSLATION_REPLICAS 创建多个共享权重的副本（每个副本独立线程）。
        const unsigned hardwareThreads =
            std::thread::hardware_concurrency() > 0 ? std::thread::hardware_concurrency() : 4;
        unsigned replicaCount = 1;
        const QByteArray replicasEnv = qgetenv("TRANSLATION_REPLICAS");
        if (!replicasEnv.isEmpty()) {
            const unsigned requested = replicasEnv.toUInt();
            if (requested > 0)
                replicaCount = requested;
        }
        ctranslate2::ReplicaPoolConfig poolConfig;
        poolConfig.num_threads_per_replica =
            replicaCount > 1
                ? std::max<unsigned>(1, hardwareThreads / replicaCount)
                : std::max<unsigned>(1, (hardwareThreads * 3) / 4);
        const QByteArray threadsEnv = qgetenv("TRANSLATION_THREADS");
        if (!threadsEnv.isEmpty()) {
            const unsigned requested = threadsEnv.toUInt();
            if (requested > 0)
                poolConfig.num_threads_per_replica = requested;
        }
        ctranslate2::ComputeType computeType = ctranslate2::ComputeType::INT8;
        const QByteArray computeEnv = qgetenv("TRANSLATION_COMPUTE_TYPE");
        if (computeEnv == "float32")
            computeType = ctranslate2::ComputeType::FLOAT32;
        else if (computeEnv == "int8_float32")
            computeType = ctranslate2::ComputeType::INT8_FLOAT32;
        ctranslate2::models::ModelLoader modelLoader(argv[1]);
        modelLoader.device = ctranslate2::Device::CPU;
        modelLoader.device_indices = {0};
        modelLoader.compute_type = computeType;
        modelLoader.num_replicas_per_device = replicaCount;
        const auto modelReplicas = modelLoader.load();
        ctranslate2::Translator translator(modelReplicas, poolConfig);
        sentencepiece::SentencePieceProcessor sentencePiece;
        if (!sentencePiece.Load(argv[2]).ok()) {
            throw std::runtime_error("无法加载 SentencePiece 模型");
        }

        fasttext::FastText languageDetector;
        languageDetector.loadModel(argv[3]);
        writeResponse({{"ready", true}});

        std::string line;
        while (std::getline(std::cin, line)) {
            QJsonParseError parseError;
            const QJsonDocument request = QJsonDocument::fromJson(
                QByteArray::fromStdString(line), &parseError);
            if (parseError.error != QJsonParseError::NoError || !request.isObject()) {
                writeResponse({{"ready", false}, {"error", "翻译请求格式无效"}});
                continue;
            }

            try {
                const QJsonObject object = request.object();
                const QString targetLanguage = object.value("target").toString();
                const QString requestedSource = object.value("source").toString();
                const int beamSize = object.value("beam_size").toInt(2);

                QJsonArray items;
                if (object.contains("batch") && object.value("batch").isArray()) {
                    items = object.value("batch").toArray();
                } else {
                    QJsonObject item;
                    item.insert("id", object.value("id"));
                    item.insert("text", object.value("text"));
                    if (object.contains("source"))
                        item.insert("source", object.value("source"));
                    items.append(item);
                }

                const auto responses = translateItems(
                    items, targetLanguage, requestedSource, beamSize,
                    translator, sentencePiece, languageDetector);
                for (const QJsonObject &response : responses)
                    writeResponse(response);
            } catch (const std::exception &error) {
                writeResponse({
                    {"id", request.object().value("id")},
                    {"ok", false},
                    {"error", QString::fromUtf8(error.what())}
                });
            }
        }
    } catch (const std::exception &error) {
        writeResponse({{"ready", false}, {"error", QString::fromUtf8(error.what())}});
        return 1;
    }

    return 0;
}
