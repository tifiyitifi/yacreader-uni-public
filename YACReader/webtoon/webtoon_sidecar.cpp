#include "webtoon_sidecar.h"

#include "version.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Webtoon {
namespace Sidecar {
namespace {

constexpr int kReadBlock = 512 * 1024;
constexpr qint64 kMaxFileSize = qint64(1) << 52;

// --- text of the file -------------------------------------------------------

QByteArray number(int value)
{
    return QByteArray::number(value);
}

QByteArray number64(qint64 value)
{
    return QByteArray::number(value);
}

// `QString::number` is independent of the locale. Ten significant digits keep a
// setting readable ("2", "1.9", "0.45") while still round-tripping every value the
// reader stores, which comes from a spin box with at most two decimals.
QByteArray number(qreal value)
{
    if (!std::isfinite(double(value))) {
        return QByteArrayLiteral("0");
    }
    return QByteArray::number(double(value), 'g', 10);
}

QByteArray boolean(bool value)
{
    return value ? QByteArrayLiteral("true") : QByteArrayLiteral("false");
}

QByteArray quoted(const QString &value)
{
    const QByteArray utf8 = value.toUtf8();
    QByteArray text;
    text.reserve(utf8.size() + 2);
    text += '"';
    for (const char character : utf8) {
        const auto byte = static_cast<quint8>(character);
        switch (byte) {
        case '"':
            text += "\\\"";
            break;
        case '\\':
            text += "\\\\";
            break;
        case '\n':
            text += "\\n";
            break;
        case '\r':
            text += "\\r";
            break;
        case '\t':
            text += "\\t";
            break;
        default:
            if (byte < 0x20) {
                text += "\\u";
                text += QByteArray::number(byte, 16).rightJustified(4, '0');
            } else {
                text += character;
            }
        }
    }
    text += '"';
    return text;
}

// A JSON value this build does not know, as the text it had.
QByteArray jsonValue(const QJsonValue &value)
{
    // QJsonDocument only serializes a document, so the value is wrapped in a
    // one-element array and the brackets are dropped again.
    const QByteArray text = QJsonDocument(QJsonArray { value }).toJson(QJsonDocument::Compact);
    return text.mid(1, text.size() - 2);
}

// One member per line, each item of the list on its own line, `indent` the
// indentation of the key that owns the list.
QByteArray listOf(const QVector<QByteArray> &items, const char *indent)
{
    if (items.isEmpty()) {
        return QByteArrayLiteral("[]");
    }
    QByteArray text = "[\n";
    for (int index = 0; index < items.size(); ++index) {
        text += indent;
        text += "  ";
        text += items.at(index);
        text += index + 1 < items.size() ? ",\n" : "\n";
    }
    text += indent;
    text += ']';
    return text;
}

QByteArray inlineNumbers(const QVector<int> &values)
{
    if (values.isEmpty()) {
        return QByteArrayLiteral("[]");
    }
    QByteArray text = "[ ";
    for (int index = 0; index < values.size(); ++index) {
        if (index > 0) {
            text += ", ";
        }
        text += number(values.at(index));
    }
    text += " ]";
    return text;
}

QByteArray gapModeName(GapMode mode)
{
    return mode == GapMode::Keep ? QByteArrayLiteral("keep") : QByteArrayLiteral("compress");
}

QByteArray marginModeName(GapMarginMode mode)
{
    return mode == GapMarginMode::Percent ? QByteArrayLiteral("percent") : QByteArrayLiteral("fixed");
}

const QString &readmeText()
{
    static const QString readme = QStringLiteral(
            "Cut data of one comic, written by YACReader. `page` is 1-based; `top` and `bottom` are "
            "0-based pixels of that page, `bottom` exclusive. `machineSeams` is the measurement's answer "
            "on a seam (1 joined, 0 or 2 apart) and `marks.seams` is the reader's answer on the same "
            "seam. No absolute path is stored: keep this file next to the comic it is named after.");
    return readme;
}

// --- reading ----------------------------------------------------------------

void setError(QString *error, const QString &message)
{
    if (error != nullptr) {
        *error = message;
    }
}

QString keyName(const char *key)
{
    return QString::fromLatin1(key);
}

bool integerFromJson(const QJsonValue &value, int *out)
{
    if (!value.isDouble()) {
        return false;
    }
    const double number = value.toDouble();
    if (!std::isfinite(number) || number != std::trunc(number) ||
        number < std::numeric_limits<int>::min() || number > std::numeric_limits<int>::max()) {
        return false;
    }
    *out = int(number);
    return true;
}

bool requireInt(const QJsonObject &object, const char *key, int *value, QString *error)
{
    if (!object.contains(keyName(key))) {
        setError(error, QStringLiteral("\"%1\" is missing").arg(keyName(key)));
        return false;
    }
    if (!integerFromJson(object.value(keyName(key)), value)) {
        setError(error, QStringLiteral("\"%1\" is not a whole number").arg(keyName(key)));
        return false;
    }
    return true;
}

bool optionalInt(const QJsonObject &object, const char *key, int fallback, int *value, QString *error)
{
    if (!object.contains(keyName(key))) {
        *value = fallback;
        return true;
    }
    if (!integerFromJson(object.value(keyName(key)), value)) {
        setError(error, QStringLiteral("\"%1\" is not a whole number").arg(keyName(key)));
        return false;
    }
    return true;
}

bool optionalReal(const QJsonObject &object, const char *key, qreal fallback, qreal *value, QString *error)
{
    if (!object.contains(keyName(key))) {
        *value = fallback;
        return true;
    }
    const QJsonValue member = object.value(keyName(key));
    if (!member.isDouble() || !std::isfinite(member.toDouble())) {
        setError(error, QStringLiteral("\"%1\" is not a number").arg(keyName(key)));
        return false;
    }
    *value = qreal(member.toDouble());
    return true;
}

bool optionalString(const QJsonObject &object, const char *key, const QString &fallback, QString *value, QString *error)
{
    if (!object.contains(keyName(key))) {
        *value = fallback;
        return true;
    }
    const QJsonValue member = object.value(keyName(key));
    if (!member.isString()) {
        setError(error, QStringLiteral("\"%1\" is not a string").arg(keyName(key)));
        return false;
    }
    *value = member.toString();
    return true;
}

bool optionalBool(const QJsonObject &object, const char *key, bool fallback, bool *value, QString *error)
{
    if (!object.contains(keyName(key))) {
        *value = fallback;
        return true;
    }
    const QJsonValue member = object.value(keyName(key));
    if (!member.isBool()) {
        setError(error, QStringLiteral("\"%1\" is not true or false").arg(keyName(key)));
        return false;
    }
    *value = member.toBool();
    return true;
}

bool parsePages(const QJsonArray &array, QVector<QSize> *pages, QString *error)
{
    if (array.isEmpty()) {
        setError(error, QStringLiteral("the file lists no pages"));
        return false;
    }
    pages->reserve(array.size());
    for (int index = 0; index < array.size(); ++index) {
        if (!array.at(index).isObject()) {
            setError(error, QStringLiteral("page %1 is not an object").arg(index + 1));
            return false;
        }
        const QJsonObject page = array.at(index).toObject();
        int storedIndex = index;
        if (!optionalInt(page, "index", index, &storedIndex, error)) {
            return false;
        }
        if (storedIndex != index) {
            setError(error, QStringLiteral("page %1 is listed at position %2").arg(storedIndex + 1).arg(index + 1));
            return false;
        }
        int width = 0;
        int height = 0;
        if (!requireInt(page, "width", &width, error) || !requireInt(page, "height", &height, error)) {
            return false;
        }
        if (width < 0 || height < 0) {
            setError(error, QStringLiteral("page %1 has a negative size").arg(index + 1));
            return false;
        }
        // A page that was never measured has no size; it is written as 0 x 0 and
        // read back as "no size", which is what the reader tests for.
        pages->append((width > 0 && height > 0) ? QSize(width, height) : QSize());
    }
    return true;
}

bool parseCuts(const QJsonArray &array, int pageCount, QVector<Cut> *cuts, QString *error)
{
    cuts->reserve(array.size());
    for (int index = 0; index < array.size(); ++index) {
        if (!array.at(index).isObject()) {
            setError(error, QStringLiteral("cut %1 is not an object").arg(index + 1));
            return false;
        }
        const QJsonObject entry = array.at(index).toObject();
        Cut cut;
        if (!requireInt(entry, "virtualPage", &cut.virtualPage, error)) {
            return false;
        }
        if (cut.virtualPage != index + 1) {
            setError(error, QStringLiteral("cut %1 is numbered %2").arg(index + 1).arg(cut.virtualPage));
            return false;
        }
        const QJsonValue bands = entry.value(QStringLiteral("bands"));
        if (!bands.isArray()) {
            setError(error, QStringLiteral("cut %1 has no bands").arg(cut.virtualPage));
            return false;
        }
        for (const QJsonValue &band : bands.toArray()) {
            if (!band.isObject()) {
                setError(error, QStringLiteral("a band of page %1 is not an object").arg(cut.virtualPage));
                return false;
            }
            const QJsonObject fields = band.toObject();
            int page = 0;
            int top = 0;
            int bottom = 0;
            if (!requireInt(fields, "page", &page, error) || !requireInt(fields, "top", &top, error) ||
                !requireInt(fields, "bottom", &bottom, error)) {
                return false;
            }
            if (page < 1 || page > pageCount) {
                setError(error, QStringLiteral("page %1 names a file page the file does not have").arg(cut.virtualPage));
                return false;
            }
            if (top < 0 || bottom <= top) {
                setError(error, QStringLiteral("page %1 has a band that is empty or reversed").arg(cut.virtualPage));
                return false;
            }
            Slice slice;
            slice.sourcePage = page - 1;
            slice.top = top;
            slice.bottom = bottom;
            cut.bands.append(slice);
        }
        if (cut.bands.isEmpty()) {
            setError(error, QStringLiteral("page %1 shows no rows").arg(cut.virtualPage));
            return false;
        }
        QString rule;
        if (!optionalString(entry, "rule", QStringLiteral("start"), &rule, error)) {
            return false;
        }
        if (!ruleFromName(rule, &cut.rule)) {
            setError(error, QStringLiteral("page %1 names the unknown rule \"%2\"").arg(cut.virtualPage).arg(rule));
            return false;
        }
        if (!optionalBool(entry, "folded", false, &cut.folded, error)) {
            return false;
        }
        cuts->append(cut);
    }
    return true;
}

bool parseRejections(const QJsonArray &array, int pageCount, QVector<Rejection> *rejected, QString *error)
{
    rejected->reserve(array.size());
    for (const QJsonValue &value : array) {
        if (!value.isObject()) {
            setError(error, QStringLiteral("a rejected cut is not an object"));
            return false;
        }
        const QJsonObject entry = value.toObject();
        Rejection rejection;
        if (!requireInt(entry, "page", &rejection.page, error) ||
            !requireInt(entry, "row", &rejection.row, error) ||
            !requireInt(entry, "wantedPage", &rejection.wantedPage, error) ||
            !requireInt(entry, "wantedRow", &rejection.wantedRow, error)) {
            return false;
        }
        if (rejection.page < 1 || rejection.page > pageCount || rejection.row < 0 ||
            rejection.wantedPage < 1 || rejection.wantedPage > pageCount || rejection.wantedRow < 0) {
            setError(error, QStringLiteral("a rejected cut names a row the file does not have"));
            return false;
        }
        QString reason;
        if (!optionalString(entry, "reason", QStringLiteral("no-gap"), &reason, error)) {
            return false;
        }
        if (!rejectFromName(reason, &rejection.reason)) {
            setError(error, QStringLiteral("a rejected cut names the unknown reason \"%1\"").arg(reason));
            return false;
        }
        rejected->append(rejection);
    }
    return true;
}

bool parsePageAndRow(const QJsonObject &entry, int pageCount, QPoint *mark, QString *error)
{
    int page = 0;
    int row = 0;
    if (!requireInt(entry, "page", &page, error) || !requireInt(entry, "row", &row, error)) {
        return false;
    }
    if (page < 1 || page > pageCount || row < 0) {
        setError(error, QStringLiteral("a mark names a row the file does not have"));
        return false;
    }
    *mark = QPoint(page - 1, row);
    return true;
}

// The reader's own cut layer. It is a top-level member of the file, so a build
// that does not know it keeps it as an unknown member and writes it back.
bool parseUserMarks(const QJsonObject &marks, int pageCount, Document *document, QString *error)
{
    const QJsonValue cuts = marks.value(QStringLiteral("cuts"));
    if (!cuts.isUndefined() && !cuts.isArray()) {
        setError(error, QStringLiteral("\"userMarks.cuts\" is not a list"));
        return false;
    }
    for (const QJsonValue &value : cuts.toArray()) {
        QPoint mark;
        if (!parsePageAndRow(value.toObject(), pageCount, &mark, error)) {
            return false;
        }
        UserCut cut;
        cut.page = mark.x();
        cut.row = mark.y();
        document->userMarks.cuts.append(cut);
    }

    const QJsonValue discards = marks.value(QStringLiteral("discards"));
    if (!discards.isUndefined() && !discards.isArray()) {
        setError(error, QStringLiteral("\"userMarks.discards\" is not a list"));
        return false;
    }
    for (const QJsonValue &value : discards.toArray()) {
        const QJsonObject entry = value.toObject();
        int page = 0;
        int top = 0;
        int bottom = 0;
        if (!requireInt(entry, "page", &page, error) || !requireInt(entry, "top", &top, error) ||
            !requireInt(entry, "bottom", &bottom, error)) {
            return false;
        }
        if (page < 1 || page > pageCount || top < 0 || bottom <= top) {
            setError(error, QStringLiteral("a dropped range names rows the file does not have"));
            return false;
        }
        const QSize size = document->pages.value(page - 1);
        if (size.isValid() && bottom > size.height()) {
            setError(error, QStringLiteral("a dropped range names a row below the page"));
            return false;
        }
        UserDiscard discard;
        discard.page = page - 1;
        discard.top = top;
        discard.bottom = bottom;
        document->userMarks.discards.append(discard);
    }

    const QJsonValue disabled = marks.value(QStringLiteral("disabledCuts"));
    if (!disabled.isUndefined() && !disabled.isArray()) {
        setError(error, QStringLiteral("\"userMarks.disabledCuts\" is not a list"));
        return false;
    }
    for (const QJsonValue &value : disabled.toArray()) {
        QPoint mark;
        if (!parsePageAndRow(value.toObject(), pageCount, &mark, error)) {
            return false;
        }
        DisabledCut cut;
        cut.page = mark.x();
        cut.row = mark.y();
        document->userMarks.disabledCuts.append(cut);
    }

    const QJsonValue keeps = marks.value(QStringLiteral("keeps"));
    if (!keeps.isUndefined() && !keeps.isArray()) {
        setError(error, QStringLiteral("\"userMarks.keeps\" is not a list"));
        return false;
    }
    for (const QJsonValue &value : keeps.toArray()) {
        const QJsonObject entry = value.toObject();
        int page = 0;
        int top = 0;
        int bottom = 0;
        if (!requireInt(entry, "page", &page, error) || !requireInt(entry, "top", &top, error) ||
            !requireInt(entry, "bottom", &bottom, error)) {
            return false;
        }
        if (page < 1 || page > pageCount || top < 0 || bottom <= top) {
            setError(error, QStringLiteral("a kept range names rows the file does not have"));
            return false;
        }
        const QSize size = document->pages.value(page - 1);
        if (size.isValid() && bottom > size.height()) {
            setError(error, QStringLiteral("a kept range names a row below the page"));
            return false;
        }
        UserKeep keep;
        keep.page = page - 1;
        keep.top = top;
        keep.bottom = bottom;
        document->userMarks.keeps.append(keep);
    }

    const QJsonValue unfolds = marks.value(QStringLiteral("unfolds"));
    if (!unfolds.isUndefined() && !unfolds.isArray()) {
        setError(error, QStringLiteral("\"userMarks.unfolds\" is not a list"));
        return false;
    }
    for (const QJsonValue &value : unfolds.toArray()) {
        QPoint mark;
        if (!parsePageAndRow(value.toObject(), pageCount, &mark, error)) {
            return false;
        }
        UserUnfold unfold;
        unfold.page = mark.x();
        unfold.row = mark.y();
        document->userMarks.unfolds.append(unfold);
    }

    document->userMarks = normalizeUserMarks(document->userMarks);
    return true;
}

// One list of seam answers, either the reader's (`marks.seams`) or the
// measurement's (`machineSeams`). A missing member is an empty list: an older file
// has no machine answer, and a new one may have no reader answer.
bool parseSeamMarks(const QJsonValue &value, const char *name, int pageCount, QVector<SeamMark> *marks,
                    QString *error)
{
    if (value.isUndefined()) {
        return true;
    }
    if (!value.isArray()) {
        setError(error, QStringLiteral("\"%1\" is not a list").arg(QString::fromLatin1(name)));
        return false;
    }
    for (const QJsonValue &entryValue : value.toArray()) {
        const QJsonObject entry = entryValue.toObject();
        SeamMark mark;
        if (!requireInt(entry, "page", &mark.page, error)) {
            return false;
        }
        int stored = 0;
        if (!requireInt(entry, "value", &stored, error)) {
            return false;
        }
        if (mark.page < 1 || mark.page >= pageCount || stored < -1 || stored > 2) {
            setError(error, QStringLiteral("a seam mark names a pair the file does not have"));
            return false;
        }
        mark.value = qint8(stored);
        marks->append(mark);
    }
    return true;
}

bool parseMarks(const QJsonObject &marks, int pageCount, Document *document, QString *error)
{
    if (!parseSeamMarks(marks.value(QStringLiteral("seams")), "marks.seams", pageCount, &document->seams,
                        error)) {
        return false;
    }

    const QJsonValue splits = marks.value(QStringLiteral("forcedSplits"));
    if (!splits.isUndefined() && !splits.isArray()) {
        setError(error, QStringLiteral("\"marks.forcedSplits\" is not a list"));
        return false;
    }
    for (const QJsonValue &value : splits.toArray()) {
        QPoint mark;
        if (!parsePageAndRow(value.toObject(), pageCount, &mark, error)) {
            return false;
        }
        document->forcedSplits.append(mark);
    }

    const QJsonValue joins = marks.value(QStringLiteral("manualJoins"));
    if (!joins.isUndefined() && !joins.isArray()) {
        setError(error, QStringLiteral("\"marks.manualJoins\" is not a list"));
        return false;
    }
    for (const QJsonValue &value : joins.toArray()) {
        QPoint mark;
        if (!parsePageAndRow(value.toObject(), pageCount, &mark, error)) {
            return false;
        }
        document->manualJoins.append(mark);
    }

    const QJsonValue rotations = marks.value(QStringLiteral("rotations"));
    if (!rotations.isUndefined() && !rotations.isArray()) {
        setError(error, QStringLiteral("\"marks.rotations\" is not a list"));
        return false;
    }
    for (const QJsonValue &value : rotations.toArray()) {
        QPoint mark;
        if (!parsePageAndRow(value.toObject(), pageCount, &mark, error)) {
            return false;
        }
        int transform = 0;
        if (!requireInt(value.toObject(), "transform", &transform, error)) {
            return false;
        }
        if (transform < 0 || transform > 7) {
            setError(error, QStringLiteral("a rotation names an impossible orientation"));
            return false;
        }
        TransformMark rotation;
        rotation.page = mark.x();
        rotation.row = mark.y();
        rotation.transform = quint8(transform);
        document->rotations.append(rotation);
    }

    const QJsonValue anchors = marks.value(QStringLiteral("cutAnchors"));
    if (!anchors.isUndefined() && !anchors.isArray()) {
        setError(error, QStringLiteral("\"marks.cutAnchors\" is not a list"));
        return false;
    }
    for (const QJsonValue &value : anchors.toArray()) {
        int page = 0;
        if (!integerFromJson(value, &page) || page < 1 || page > pageCount) {
            setError(error, QStringLiteral("a jump anchor names a page the file does not have"));
            return false;
        }
        document->cutAnchors.append(page - 1);
    }
    return true;
}

bool parseColor(const QJsonObject &entry, BackgroundColor *color, QString *error)
{
    int red = 0;
    int green = 0;
    int blue = 0;
    int tolerance = 0;
    if (!requireInt(entry, "red", &red, error) || !requireInt(entry, "green", &green, error) ||
        !requireInt(entry, "blue", &blue, error) || !requireInt(entry, "tolerance", &tolerance, error)) {
        return false;
    }
    if (red < 0 || red > 255 || green < 0 || green > 255 || blue < 0 || blue > 255 || tolerance < 0 ||
        tolerance > 255) {
        setError(error, QStringLiteral("a background colour is out of range"));
        return false;
    }
    color->red = red;
    color->green = green;
    color->blue = blue;
    color->tolerance = tolerance;
    return true;
}

bool parseBackground(const QJsonObject &object, Document *document, QString *error)
{
    const QJsonValue kept = object.value(QStringLiteral("kept"));
    if (!kept.isUndefined() && !kept.isArray()) {
        setError(error, QStringLiteral("\"background.kept\" is not a list"));
        return false;
    }
    for (const QJsonValue &value : kept.toArray()) {
        BackgroundColor color;
        if (!parseColor(value.toObject(), &color, error)) {
            return false;
        }
        document->background.append(color);
    }

    const QJsonValue candidates = object.value(QStringLiteral("candidates"));
    if (!candidates.isUndefined() && !candidates.isArray()) {
        setError(error, QStringLiteral("\"background.candidates\" is not a list"));
        return false;
    }
    for (const QJsonValue &value : candidates.toArray()) {
        const QJsonObject entry = value.toObject();
        BackgroundCandidate candidate;
        if (!parseColor(entry, &candidate.color, error)) {
            return false;
        }
        if (!requireInt(entry, "pages", &candidate.pages, error) ||
            !requireInt(entry, "bands", &candidate.bands, error)) {
            return false;
        }
        if (candidate.pages < 0 || candidate.bands < 0) {
            setError(error, QStringLiteral("a background candidate has a negative count"));
            return false;
        }
        const QJsonValue examples = entry.value(QStringLiteral("examples"));
        if (!examples.isUndefined() && !examples.isArray()) {
            setError(error, QStringLiteral("a background candidate has no list of pages"));
            return false;
        }
        for (const QJsonValue &example : examples.toArray()) {
            int page = 0;
            if (!integerFromJson(example, &page) || page < 1 || page > document->pages.size()) {
                setError(error, QStringLiteral("a background candidate names a page the file does not have"));
                return false;
            }
            candidate.examples.append(page);
        }
        document->backgroundCandidates.append(candidate);
    }
    return true;
}

bool parseSettings(const QJsonObject &object, Settings *settings, QString *error)
{
    QString gapMode;
    if (!optionalString(object, "gapMode", QStringLiteral("compress"), &gapMode, error)) {
        return false;
    }
    if (gapMode == QStringLiteral("compress")) {
        settings->gapMode = GapMode::Compress;
    } else if (gapMode == QStringLiteral("keep")) {
        settings->gapMode = GapMode::Keep;
    } else {
        setError(error, QStringLiteral("the unknown empty-band mode \"%1\"").arg(gapMode));
        return false;
    }

    QString marginMode;
    if (!optionalString(object, "gapMarginMode", QStringLiteral("fixed"), &marginMode, error)) {
        return false;
    }
    if (marginMode == QStringLiteral("fixed")) {
        settings->gapMarginMode = GapMarginMode::Fixed;
    } else if (marginMode == QStringLiteral("percent")) {
        settings->gapMarginMode = GapMarginMode::Percent;
    } else {
        setError(error, QStringLiteral("the unknown empty-band margin \"%1\"").arg(marginMode));
        return false;
    }

    int drift = 0;
    int pixels = 0;
    if (!optionalInt(object, "bandDrift", settings->bandDrift, &drift, error) ||
        !optionalInt(object, "gapMarginPixels", settings->gapMarginPixels, &pixels, error)) {
        return false;
    }
    settings->bandDrift = drift;
    settings->gapMarginPixels = pixels;
    return optionalReal(object, "gapMarginPercent", settings->gapMarginPercent, &settings->gapMarginPercent, error) &&
            optionalReal(object, "pageAspect", settings->pageAspect, &settings->pageAspect, error) &&
            optionalReal(object, "minPanelAspect", settings->minPanelAspect, &settings->minPanelAspect, error) &&
            optionalReal(object, "widthTolerance", settings->widthTolerance, &settings->widthTolerance, error) &&
            // A file written before the allowance travelled keeps the default:
            // it was cut with that value, because the reader never chose another.
            optionalReal(object, "dialogueOvershoot", settings->dialogueOvershoot,
                         &settings->dialogueOvershoot, error);
}

bool parseMeasurement(const QJsonValue &value, Document *document, QString *error)
{
    if (value.isNull() || value.isUndefined()) {
        return true;
    }
    if (!value.isObject()) {
        setError(error, QStringLiteral("\"measurement\" is not an object"));
        return false;
    }
    const QJsonObject blob = value.toObject();
    QString encoding;
    if (!optionalString(blob, "encoding", QStringLiteral("base64"), &encoding, error)) {
        return false;
    }
    if (encoding != QStringLiteral("base64")) {
        setError(error, QStringLiteral("the measurement is not base64"));
        return false;
    }
    QString data;
    if (!optionalString(blob, "data", QString(), &data, error)) {
        return false;
    }
    const QByteArray measurement = QByteArray::fromBase64(data.toLatin1());
    if (measurement.isEmpty()) {
        // A measurement object with no bytes is not a measurement; the cuts are
        // still valid, so the file stays readable.
        return true;
    }
    int bytes = measurement.size();
    if (!optionalInt(blob, "bytes", bytes, &bytes, error)) {
        return false;
    }
    if (bytes != measurement.size()) {
        setError(error, QStringLiteral("the measurement is %1 bytes but claims %2").arg(measurement.size()).arg(bytes));
        return false;
    }
    int contentVersion = 0;
    if (!optionalInt(blob, "contentVersion", document->contentVersion, &contentVersion, error)) {
        return false;
    }
    // A measurement of another content version cannot be decoded by this build.
    // The file is still worth reading for its cuts, so the blob is dropped and the
    // pages are measured again when they are needed.
    if (contentVersion == int(kContentVersion)) {
        document->measurement = measurement;
    }
    return true;
}

const QSet<QString> &knownMembers()
{
    static const QSet<QString> members {
        QStringLiteral("format"), QStringLiteral("formatVersion"), QStringLiteral("_readme"),
        QStringLiteral("generator"), QStringLiteral("comic"), QStringLiteral("versions"),
        QStringLiteral("settings"), QStringLiteral("kind"), QStringLiteral("pages"),
        QStringLiteral("cuts"), QStringLiteral("rejected"), QStringLiteral("machineSeams"),
        QStringLiteral("marks"), QStringLiteral("userMarks"),
        QStringLiteral("background"), QStringLiteral("measurement"), QStringLiteral("savedAt")
    };
    return members;
}

} // namespace

QString pathFor(const QString &comicPath)
{
    const QFileInfo info(comicPath);
    if (info.isDir()) {
        // Never inside the folder: the page count and the cache key count the files
        // it holds, and a cut file would change both.
        return QDir(info.absolutePath()).filePath(info.fileName() + QString::fromLatin1(kFileSuffix));
    }
    return info.absoluteFilePath() + QString::fromLatin1(kFileSuffix);
}

namespace {

struct Identified {
    qint64 size = 0;
    QString identity;
};

// The whole identity is computed once here: a file is hashed on its first half
// megabyte, a folder on the names and sizes of the files it holds (sorted by
// name, so the order the file system returns them in does not matter).
Identified identify(const QString &comicPath)
{
    const QFileInfo info(comicPath);
    Identified identified;
    QCryptographicHash hash(QCryptographicHash::Sha1);
    if (info.isDir()) {
        QFileInfoList files = QDir(info.absoluteFilePath()).entryInfoList(QDir::Files);
        std::sort(files.begin(), files.end(), [](const QFileInfo &left, const QFileInfo &right) {
            return QString::compare(left.fileName(), right.fileName(), Qt::CaseSensitive) < 0;
        });
        for (const QFileInfo &file : files) {
            hash.addData(file.fileName().toUtf8());
            hash.addData(QByteArrayLiteral("\t"));
            hash.addData(QByteArray::number(file.size()));
            hash.addData(QByteArrayLiteral("\n"));
            identified.size = qBound(qint64(0), identified.size + file.size(), kMaxFileSize);
        }
    } else {
        identified.size = qBound(qint64(0), info.size(), kMaxFileSize);
        QFile file(info.absoluteFilePath());
        if (file.open(QIODevice::ReadOnly)) {
            hash.addData(file.read(kReadBlock));
        }
    }
    identified.identity = QString::fromLatin1(hash.result().toHex());
    if (!info.isDir()) {
        // The same shape as `comic_info.hash` in the library: the digest of the
        // first half megabyte followed by the size. A book therefore has one
        // identity in the cut file and in the database of its library.
        identified.identity += QString::number(identified.size);
    }
    return identified;
}

} // namespace

QString identityFor(const QString &comicPath)
{
    return identify(comicPath).identity;
}

Comic describe(const QString &comicPath)
{
    const QFileInfo info(comicPath);
    const Identified identified = identify(comicPath);
    Comic comic;
    comic.fileName = info.fileName();
    comic.size = identified.size;
    comic.identity = identified.identity;
    return comic;
}

QString ruleName(CutRule rule)
{
    switch (rule) {
    case CutRule::Start:
        return QStringLiteral("start");
    case CutRule::Gap:
        return QStringLiteral("gap");
    case CutRule::Height:
        return QStringLiteral("height");
    case CutRule::Seam:
        return QStringLiteral("seam");
    case CutRule::Manual:
        return QStringLiteral("manual");
    case CutRule::Dialogue:
        return QStringLiteral("dialogue");
    case CutRule::Balloon:
        return QStringLiteral("balloon");
    case CutRule::Aspect:
        return QStringLiteral("aspect");
    case CutRule::HardBlank:
        return QStringLiteral("hard-blank");
    case CutRule::Grid:
        return QStringLiteral("grid");
    case CutRule::GapAudit:
        return QStringLiteral("gap-audit");
    case CutRule::Gutter:
        return QStringLiteral("gutter");
    case CutRule::Step:
        return QStringLiteral("step");
    }
    return QStringLiteral("unknown");
}

bool ruleFromName(const QString &name, CutRule *rule)
{
    static const QVector<QPair<QString, CutRule>> names {
        { QStringLiteral("start"), CutRule::Start },
        { QStringLiteral("gap"), CutRule::Gap },
        { QStringLiteral("height"), CutRule::Height },
        { QStringLiteral("seam"), CutRule::Seam },
        { QStringLiteral("manual"), CutRule::Manual },
        { QStringLiteral("dialogue"), CutRule::Dialogue },
        { QStringLiteral("balloon"), CutRule::Balloon },
        { QStringLiteral("aspect"), CutRule::Aspect },
        { QStringLiteral("hard-blank"), CutRule::HardBlank },
        { QStringLiteral("grid"), CutRule::Grid },
        { QStringLiteral("gap-audit"), CutRule::GapAudit },
        { QStringLiteral("gutter"), CutRule::Gutter },
        { QStringLiteral("step"), CutRule::Step }
    };
    for (const QPair<QString, CutRule> &entry : names) {
        if (entry.first == name) {
            if (rule != nullptr) {
                *rule = entry.second;
            }
            return true;
        }
    }
    return false;
}

QString rejectName(CutReject reason)
{
    switch (reason) {
    case CutReject::Fold:
        return QStringLiteral("fold");
    case CutReject::Dialogue:
        return QStringLiteral("dialogue");
    case CutReject::Thin:
        return QStringLiteral("thin");
    case CutReject::Text:
        return QStringLiteral("text");
    case CutReject::Artwork:
        return QStringLiteral("artwork");
    case CutReject::NoGap:
        return QStringLiteral("no-gap");
    }
    return QStringLiteral("unknown");
}

bool rejectFromName(const QString &name, CutReject *reason)
{
    static const QVector<QPair<QString, CutReject>> names {
        { QStringLiteral("fold"), CutReject::Fold },
        { QStringLiteral("dialogue"), CutReject::Dialogue },
        { QStringLiteral("thin"), CutReject::Thin },
        { QStringLiteral("text"), CutReject::Text },
        { QStringLiteral("artwork"), CutReject::Artwork },
        { QStringLiteral("no-gap"), CutReject::NoGap }
    };
    for (const QPair<QString, CutReject> &entry : names) {
        if (entry.first == name) {
            if (reason != nullptr) {
                *reason = entry.second;
            }
            return true;
        }
    }
    return false;
}

SliceSettings sliceSettingsOf(const Settings &settings)
{
    SliceSettings slice;
    slice.minPanelAspect = settings.minPanelAspect;
    slice.widthTolerance = settings.widthTolerance;
    slice.gapMode = settings.gapMode;
    slice.gapMarginMode = settings.gapMarginMode;
    slice.gapMarginPixels = settings.gapMarginPixels;
    slice.gapMarginPercent = settings.gapMarginPercent;
    slice.maxPageAspect = settings.pageAspect;
    slice.dialogueOvershoot = settings.dialogueOvershoot;
    return slice;
}

Document documentFrom(const State &state, const QString &comicPath, const Settings &settings,
                      const QVector<Cut> &cuts, const QVector<Rejection> &rejected, bool withMeasurement)
{
    Document document;
    document.comic = describe(comicPath);
    document.generatorVersion = QString::fromLatin1(VERSION);
    document.savedAt = QDateTime::currentDateTimeUtc();
    document.analysisVersion = state.analysisVersion;
    document.contentVersion = int(kContentVersion);
    document.slicingVersion = kSlicingVersion;
    document.settings = settings;
    document.decided = state.decided;
    document.webtoon = state.webtoon;
    // `complete` means "the cuts below describe the whole book". A document with
    // no cut table is a snapshot of the pages, the seams and the layer, and the
    // next reader resumes from it instead of demanding a table it does not hold
    // (I20, 0060).
    document.complete = state.complete && !cuts.isEmpty();
    document.pages = state.sizes;
    document.cuts = cuts;
    document.rejected = rejected;
    for (int page = 0; page < state.seamOverrides.size(); ++page) {
        if (state.seamOverrides.at(page) >= 0) {
            SeamMark mark;
            mark.page = page + 1;
            mark.value = state.seamOverrides.at(page);
            document.seams.append(mark);
        }
    }
    // The machine's answer on the same pairs. It is written even when the reader
    // marked the seam, so the file says both what the machine decided and what
    // the reader decided (I24).
    for (int page = 0; page < state.joins.size(); ++page) {
        const qint8 verdict = state.joins.at(page);
        if (verdict < 0) {
            continue;
        }
        SeamMark mark;
        mark.page = page + 1;
        mark.value = qBound(qint8(0), verdict, qint8(2));
        document.machineSeams.append(mark);
    }
    document.forcedSplits = state.forcedSplits;
    document.manualJoins = state.manualJoins;
    document.rotations = state.rotations;
    document.userMarks = normalizeUserMarks(state.userMarks);
    document.cutAnchors = state.cutAnchors;
    document.background = state.background;
    document.backgroundCandidates = state.backgroundCandidates;
    // A half-measured book is written without its measurement: the next reader
    // would have to re-measure the missing pages anyway, and the cuts of a
    // half-measured book are not what the file is for.
    if (withMeasurement && state.contentComplete()) {
        document.measurement = encodeContent(state);
    }
    return document;
}

State stateFrom(const Document &document)
{
    State state;
    state.decided = document.decided;
    state.webtoon = document.webtoon;
    state.complete = document.complete;
    state.sizes = document.pages;
    state.analysisVersion = document.analysisVersion;
    state.rotations = document.rotations;
    state.forcedSplits = document.forcedSplits;
    state.manualJoins = document.manualJoins;
    state.userMarks = document.userMarks;
    state.cutAnchors = document.cutAnchors;
    state.background = document.background;
    state.backgroundCandidates = document.backgroundCandidates;

    // The cut table the file carries (I27). It is adopted as it stands when the
    // rule that made it is this build's rule and the bands fit the pages the file
    // describes; the settings are compared where the reader knows them
    // (`Render::adoptWebtoonCutTable`), because the file does not know the
    // reader's. A table of another rule is not read at all: its rows name another
    // drawing, the same reason a slicing-version bump drops the reader's own cuts.
    if (!document.cuts.isEmpty() && document.slicingVersion == kSlicingVersion) {
        QVector<BandedSlice> table;
        QVector<SliceOrigin> origins;
        table.reserve(document.cuts.size());
        origins.reserve(document.cuts.size());
        for (const Cut &cut : document.cuts) {
            BandedSlice page;
            page.bands = cut.bands;
            table.append(page);
            SliceOrigin origin;
            origin.rule = cut.rule;
            origin.folded = cut.folded;
            origins.append(origin);
        }
        if (cutTableFitsPages(table, document.pages)) {
            state.table = table;
            state.tableOrigins = origins;
            state.tableSettings = sliceSettingsOf(document.settings);
        }
    }

    const int pairs = qMax(0, document.pages.size() - 1);
    state.seamOverrides = QVector<qint8>(pairs, -1);
    for (const SeamMark &mark : document.seams) {
        if (mark.page >= 1 && mark.page <= pairs) {
            state.seamOverrides[mark.page - 1] = mark.value;
        }
    }
    // The machine's answer, when the file carries it. An older file does not, and
    // the vector is left empty so the reader falls back to its cache and samples
    // the seams again, exactly as before.
    if (!document.machineSeams.isEmpty()) {
        state.joins = QVector<qint8>(pairs, -1);
        for (const SeamMark &mark : document.machineSeams) {
            if (mark.page >= 1 && mark.page <= pairs) {
                state.joins[mark.page - 1] = mark.value;
            }
        }
    }

    if (!document.measurement.isEmpty() && document.contentVersion == int(kContentVersion)) {
        decodeContent(document.measurement, &state);
    }
    return state;
}

QByteArray toJson(const Document &document)
{
    QVector<QByteArray> pages;
    pages.reserve(document.pages.size());
    for (int index = 0; index < document.pages.size(); ++index) {
        const QSize size = document.pages.at(index);
        pages.append("{ \"index\": " + number(index) + ", \"width\": " + number(qMax(0, size.width())) +
                     ", \"height\": " + number(qMax(0, size.height())) + " }");
    }

    QVector<QByteArray> cuts;
    cuts.reserve(document.cuts.size());
    for (const Cut &cut : document.cuts) {
        QByteArray bands = "[ ";
        for (int index = 0; index < cut.bands.size(); ++index) {
            const Slice &band = cut.bands.at(index);
            if (index > 0) {
                bands += ", ";
            }
            bands += "{ \"page\": " + number(band.sourcePage + 1) + ", \"top\": " + number(band.top) +
                    ", \"bottom\": " + number(band.bottom) + " }";
        }
        bands += " ]";
        cuts.append("{ \"virtualPage\": " + number(cut.virtualPage) + ", \"bands\": " + bands +
                    ", \"rule\": " + quoted(ruleName(cut.rule)) + ", \"folded\": " + boolean(cut.folded) + " }");
    }

    QVector<QByteArray> rejected;
    rejected.reserve(document.rejected.size());
    for (const Rejection &rejection : document.rejected) {
        rejected.append("{ \"page\": " + number(rejection.page) + ", \"row\": " + number(rejection.row) +
                        ", \"wantedPage\": " + number(rejection.wantedPage) + ", \"wantedRow\": " +
                        number(rejection.wantedRow) + ", \"reason\": " + quoted(rejectName(rejection.reason)) + " }");
    }

    QVector<QByteArray> seams;
    seams.reserve(document.seams.size());
    for (const SeamMark &mark : document.seams) {
        seams.append("{ \"page\": " + number(mark.page) + ", \"value\": " + number(int(mark.value)) + " }");
    }

    QVector<QByteArray> splits;
    splits.reserve(document.forcedSplits.size());
    for (const QPoint &mark : document.forcedSplits) {
        splits.append("{ \"page\": " + number(mark.x() + 1) + ", \"row\": " + number(mark.y()) + " }");
    }

    QVector<QByteArray> joins;
    joins.reserve(document.manualJoins.size());
    for (const QPoint &mark : document.manualJoins) {
        joins.append("{ \"page\": " + number(mark.x() + 1) + ", \"row\": " + number(mark.y()) + " }");
    }

    QVector<QByteArray> rotations;
    rotations.reserve(document.rotations.size());
    for (const TransformMark &mark : document.rotations) {
        rotations.append("{ \"page\": " + number(mark.page + 1) + ", \"row\": " + number(mark.row) +
                         ", \"transform\": " + number(int(mark.transform)) + " }");
    }

    const UserMarks userLayer = normalizeUserMarks(document.userMarks);
    QVector<QByteArray> userCuts;
    userCuts.reserve(userLayer.cuts.size());
    for (const UserCut &cut : userLayer.cuts) {
        userCuts.append("{ \"page\": " + number(cut.page + 1) + ", \"row\": " + number(cut.row) + " }");
    }
    QVector<QByteArray> userDiscards;
    userDiscards.reserve(userLayer.discards.size());
    for (const UserDiscard &discard : userLayer.discards) {
        userDiscards.append("{ \"page\": " + number(discard.page + 1) + ", \"top\": " + number(discard.top) +
                            ", \"bottom\": " + number(discard.bottom) + " }");
    }
    QVector<QByteArray> userDisabled;
    userDisabled.reserve(userLayer.disabledCuts.size());
    for (const DisabledCut &cut : userLayer.disabledCuts) {
        userDisabled.append("{ \"page\": " + number(cut.page + 1) + ", \"row\": " + number(cut.row) + " }");
    }
    QVector<QByteArray> userKeeps;
    userKeeps.reserve(userLayer.keeps.size());
    for (const UserKeep &keep : userLayer.keeps) {
        userKeeps.append("{ \"page\": " + number(keep.page + 1) + ", \"top\": " + number(keep.top) + ", \"bottom\": " +
                         number(keep.bottom) + " }");
    }
    QVector<QByteArray> userUnfolds;
    userUnfolds.reserve(userLayer.unfolds.size());
    for (const UserUnfold &unfold : userLayer.unfolds) {
        userUnfolds.append("{ \"page\": " + number(unfold.page + 1) + ", \"row\": " + number(unfold.row) + " }");
    }

    QVector<int> anchors;
    anchors.reserve(document.cutAnchors.size());
    for (const int page : document.cutAnchors) {
        anchors.append(page + 1);
    }

    QVector<QByteArray> kept;
    kept.reserve(document.background.size());
    for (const BackgroundColor &color : document.background) {
        kept.append("{ \"red\": " + number(color.red) + ", \"green\": " + number(color.green) + ", \"blue\": " +
                    number(color.blue) + ", \"tolerance\": " + number(color.tolerance) + " }");
    }

    QVector<QByteArray> candidates;
    candidates.reserve(document.backgroundCandidates.size());
    for (const BackgroundCandidate &candidate : document.backgroundCandidates) {
        candidates.append("{ \"red\": " + number(candidate.color.red) + ", \"green\": " +
                          number(candidate.color.green) + ", \"blue\": " + number(candidate.color.blue) +
                          ", \"tolerance\": " + number(candidate.color.tolerance) + ", \"pages\": " +
                          number(candidate.pages) + ", \"bands\": " + number(candidate.bands) + ", \"examples\": " +
                          inlineNumbers(candidate.examples) + " }");
    }

    QVector<QByteArray> members;
    members.append("  \"format\": " + quoted(QString::fromLatin1(kFormatName)));
    members.append("  \"formatVersion\": " + number(kFormatVersion));
    members.append("  \"_readme\": " + quoted(readmeText()));
    members.append("  \"generator\": { \"name\": \"YACReader\", \"version\": " + quoted(document.generatorVersion) +
                   " }");
    members.append("  \"comic\": { \"fileName\": " + quoted(document.comic.fileName) + ", \"size\": " +
                   number64(document.comic.size) + ", \"sha1\": " + quoted(document.comic.identity) + ", \"pages\": " +
                   number64(document.pages.size()) + " }");
    members.append("  \"versions\": { \"analysis\": " + number(document.analysisVersion) + ", \"content\": " +
                   number(document.contentVersion) + ", \"slicing\": " + number(document.slicingVersion) + " }");

    QByteArray settings = "  \"settings\": {\n";
    settings += "    \"gapMode\": " + quoted(QString::fromLatin1(gapModeName(document.settings.gapMode))) + ",\n";
    settings += "    \"bandDrift\": " + number(document.settings.bandDrift) + ",\n";
    settings += "    \"gapMarginMode\": " + quoted(QString::fromLatin1(marginModeName(document.settings.gapMarginMode))) +
            ",\n";
    settings += "    \"gapMarginPixels\": " + number(document.settings.gapMarginPixels) + ",\n";
    settings += "    \"gapMarginPercent\": " + number(document.settings.gapMarginPercent) + ",\n";
    settings += "    \"pageAspect\": " + number(document.settings.pageAspect) + ",\n";
    settings += "    \"minPanelAspect\": " + number(document.settings.minPanelAspect) + ",\n";
    settings += "    \"widthTolerance\": " + number(document.settings.widthTolerance) + ",\n";
    settings += "    \"dialogueOvershoot\": " + number(document.settings.dialogueOvershoot) + "\n";
    settings += "  }";
    members.append(settings);

    members.append("  \"kind\": { \"decided\": " + boolean(document.decided) + ", \"isWebtoon\": " +
                   boolean(document.webtoon) + ", \"complete\": " + boolean(document.complete) + " }");
    members.append("  \"pages\": " + listOf(pages, "  "));
    members.append("  \"cuts\": " + listOf(cuts, "  "));
    members.append("  \"rejected\": " + listOf(rejected, "  "));

    // The measurement's own seam answer. Top-level, so a build that does not know
    // it writes it back instead of dropping it (I24).
    QVector<QByteArray> machineSeams;
    machineSeams.reserve(document.machineSeams.size());
    for (const SeamMark &mark : document.machineSeams) {
        machineSeams.append("{ \"page\": " + number(mark.page) + ", \"value\": " + number(int(mark.value)) + " }");
    }
    members.append("  \"machineSeams\": " + listOf(machineSeams, "  "));

    QByteArray marks = "  \"marks\": {\n";
    marks += "    \"seams\": " + listOf(seams, "    ") + ",\n";
    marks += "    \"forcedSplits\": " + listOf(splits, "    ") + ",\n";
    marks += "    \"manualJoins\": " + listOf(joins, "    ") + ",\n";
    marks += "    \"rotations\": " + listOf(rotations, "    ") + ",\n";
    marks += "    \"cutAnchors\": " + inlineNumbers(anchors) + "\n";
    marks += "  }";
    members.append(marks);

    QByteArray userMarks = "  \"userMarks\": {\n";
    userMarks += "    \"cuts\": " + listOf(userCuts, "    ") + ",\n";
    userMarks += "    \"discards\": " + listOf(userDiscards, "    ") + ",\n";
    userMarks += "    \"disabledCuts\": " + listOf(userDisabled, "    ") + ",\n";
    userMarks += "    \"keeps\": " + listOf(userKeeps, "    ") + ",\n";
    userMarks += "    \"unfolds\": " + listOf(userUnfolds, "    ") + "\n";
    userMarks += "  }";
    members.append(userMarks);

    QByteArray background = "  \"background\": {\n";
    background += "    \"kept\": " + listOf(kept, "    ") + ",\n";
    background += "    \"candidates\": " + listOf(candidates, "    ") + "\n";
    background += "  }";
    members.append(background);

    if (document.measurement.isEmpty()) {
        members.append("  \"measurement\": null");
    } else {
        QByteArray measurement = "  \"measurement\": {\n";
        measurement += "    \"encoding\": \"base64\",\n";
        measurement += "    \"contentVersion\": " + number(document.contentVersion) + ",\n";
        measurement += "    \"bytes\": " + number64(document.measurement.size()) + ",\n";
        measurement += "    \"data\": " + quoted(QString::fromLatin1(document.measurement.toBase64())) + "\n";
        measurement += "  }";
        members.append(measurement);
    }

    if (document.savedAt.isValid()) {
        members.append("  \"savedAt\": " + quoted(document.savedAt.toUTC().toString(Qt::ISODate)));
    } else {
        members.append("  \"savedAt\": null");
    }

    // A member this build does not know goes after the ones it does, so a reader
    // can still tell the header from the payload.
    for (auto it = document.extra.constBegin(); it != document.extra.constEnd(); ++it) {
        if (knownMembers().contains(it.key())) {
            continue;
        }
        members.append("  " + quoted(it.key()) + ": " + jsonValue(it.value()));
    }

    return "{\n" + members.join(",\n") + "\n}\n";
}

bool fromJson(const QByteArray &json, Document *document, QString *error)
{
    QJsonParseError parseError;
    const QJsonDocument parsed = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        setError(error, QStringLiteral("the file is not JSON: %1").arg(parseError.errorString()));
        return false;
    }
    if (!parsed.isObject()) {
        setError(error, QStringLiteral("the file is not a JSON object"));
        return false;
    }
    const QJsonObject root = parsed.object();

