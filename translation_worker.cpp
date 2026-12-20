#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <ctranslate2/translator.h>
#include <fasttext/fasttext.h>
#include <sentencepiece_processor.h>

#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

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

QJsonObject translate(const QJsonObject &request,
                      ctranslate2::Translator &translator,
                      sentencepiece::SentencePieceProcessor &sentencePiece,
                      fasttext::FastText &languageDetector)
{
    QJsonObject response;
    response.insert("id", request.value("id"));

    const QString text = request.value("text").toString();
    const QString targetLanguage = request.value("target").toString();
    if (text.trimmed().isEmpty() || targetLanguage.isEmpty()) {
        response.insert("ok", false);
        response.insert("error", "翻译文本或目标语言为空");
        return response;
    }

    QString sourceLanguage = request.value("source").toString();
    if (!sourceLanguage.isEmpty() && !isSupportedNllbSourceLanguage(sourceLanguage)) {
        response.insert("ok", false);
        response.insert("error", "指定的原文语言不受支持");
        return response;
    }
    if (sourceLanguage.isEmpty()) {
        std::istringstream languageInput(text.simplified().toStdString());
        std::vector<std::pair<fasttext::real, std::string>> predictions;
        if (!languageDetector.predictLine(languageInput, predictions, 1, 0.0f)
            || predictions.empty()) {
            response.insert("ok", false);
            response.insert("error", "无法识别原文语言");
            return response;
        }

        sourceLanguage = nllbSourceLanguage(
            QString::fromStdString(predictions.front().second));
    }
    if (sourceLanguage.isEmpty()) {
        response.insert("ok", false);
        response.insert("error", "暂不支持识别出的原文语言");
        return response;
    }

    std::vector<std::string> pieces;
    if (!sentencePiece.Encode(text.toStdString(), &pieces).ok()) {
        response.insert("ok", false);
        response.insert("error", "原文分词失败");
        return response;
    }

    std::vector<std::string> sourceTokens;
    sourceTokens.reserve(pieces.size() + 1);
    sourceTokens.insert(sourceTokens.end(), pieces.begin(), pieces.end());
    sourceTokens.emplace_back("</s>");
    sourceTokens.push_back(sourceLanguage.toStdString());

    const std::vector<std::vector<std::string>> sourceBatch{sourceTokens};
    const std::vector<std::vector<std::string>> targetPrefix{{
        targetLanguage.toStdString()
    }};
    ctranslate2::TranslationOptions options;
    options.max_input_length = sourceTokens.size();
    options.max_decoding_length = std::max(
        options.max_decoding_length, sourceTokens.size() * 3 + 64);
    const auto results = translator.translate_batch(sourceBatch, targetPrefix, options);
    if (results.empty() || results.front().hypotheses.empty()) {
        response.insert("ok", false);
        response.insert("error", "翻译模型未返回结果");
        return response;
    }

    std::vector<std::string> translatedPieces = results.front().hypotheses.front();
    if (!translatedPieces.empty() && translatedPieces.front() == targetLanguage.toStdString()) {
        translatedPieces.erase(translatedPieces.begin());
    }
    translatedPieces.erase(
        std::remove_if(translatedPieces.begin(), translatedPieces.end(),
                       [](const std::string &piece) {
            return piece == "</s>" || piece.rfind("__", 0) == 0;
        }),
        translatedPieces.end());

    std::string translatedText;
    if (!sentencePiece.Decode(translatedPieces, &translatedText).ok()) {
        response.insert("ok", false);
        response.insert("error", "译文解码失败");
        return response;
    }

    QString translation = QString::fromStdString(translatedText);
    if (sourceLanguage == "jpn_Jpan"
        && (targetLanguage == "zho_Hans" || targetLanguage == "zho_Hant")
        && (text.contains("魔導国") || text.contains("魔导国")
            || text.contains("魔道国"))) {
        const QString canonicalName = targetLanguage == "zho_Hant"
                                          ? QStringLiteral("魔導國")
                                          : QStringLiteral("魔导国");
        translation.replace("魔术界", canonicalName);
        translation.replace("魔術界", canonicalName);
        translation.replace("魔法世界", canonicalName);
    }

    response.insert("ok", true);
    response.insert("translation", translation);
    return response;
}

