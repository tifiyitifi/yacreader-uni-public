#ifndef OCR_CHINESE_CONVERTER_H
#define OCR_CHINESE_CONVERTER_H

#include <QHash>
#include <QString>

namespace Ocr {

// How a recognized text is converted before it is shown or used in the file
// name. `Off` is also the value the panel stores when automatic conversion is
// disabled.
enum class ChineseConversion {
    Off,
    ToSimplified,
    ToTraditional
};

// A small longest-match converter over the OpenCC dictionaries. OpenCC itself
// is not linked: the reader only needs character and phrase tables, and keeping
// the conversion in-process avoids another native dependency and its build.
class ChineseConverter
{
public:
    explicit ChineseConverter(QString dataDirectory = QString());

    // Loads both directions from <dataDirectory>/*.txt. Repeated calls are
    // cheap; a failed load keeps the error and leaves the converter unusable.
    bool load(QString *error = nullptr);
    bool isLoaded() const { return loaded; }

    // `Off` and an unloaded converter return the input unchanged.
    QString convert(const QString &text, ChineseConversion conversion) const;

    // Japanese pages must not be converted to Simplified Chinese by default:
    // kana are a cheap and reliable signal that the text is Japanese.
    static bool containsKana(const QString &text);

    // A Chinese page can carry a stray Japanese sound effect, so a single kana
    // is not enough to keep the automatic conversion from running: the text is
    // Japanese only when kana make up a real share of it.
    static bool looksJapanese(const QString &text);

    static QString defaultDataDirectory();

private:
    struct Dictionary {
        QHash<QString, QString> characters;
        QHash<QString, QString> phrases;
        int maxPhraseLength = 0;
    };

    bool loadDictionary(const QString &charactersFile, const QString &phrasesFile,
                        Dictionary &dictionary, QString *error);
    const Dictionary *dictionaryFor(ChineseConversion conversion) const;

    QString directory;
    Dictionary simplifiedToTraditional;
    Dictionary traditionalToSimplified;
    bool loaded = false;
    QString lastError;
};

} // namespace Ocr

#endif // OCR_CHINESE_CONVERTER_H
