#include "ocr_models.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>
#include <utility>

namespace Ocr {
namespace {

QString settingsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/YACReader.ini");
}

QString hashFile(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error != nullptr) {
            *error = file.errorString();
        }
        return { };
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) {
        if (error != nullptr) {
            *error = file.errorString();
        }
        return { };
    }
    return QString::fromLatin1(hash.result().toHex());
}

} // namespace

ModelStore::ModelStore(QObject *parent)
    : QObject(parent)
{
    appOcrDirectory = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ocr"));
    userManifest = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                           .filePath(QStringLiteral("ocr-models.json"));
    userDirectory = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                            .filePath(QStringLiteral("ocr-models"));
    defaults.det = QString::fromLatin1(DetModelFileName);
    defaults.cls = QString::fromLatin1(ClsModelFileName);
    defaults.rec = QString::fromLatin1(RecModelFileName);
    reload();
}

QString ModelStore::ocrDirectory() const
{
    return appOcrDirectory;
}

QString ModelStore::modelsDirectory() const
{
    return QDir(appOcrDirectory).filePath(QStringLiteral("models"));
}

QString ModelStore::userModelsDirectory() const
{
    return userDirectory;
}

QString ModelStore::manifestPath() const
{
    return QDir(appOcrDirectory).filePath(QStringLiteral("manifest.json"));
}

QString ModelStore::userManifestPath() const
{
    return userManifest;
}

void ModelStore::reload()
{
    entries.clear();
    userEntries.clear();

    loadManifest(manifestPath(), true);
    loadUserManifest();
    resolveEntries();
}

void ModelStore::loadManifest(const QString &path, bool bundled)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }

    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) {
        return;
    }

    const QJsonObject root = document.object();
    const QJsonObject defaultsObject = root.value(QStringLiteral("defaults")).toObject();
    if (!defaultsObject.isEmpty()) {
        defaults.det = defaultsObject.value(QStringLiteral("det")).toString(defaults.det);
        defaults.cls = defaultsObject.value(QStringLiteral("cls")).toString(defaults.cls);
        defaults.rec = defaultsObject.value(QStringLiteral("rec")).toString(defaults.rec);
    }

    for (const QJsonValue &value : root.value(QStringLiteral("models")).toArray()) {
        const QJsonObject object = value.toObject();
        ModelInfo info;
        info.id = object.value(QStringLiteral("id")).toString();
        info.role = object.value(QStringLiteral("role")).toString();
        info.language = object.value(QStringLiteral("language")).toString();
        info.file = object.value(QStringLiteral("file")).toString();
        info.url = object.value(QStringLiteral("url")).toString();
        info.license = object.value(QStringLiteral("license")).toString();
        info.sha256 = object.value(QStringLiteral("sha256")).toString();
        info.size = static_cast<qint64>(object.value(QStringLiteral("size")).toDouble());
        info.bundled = object.value(QStringLiteral("bundled")).toBool(bundled);
        info.source = info.bundled ? QStringLiteral("bundled")
                                   : (info.url.isEmpty() ? QStringLiteral("imported") : QStringLiteral("catalog"));
        if (info.id.isEmpty() || info.role.isEmpty() || info.file.isEmpty()) {
            continue;
        }
        entries.append(info);
    }
}

bool ModelStore::loadUserManifest()
{
    QFile file(userManifest);
    if (!file.open(QIODevice::ReadOnly)) {
        return true;
    }

    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) {
        return false;
    }

    const QJsonArray models = document.object().value(QStringLiteral("models")).toArray();
    for (const QJsonValue &value : models) {
        const QJsonObject object = value.toObject();
        ModelInfo info;
        info.id = object.value(QStringLiteral("id")).toString();
        info.role = object.value(QStringLiteral("role")).toString();
        info.language = object.value(QStringLiteral("language")).toString();
        info.file = object.value(QStringLiteral("file")).toString();
        info.url = object.value(QStringLiteral("url")).toString();
        info.license = object.value(QStringLiteral("license")).toString();
        info.sha256 = object.value(QStringLiteral("sha256")).toString();
        info.size = static_cast<qint64>(object.value(QStringLiteral("size")).toDouble());
        info.bundled = false;
        info.source = object.value(QStringLiteral("source")).toString(info.url.isEmpty() ? QStringLiteral("imported") : QStringLiteral("downloaded"));
        if (!info.id.isEmpty() && !info.role.isEmpty() && !info.file.isEmpty()) {
            userEntries.append(info);
        }
    }
    return true;
}