// 批量翻译：一次请求包含多条文本，合并为一个 batch 送进模型以提升速度
std::vector<QJsonObject> translateBatchRequest(
    const QJsonObject &request,
    ctranslate2::Translator &translator,
    sentencepiece::SentencePieceProcessor &sentencePiece)
{
    const QJsonArray items = request.value("batch").toArray();
    const QString targetLanguage = request.value("target").toString();
    const QString requestedSource = request.value("source").toString();
    const int beamSize = request.value("beam_size").toInt(2);

    std::vector<QJsonObject> responses(items.size());
    std::vector<std::vector<std::string>> sourceBatch;
    std::vector<int> positions;
    std::vector<QString> texts;
    std::vector<QString> sourceLanguages;

    for (int i = 0; i < items.size(); ++i) {
        const QJsonObject item = items.at(i).toObject();
        const QJsonValue id = item.value("id");
        const QString text = item.value("text").toString();
        if (text.trimmed().isEmpty() || targetLanguage.isEmpty()) {
            responses[i] = QJsonObject{{"id", id}, {"ok", false},
                                       {"error", "翻译文本或目标语言为空"}};
            continue;
        }
        QString sourceLanguage = item.value("source").toString();
        if (sourceLanguage.isEmpty())
            sourceLanguage = requestedSource;
        if (!sourceLanguage.isEmpty()
            && !isSupportedNllbSourceLanguage(sourceLanguage)) {
            responses[i] = QJsonObject{{"id", id}, {"ok", false},
                                       {"error", "指定的原文语言不受支持"}};
            continue;
        }
        if (sourceLanguage.isEmpty()) {
            responses[i] = QJsonObject{{"id", id}, {"ok", false},
                                       {"error", "无法识别原文语言"}};
            continue;
        }

        std::vector<std::string> pieces;
        if (!sentencePiece.Encode(text.toStdString(), &pieces).ok()) {
            responses[i] = QJsonObject{{"id", id}, {"ok", false},
                                       {"error", "原文分词失败"}};
            continue;
        }
        std::vector<std::string> sourceTokens;
        sourceTokens.reserve(pieces.size() + 1);
        sourceTokens.insert(sourceTokens.end(), pieces.begin(), pieces.end());
        sourceTokens.emplace_back("</s>");
        sourceTokens.push_back(sourceLanguage.toStdString());

        sourceBatch.push_back(sourceTokens);
        positions.push_back(i);
        texts.push_back(text);
        sourceLanguages.push_back(sourceLanguage);
    }

    if (!sourceBatch.empty()) {
        const std::vector<std::vector<std::string>> targetPrefix(
            sourceBatch.size(),
            std::vector<std::string>{targetLanguage.toStdString()});
        ctranslate2::TranslationOptions options;
        size_t maxTokens = 1;
        for (const auto &tokens : sourceBatch)
            maxTokens = std::max(maxTokens, tokens.size());
        options.max_input_length = maxTokens;
        options.max_decoding_length =
            std::max(options.max_decoding_length, maxTokens * 3 + 64);
        options.beam_size = static_cast<size_t>(std::max(1, beamSize));

        const auto results = translator.translate_batch(sourceBatch, targetPrefix, options);
        for (size_t i = 0; i < positions.size(); ++i) {
            const int position = positions[i];
            const QJsonValue id = items.at(position).toObject().value("id");
            const QString &sourceLanguage = sourceLanguages[i];
            if (i >= results.size() || results[i].hypotheses.empty()) {
                responses[position] = QJsonObject{{"id", id}, {"ok", false},
                                                  {"error", "翻译模型未返回结果"}};
                continue;
            }

            std::vector<std::string> translatedPieces = results[i].hypotheses.front();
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
            if (!sentencePiece.Decode(translatedPieces, &translatedText).ok()) {
                responses[position] = QJsonObject{{"id", id}, {"ok", false},
                                                  {"error", "译文解码失败"}};
                continue;
            }

            QString translation = QString::fromStdString(translatedText);
            const QString &text = texts[i];
            if (sourceLanguage == "jpn_Jpan"
                && (targetLanguage == "zho_Hans" || targetLanguage == "zho_Hant")
                && (text.contains("魔導国") || text.contains("魔导国")
                    || text.contains("魔道国"))) {
                const QString canonicalName = targetLanguage == "zho_Hant"
                                                  ? QStringLiteral("魔導國")
                                                  : QStringLiteral("魔导国");
                translation.replace("魔术界", canonicalName);
                translation.replace("魔術界", canonicalName);
                translation.replace("魔法世界", canonicalName);
            }

            responses[position] = QJsonObject{{"id", id}, {"ok", true},
                                              {"translation", translation}};
        }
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
        ctranslate2::Translator translator(
            argv[1], ctranslate2::Device::CPU, ctranslate2::ComputeType::INT8, {0});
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
                if (request.object().contains("batch")
                    && request.object().value("batch").isArray()) {
                    const auto responses = translateBatchRequest(
                        request.object(), translator, sentencePiece);
                    for (const QJsonObject &response : responses)
                        writeResponse(response);
                } else {
                    writeResponse(translate(request.object(), translator, sentencePiece,
                                            languageDetector));
                }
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