    QString format;
    if (!optionalString(root, "format", QString(), &format, error)) {
        return false;
    }
    if (format != QString::fromLatin1(kFormatName)) {
        setError(error, QStringLiteral("the file is not a YACReader webtoon cut file"));
        return false;
    }
    int formatVersion = 0;
    if (!requireInt(root, "formatVersion", &formatVersion, error)) {
        return false;
    }
    if (formatVersion < 1) {
        setError(error, QStringLiteral("the file has no usable format version"));
        return false;
    }
    if (formatVersion > kFormatVersion) {
        setError(error, QStringLiteral("the file was written by a newer version of YACReader"));
        return false;
    }

    Document loaded;

    const QJsonValue comic = root.value(QStringLiteral("comic"));
    if (!comic.isObject()) {
        setError(error, QStringLiteral("\"comic\" is missing"));
        return false;
    }
    const QJsonObject comicObject = comic.toObject();
    if (!optionalString(comicObject, "fileName", QString(), &loaded.comic.fileName, error) ||
        !optionalString(comicObject, "sha1", QString(), &loaded.comic.identity, error)) {
        return false;
    }
    if (loaded.comic.fileName.isEmpty() || loaded.comic.identity.isEmpty()) {
        setError(error, QStringLiteral("the file does not say which comic it describes"));
        return false;
    }
    const QJsonValue size = comicObject.value(QStringLiteral("size"));
    if (size.isDouble() && std::isfinite(size.toDouble()) && size.toDouble() >= 0) {
        loaded.comic.size = qMin(qint64(size.toDouble()), kMaxFileSize);
    }

