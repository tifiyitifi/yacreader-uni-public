#ifndef OCR_MODELS_H
#define OCR_MODELS_H

#include "ocr_paths.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

namespace Ocr {

struct ModelInfo {
    QString id;
    QString role; // det, cls, rec
    QString language;
    QString file;
    QString absolutePath;
    QString url;
    QString license;
    QString sha256;
    QString source; // bundled, downloaded, imported
    qint64 size = 0;
    bool bundled = true;
    bool available = false;
    QString error;
};

// Owns the OCR model catalog and the language -> recognizer mapping. The
// bundled manifest and the user's downloaded/imported models are merged into
// one list; the model manager edits the user side and may delete bundled files.
class ModelStore : public QObject
{
    Q_OBJECT

public:
    explicit ModelStore(QObject *parent = nullptr);

    void reload();
    QList<ModelInfo> models() const { return entries; }
    const ModelInfo *find(const QString &id) const;

    QString ocrDirectory() const;
    QString modelsDirectory() const;
    QString userModelsDirectory() const;
    QString manifestPath() const;
    QString userManifestPath() const;
    QString directoryFor(const QString &id) const;

    bool isUsable() const;
    QString unavailableReason() const;

    // Resolves the det/cls/rec paths for the panel's language value ("auto",
    // "zh", "ja", "en", "zh-Hant"). The recognizer falls back to the bundled
    // Chinese model when a language-specific one is missing.
    EnginePaths enginePaths(const QString &language) const;

    QString activeRecId(const QString &language) const;
    bool setActiveRecForLanguage(const QString &language, const QString &modelId);
    QString defaultRecForLanguage(const QString &language) const;

    bool deleteModel(const QString &id, QString *error);
    bool installUserModel(const QString &sourcePath, const QString &id, const QString &role,
                          const QString &language, const QString &url, qint64 expectedSize,
                          const QString &expectedSha256, QString *error);

signals:
    void modelsChanged();

private:
    struct Defaults {
        QString det;
        QString cls;
        QString rec;
    };

    void loadManifest(const QString &path, bool bundled);
    bool loadUserManifest();
    bool saveUserManifest(QString *error);
    void resolveEntries();
    const ModelInfo *defaultForRole(const QString &role) const;
    const ModelInfo *firstAvailable(const QString &role, const QStringList &languages = { }) const;
    QString settingKey(const QString &language) const;

    QList<ModelInfo> entries;
    QList<ModelInfo> userEntries;
    Defaults defaults;
    QString appOcrDirectory;
    QString userManifest;
    QString userDirectory;
};

} // namespace Ocr

#endif // OCR_MODELS_H
