#ifndef OCR_MODEL_MANAGER_DIALOG_H
#define OCR_MODEL_MANAGER_DIALOG_H

#include <QDialog>
#include <QString>

#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QProcess;
class QProgressDialog;
class QTemporaryDir;
class QTableWidget;
class QFile;
class QPushButton;
class QTimer;

namespace Ocr {

class ModelStore;
struct ModelInfo;

// Shared model manager, opened from Options and from the capture panel. It
// lists the bundled catalog and the user's downloaded/imported models, and can
// delete bundled files so they can be replaced or fetched again later.
class ModelManagerDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ModelManagerDialog(ModelStore *store, QWidget *parent = nullptr);
    ~ModelManagerDialog() override;

    void refresh();

signals:
    // Deleting or replacing a model while the worker holds it open needs the
    // worker stopped first.
    void workerStopRequested();

private:
    void downloadSelected();
    void importModel();
    // The probe runs on a process of its own: the dialog stays usable while a
    // model is loaded, and the import button says it is busy.
    void startProbe(const QString &path, const QString &role, const QString &language);
    void finishProbe();
    void failProbe(const QString &error);
    void installProbedModel();
    void cleanProbe();
    void deleteSelected();
    void activateSelected();
    void openSelectedFolder();
    void startDownload(const QString &id);
    void finishDownload();
    void failDownload(const QString &error);
    void updateButtons();
    QString selectedId() const;

    ModelStore *store = nullptr;
    QTableWidget *table = nullptr;
    QPushButton *downloadButton = nullptr;
    QPushButton *importButton = nullptr;
    QPushButton *deleteButton = nullptr;
    QPushButton *activateButton = nullptr;
    QNetworkAccessManager *network = nullptr;
    QNetworkReply *reply = nullptr;
    QFile *downloadFile = nullptr;
    QProgressDialog *progress = nullptr;
    QString downloadId;
    QString downloadPath;
    QString downloadUrl;
    QString downloadSha;
    qint64 downloadSize = 0;
    bool downloading = false;
    QProcess *probe = nullptr;
    QTimer *probeTimeout = nullptr;
    std::unique_ptr<QTemporaryDir> probeDirectory;
    QString probePath;
    QString probeRole;
    QString probeLanguage;
    QString probeResultPath;
    bool probing = false;
};

} // namespace Ocr

#endif // OCR_MODEL_MANAGER_DIALOG_H