    const QJsonValue pages = root.value(QStringLiteral("pages"));
    if (!pages.isArray()) {
        setError(error, QStringLiteral("\"pages\" is missing"));
        return false;
    }
    if (!parsePages(pages.toArray(), &loaded.pages, error)) {
        return false;
    }
    int statedPages = 0;
    if (optionalInt(comicObject, "pages", loaded.pages.size(), &statedPages, error) &&
        statedPages != loaded.pages.size()) {
        setError(error, QStringLiteral("the file claims %1 pages but lists %2").arg(statedPages).arg(loaded.pages.size()));
        return false;
    }

    const QJsonValue versions = root.value(QStringLiteral("versions"));
    if (versions.isObject()) {
        const QJsonObject versionsObject = versions.toObject();
        if (!optionalInt(versionsObject, "analysis", 0, &loaded.analysisVersion, error) ||
            !optionalInt(versionsObject, "content", 0, &loaded.contentVersion, error) ||
            !optionalInt(versionsObject, "slicing", 0, &loaded.slicingVersion, error)) {
            return false;
        }
    }

    const QJsonValue settings = root.value(QStringLiteral("settings"));
    if (settings.isObject() && !parseSettings(settings.toObject(), &loaded.settings, error)) {
        return false;
    }

    const QJsonValue kind = root.value(QStringLiteral("kind"));
    if (kind.isObject()) {
        const QJsonObject kindObject = kind.toObject();
        if (!optionalBool(kindObject, "decided", false, &loaded.decided, error) ||
            !optionalBool(kindObject, "isWebtoon", false, &loaded.webtoon, error) ||
            !optionalBool(kindObject, "complete", false, &loaded.complete, error)) {
            return false;
        }
    }