void ModelStore::resolveEntries()
{
    QHash<QString, ModelInfo> byId;
    const auto resolve = [this](ModelInfo info) {
        const QString base = info.bundled ? appOcrDirectory : userDirectory;
        info.absolutePath = QDir::isAbsolutePath(info.file)
                ? info.file
                : QDir(base).filePath(info.file);
        const QFileInfo fileInfo(info.absolutePath);
        info.available = fileInfo.exists() && fileInfo.isFile();
        info.error.clear();
        if (!info.available) {
            info.error = tr("The model file is missing");
        } else if (info.size > 0 && fileInfo.size() != info.size) {
            info.available = false;
            info.error = tr("The model file has the wrong size");
        }
        return info;
    };

    for (const ModelInfo &info : std::as_const(entries)) {
        const ModelInfo resolved = resolve(info);
        byId.insert(resolved.id, resolved);
    }
    for (const ModelInfo &info : std::as_const(userEntries)) {
        const ModelInfo resolved = resolve(info);
        byId.insert(resolved.id, resolved);
    }

    entries = byId.values();
    std::sort(entries.begin(), entries.end(), [](const ModelInfo &left, const ModelInfo &right) {
        if (left.role != right.role) {
            return left.role < right.role;
        }
        if (left.language != right.language) {
            return left.language < right.language;
        }
        return left.id < right.id;
    });
}

const ModelInfo *ModelStore::find(const QString &id) const
{
    for (const ModelInfo &info : entries) {
        if (info.id == id) {
            return &info;
        }
    }
    return nullptr;
}

QString ModelStore::directoryFor(const QString &id) const
{
    if (const ModelInfo *info = find(id)) {
        return QFileInfo(info->absolutePath).absolutePath();
    }
    if (QDir(userDirectory).exists()) {
        return userDirectory;
    }
    return modelsDirectory();
}

const ModelInfo *ModelStore::defaultForRole(const QString &role) const
{
    QString wanted;
    if (role == QStringLiteral("det")) {
        wanted = defaults.det;
    } else if (role == QStringLiteral("cls")) {
        wanted = defaults.cls;
    } else if (role == QStringLiteral("rec")) {
        wanted = defaults.rec;
    }

    for (const ModelInfo &info : entries) {
        if (info.role != role || !info.available) {
            continue;
        }
        if (info.id == wanted || info.file == wanted || QFileInfo(info.file).fileName() == wanted) {
            return &info;
        }
    }
    return nullptr;
}

const ModelInfo *ModelStore::firstAvailable(const QString &role, const QStringList &languages) const
{
    for (const ModelInfo &info : entries) {
        if (info.role != role || !info.available) {
            continue;
        }
        if (!languages.isEmpty() && !languages.contains(info.language)) {
            continue;
        }
        return &info;
    }
    return nullptr;
}

QString ModelStore::defaultRecForLanguage(const QString &language) const
{
    if (language == QStringLiteral("zh-Hant")) {
        if (const ModelInfo *info = firstAvailable(QStringLiteral("rec"), { QStringLiteral("zh-Hant") })) {
            return info->id;
        }
    } else if (language == QStringLiteral("ja")) {
        if (const ModelInfo *info = firstAvailable(QStringLiteral("rec"), { QStringLiteral("ja"), QStringLiteral("japan") })) {
            return info->id;
        }
    } else if (language == QStringLiteral("en")) {
        if (const ModelInfo *info = firstAvailable(QStringLiteral("rec"), { QStringLiteral("en") })) {
            return info->id;
        }
    }

    if (const ModelInfo *info = defaultForRole(QStringLiteral("rec"))) {
        return info->id;
    }
    if (const ModelInfo *info = firstAvailable(QStringLiteral("rec"), { QStringLiteral("ch") })) {
        return info->id;
    }
    if (const ModelInfo *info = firstAvailable(QStringLiteral("rec"))) {
        return info->id;
    }
    return { };
}

QString ModelStore::activeRecId(const QString &language) const
{
    QSettings settings(settingsFile(), QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("ocr/models"));
    const QString selected = settings.value(settingKey(language)).toString();
    if (!selected.isEmpty()) {
        if (const ModelInfo *info = find(selected); info != nullptr && info->role == QStringLiteral("rec") && info->available) {
            return selected;
        }
    }
    return defaultRecForLanguage(language);
}

