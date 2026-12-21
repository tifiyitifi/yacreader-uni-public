#include "ocr_chinese_converter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStringList>
#include <QTextStream>

namespace Ocr {
namespace {

bool isKana(QChar character)
{
    const ushort code = character.unicode();
    return (code >= 0x3040 && code <= 0x309F) // hiragana
            || (code >= 0x30A0 && code <= 0x30FF) // katakana
            || (code >= 0x31F0 && code <= 0x31FF) // katakana phonetic extensions
            || (code >= 0xFF66 && code <= 0xFF9D); // half-width katakana
}

bool isHan(QChar character)
{
    const ushort code = character.unicode();
    return (code >= 0x3400 && code <= 0x4DBF) // unified ideographs extension A
            || (code >= 0x4E00 && code <= 0x9FFF) // unified ideographs
            || (code >= 0xF900 && code <= 0xFAFF); // compatibility ideographs
}

} // namespace

ChineseConverter::ChineseConverter(QString dataDirectory)
    : directory(dataDirectory.isEmpty() ? defaultDataDirectory() : std::move(dataDirectory))
{
}

QString ChineseConverter::defaultDataDirectory()
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ocr/opencc"));
}

bool ChineseConverter::load(QString *error)
{
    if (loaded) {
        return true;
    }

    QString firstError;
    if (!loadDictionary(QStringLiteral("STCharacters.txt"), QStringLiteral("STPhrases.txt"),
                        simplifiedToTraditional, &firstError) ||
        !loadDictionary(QStringLiteral("TSCharacters.txt"), QStringLiteral("TSPhrases.txt"),
                        traditionalToSimplified, &firstError)) {
        lastError = firstError;
        if (error != nullptr) {
            *error = lastError;
        }
        return false;
    }

    loaded = true;
    lastError.clear();
    return true;
}

bool ChineseConverter::loadDictionary(const QString &charactersFile, const QString &phrasesFile,
                                      Dictionary &dictionary, QString *error)
{
    const auto readFile = [this, error](const QString &fileName, auto &&consume) {
        const QString path = QDir(directory).filePath(fileName);
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            if (error != nullptr) {
                *error = QStringLiteral("Could not open %1").arg(path);
            }
            return false;
        }

        QTextStream stream(&file);
        stream.setEncoding(QStringConverter::Utf8);
        while (!stream.atEnd()) {
            const QString line = stream.readLine();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
                continue;
            }

            const int tab = line.indexOf(QLatin1Char('\t'));
            if (tab <= 0) {
                continue;
            }
            const QString key = line.left(tab);
            const QStringList values = line.mid(tab + 1).split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (values.isEmpty()) {
                continue;
            }
            consume(key, values.first());
        }
        return true;
    };

    if (!readFile(charactersFile, [&dictionary](const QString &key, const QString &value) {
            dictionary.characters.insert(key, value);
        })) {
        return false;
    }

    if (!readFile(phrasesFile, [&dictionary](const QString &key, const QString &value) {
            dictionary.phrases.insert(key, value);
            dictionary.maxPhraseLength = qMax(dictionary.maxPhraseLength, key.size());
        })) {
        return false;
    }

    return true;
}

const ChineseConverter::Dictionary *ChineseConverter::dictionaryFor(ChineseConversion conversion) const
{
    switch (conversion) {
    case ChineseConversion::ToSimplified:
        return &traditionalToSimplified;
    case ChineseConversion::ToTraditional:
        return &simplifiedToTraditional;
    case ChineseConversion::Off:
    default:
        return nullptr;
    }
}

QString ChineseConverter::convert(const QString &text, ChineseConversion conversion) const
{
    if (!loaded || conversion == ChineseConversion::Off || text.isEmpty()) {
        return text;
    }

    const Dictionary *dictionary = dictionaryFor(conversion);
    if (dictionary == nullptr) {
        return text;
    }

    QString result;
    result.reserve(text.size());

    int position = 0;
    while (position < text.size()) {
        const QChar character = text.at(position);

        // Keep line breaks and never let a phrase match across them.
        if (character == QLatin1Char('\n') || character == QLatin1Char('\r')) {
            result.append(character);
            ++position;
            continue;
        }

        bool matched = false;
        const int maximum = qMin(dictionary->maxPhraseLength, text.size() - position);
        for (int length = maximum; length >= 1; --length) {
            const auto it = dictionary->phrases.constFind(text.mid(position, length));
            if (it == dictionary->phrases.cend()) {
                continue;
            }
            result.append(it.value());
            position += length;
            matched = true;
            break;
        }
        if (matched) {
            continue;
        }

        const auto it = dictionary->characters.constFind(QString(character));
        result.append(it == dictionary->characters.cend() ? QString(character) : it.value());
        ++position;
    }

    return result;
}

bool ChineseConverter::containsKana(const QString &text)
{
    for (const QChar character : text) {
        if (isKana(character)) {
            return true;
        }
    }
    return false;
}

bool ChineseConverter::looksJapanese(const QString &text)
{
    int kana = 0;
    int han = 0;
    for (const QChar character : text) {
        if (isKana(character)) {
            ++kana;
        } else if (isHan(character)) {
            ++han;
        }
    }
    if (kana == 0) {
        return false;
    }
    // Pure kana is Japanese. So is a text where the kana reach a quarter of the
    // Han characters; a translated Chinese page with one `は` stays Chinese.
    return han == 0 || kana * 4 >= han;
}

} // namespace Ocr