    const QJsonValue cuts = root.value(QStringLiteral("cuts"));
    if (!cuts.isUndefined() && !cuts.isArray()) {
        setError(error, QStringLiteral("\"cuts\" is not a list"));
        return false;
    }
    if (!parseCuts(cuts.toArray(), loaded.pages.size(), &loaded.cuts, error)) {
        return false;
    }
    if (loaded.webtoon && loaded.complete && loaded.cuts.isEmpty()) {
        setError(error, QStringLiteral("the file says the book is cut but holds no page"));
        return false;
    }

    const QJsonValue rejected = root.value(QStringLiteral("rejected"));
    if (!rejected.isUndefined() && !rejected.isArray()) {
        setError(error, QStringLiteral("\"rejected\" is not a list"));
        return false;
    }
    if (!parseRejections(rejected.toArray(), loaded.pages.size(), &loaded.rejected, error)) {
        return false;
    }

    if (!parseSeamMarks(root.value(QStringLiteral("machineSeams")), "machineSeams", loaded.pages.size(),
                        &loaded.machineSeams, error)) {
        return false;
    }

    const QJsonValue marks = root.value(QStringLiteral("marks"));
    if (marks.isObject() && !parseMarks(marks.toObject(), loaded.pages.size(), &loaded, error)) {
        return false;
    }