QString ModelStore::settingKey(const QString &language) const
{
    return QStringLiteral("rec/") + language;
}

bool ModelStore::setActiveRecForLanguage(const QString &language, const QString &modelId)
{
    const ModelInfo *info = find(modelId);
    if (info == nullptr || info->role != QStringLiteral("rec") || !info->available) {
        return false;
    }

    QSettings settings(settingsFile(), QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("ocr/models"));
    settings.setValue(settingKey(language), modelId);
    settings.sync();
    emit modelsChanged();
    return true;
}

EnginePaths ModelStore::enginePaths(const QString &language) const
{
    EnginePaths paths = defaultEnginePaths(QCoreApplication::applicationDirPath());
    if (!QFileInfo::exists(paths.dll)) {
        paths.dll.clear();
    }

    const ModelInfo *det = defaultForRole(QStringLiteral("det"));
    if (det == nullptr) {
        det = firstAvailable(QStringLiteral("det"));
    }
    paths.det = det != nullptr ? det->absolutePath : QString();

    const ModelInfo *cls = defaultForRole(QStringLiteral("cls"));
    if (cls == nullptr) {
        cls = firstAvailable(QStringLiteral("cls"));
    }
    paths.cls = cls != nullptr ? cls->absolutePath : QString();

    const QString recId = activeRecId(language);
    const ModelInfo *rec = find(recId);
    if (rec == nullptr || !rec->available) {
        rec = firstAvailable(QStringLiteral("rec"));
    }
    paths.rec = rec != nullptr ? rec->absolutePath : QString();

    return paths;
}

bool ModelStore::isUsable() const
{
    return enginePaths(QStringLiteral("auto")).isValid();
}

QString ModelStore::unavailableReason() const
{
    const EnginePaths paths = enginePaths(QStringLiteral("auto"));
    if (paths.dll.isEmpty()) {
        return tr("RapidOCR.dll is missing. Download a model or restore the OCR runtime.");
    }

    QStringList missing;
    if (paths.det.isEmpty()) {
        missing.append(tr("detection model"));
    }
    if (paths.rec.isEmpty()) {
        missing.append(tr("recognition model"));
    }
    if (missing.isEmpty()) {
        return { };
    }
    return tr("No OCR model is available: %1").arg(missing.join(QStringLiteral(", ")));
}

bool ModelStore::deleteModel(const QString &id, QString *error)
{
    const ModelInfo *info = find(id);
    if (info == nullptr) {
        if (error != nullptr) {
            *error = tr("The model is not in the catalog");
        }
        return false;
    }

    if (QFileInfo::exists(info->absolutePath)) {
        if (!QFile::remove(info->absolutePath)) {
            if (error != nullptr) {
                *error = tr("Could not delete %1. Close the OCR worker or check the folder permissions.").arg(info->absolutePath);
            }
            return false;
        }
    }

    if (!info->bundled) {
        userEntries.erase(std::remove_if(userEntries.begin(), userEntries.end(),
                                         [&id](const ModelInfo &entry) { return entry.id == id; }),
                          userEntries.end());
        if (!saveUserManifest(error)) {
            return false;
        }
    }

    // A deleted model must not stay selected for any language.
    QSettings settings(settingsFile(), QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("ocr/models"));
    for (const QString &key : settings.allKeys()) {
        if (settings.value(key).toString() == id) {
            settings.remove(key);
        }
    }
    settings.sync();

    reload();
    emit modelsChanged();
    return true;
}

bool ModelStore::saveUserManifest(QString *error)
{
    if (!QDir().mkpath(userDirectory)) {
        if (error != nullptr) {
            *error = tr("Could not create %1").arg(userDirectory);
        }
        return false;
    }

    QJsonArray array;
    for (const ModelInfo &info : userEntries) {
        QJsonObject object;
        object.insert(QStringLiteral("id"), info.id);
        object.insert(QStringLiteral("role"), info.role);
        object.insert(QStringLiteral("language"), info.language);
        object.insert(QStringLiteral("file"), info.file);
        object.insert(QStringLiteral("url"), info.url);
        object.insert(QStringLiteral("license"), info.license);
        object.insert(QStringLiteral("sha256"), info.sha256);
        object.insert(QStringLiteral("size"), static_cast<double>(info.size));
        object.insert(QStringLiteral("source"), info.source);
        array.append(object);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("models"), array);

    // The manifest names the models and is the only way back to them: write it
    // through QSaveFile, so a full disk or a crash cannot leave it truncated while
    // installUserModel() already removed the model it replaced.
    QSaveFile file(userManifest);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error != nullptr) {
            *error = file.errorString();
        }
        return false;
    }
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(payload) != payload.size() || !file.commit()) {
        if (error != nullptr) {
            *error = file.errorString();
        }
        return false;
    }
    return true;
}

bool ModelStore::installUserModel(const QString &sourcePath, const QString &id, const QString &role,
                                  const QString &language, const QString &url, qint64 expectedSize,
                                  const QString &expectedSha256, QString *error)
{
    const QFileInfo source(sourcePath);
    if (!source.isFile()) {
        if (error != nullptr) {
            *error = tr("The selected model file does not exist");
        }
        return false;
    }
    if (role != QStringLiteral("det") && role != QStringLiteral("cls") && role != QStringLiteral("rec")) {
        if (error != nullptr) {
            *error = tr("Unknown model role");
        }
        return false;
    }
    if (expectedSize > 0 && source.size() != expectedSize) {
        if (error != nullptr) {
            *error = tr("The model file has the wrong size");
        }
        return false;
    }
    if (!expectedSha256.isEmpty()) {
        QString hashError;
        const QString actual = hashFile(source.absoluteFilePath(), &hashError);
        if (actual.isEmpty()) {
            if (error != nullptr) {
                *error = hashError;
            }
            return false;
        }
        if (actual.compare(expectedSha256, Qt::CaseInsensitive) != 0) {
            if (error != nullptr) {
                *error = tr("The model file checksum does not match");
            }
            return false;
        }
    }

    if (!QDir().mkpath(userDirectory)) {
        if (error != nullptr) {
            *error = tr("Could not create %1").arg(userDirectory);
        }
        return false;
    }

    QString targetName = source.fileName();
    if (targetName.isEmpty()) {
        targetName = id + QStringLiteral(".onnx");
    }
    QString targetPath = QDir(userDirectory).filePath(targetName);
    int suffix = 2;
    while (QFileInfo::exists(targetPath)) {
        const QFileInfo existing(targetName);
        targetName = QStringLiteral("%1_%2.%3").arg(existing.completeBaseName()).arg(suffix++).arg(existing.suffix());
        targetPath = QDir(userDirectory).filePath(targetName);
    }

    if (!QFile::copy(source.absoluteFilePath(), targetPath)) {
        if (error != nullptr) {
            *error = tr("Could not copy the model into %1").arg(userDirectory);
        }
        return false;
    }

    ModelInfo info;
    info.id = id.isEmpty() ? QStringLiteral("user_%1_%2_%3").arg(role, language, QFileInfo(targetName).completeBaseName()) : id;
    info.role = role;
    info.language = language;
    info.file = targetName;
    info.absolutePath = targetPath;
    info.url = url;
    info.sha256 = expectedSha256;
    info.size = QFileInfo(targetPath).size();
    info.bundled = false;
    info.source = url.isEmpty() ? QStringLiteral("imported") : QStringLiteral("downloaded");

    // Replace a user entry with the same id instead of adding a duplicate.
    int replacedIndex = -1;
    ModelInfo replaced;
    for (int index = 0; index < userEntries.size(); ++index) {
        if (userEntries.at(index).id == info.id) {
            replacedIndex = index;
            replaced = userEntries.at(index);
            break;
        }
    }
    userEntries.erase(std::remove_if(userEntries.begin(), userEntries.end(),
                                     [&info](const ModelInfo &entry) { return entry.id == info.id; }),
                      userEntries.end());
    userEntries.append(info);

    if (!saveUserManifest(error)) {
        QFile::remove(targetPath);
        userEntries.removeLast();
        // A failed save must leave the in-memory catalog as the manifest still
        // names it: the next successful save for any model would otherwise drop
        // the entry that was never replaced on disk.
        if (replacedIndex >= 0)
            userEntries.insert(qMin(replacedIndex, static_cast<int>(userEntries.size())), replaced);
        return false;
    }
    if (replacedIndex >= 0 && replaced.absolutePath != targetPath) {
        QFile::remove(replaced.absolutePath);
    }

    reload();
    emit modelsChanged();
    return true;
}

} // namespace Ocr