    const QJsonValue userMarks = root.value(QStringLiteral("userMarks"));
    if (!userMarks.isUndefined()) {
        if (!userMarks.isObject()) {
            setError(error, QStringLiteral("\"userMarks\" is not an object"));
            return false;
        }
        if (!parseUserMarks(userMarks.toObject(), loaded.pages.size(), &loaded, error)) {
            return false;
        }
    }

    const QJsonValue background = root.value(QStringLiteral("background"));
    if (background.isObject() && !parseBackground(background.toObject(), &loaded, error)) {
        return false;
    }

    if (!parseMeasurement(root.value(QStringLiteral("measurement")), &loaded, error)) {
        return false;
    }

    const QJsonValue savedAt = root.value(QStringLiteral("savedAt"));
    if (savedAt.isString()) {
        loaded.savedAt = QDateTime::fromString(savedAt.toString(), Qt::ISODate);
        if (loaded.savedAt.isValid()) {
            loaded.savedAt = loaded.savedAt.toUTC();
        }
    }

    for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
        if (!knownMembers().contains(it.key())) {
            loaded.extra.insert(it.key(), it.value());
        }
    }

    // The generator is only a note for the reader of the file; a missing one does
    // not make the cut data unusable.
    if (root.value(QStringLiteral("generator")).isObject()) {
        QString version;
        if (optionalString(root.value(QStringLiteral("generator")).toObject(), "version", QString(), &version, error)) {
            loaded.generatorVersion = version;
        }
    }

    if (document != nullptr) {
        *document = loaded;
    }
    return true;
}

bool write(const QString &comicPath, const Document &document, QString *error)
{
    const QString path = pathFor(comicPath);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(error, file.errorString());
        return false;
    }
    const QByteArray json = toJson(document);
    if (file.write(json) != json.size()) {
        setError(error, file.errorString());
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        setError(error, file.errorString());
        return false;
    }
    return true;
}

Status read(const QString &comicPath, Document *document, QString *error)
{
    const QString path = pathFor(comicPath);
    if (!QFileInfo::exists(path)) {
        return Status::Missing;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(error, file.errorString());
        return Status::Unreadable;
    }
    Document loaded;
    if (!fromJson(file.readAll(), &loaded, error)) {
        return Status::Unreadable;
    }
    // The identity is what makes the file safe to use after the comic moved: a
    // file named after this comic but describing another one is not its cut data.
    if (loaded.comic.identity != identityFor(comicPath)) {
        setError(error, QStringLiteral("the file describes another version of this comic"));
        return Status::Stale;
    }
    if (document != nullptr) {
        *document = loaded;
    }
    return Status::Valid;
}

} // namespace Sidecar
} // namespace Webtoon
