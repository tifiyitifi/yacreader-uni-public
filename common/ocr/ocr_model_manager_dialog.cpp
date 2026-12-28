#include "ocr_model_manager_dialog.h"

#include "ocr_models.h"

#include <QAbstractItemView>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QStandardPaths>
#include <QStringList>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace Ocr {
namespace {

QString roleLabel(const QString &role)
{
    if (role == QStringLiteral("det")) {
        return ModelManagerDialog::tr("Text detection");
    }
    if (role == QStringLiteral("cls")) {
        return ModelManagerDialog::tr("Orientation");
    }
    if (role == QStringLiteral("rec")) {
        return ModelManagerDialog::tr("Text recognition");
    }
    return role;
}

QString languageLabel(const QString &language)
{
    if (language == QStringLiteral("ch")) {
        return ModelManagerDialog::tr("Chinese");
    }
    if (language == QStringLiteral("ja")) {
        return ModelManagerDialog::tr("Japanese");
    }
    if (language == QStringLiteral("en")) {
        return ModelManagerDialog::tr("English");
    }
    if (language == QStringLiteral("zh-Hant")) {
        return ModelManagerDialog::tr("Traditional Chinese");
    }
    if (language == QStringLiteral("multi")) {
        return ModelManagerDialog::tr("Multilingual");
    }
    return language;
}

QString formatSize(qint64 bytes)
{
    if (bytes <= 0) {
        return QStringLiteral("-");
    }
    if (bytes >= 1024 * 1024) {
        return QStringLiteral("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 1));
    }
    return QStringLiteral("%1 KB").arg(bytes / 1024);
}

QString sourceLabel(const QString &source)
{
    if (source == QStringLiteral("bundled")) {
        return ModelManagerDialog::tr("Bundled");
    }
    if (source == QStringLiteral("catalog")) {
        return ModelManagerDialog::tr("Downloadable");
    }
    if (source == QStringLiteral("imported")) {
        return ModelManagerDialog::tr("Imported");
    }
    return ModelManagerDialog::tr("Downloaded");
}

// What the worker needs to be asked, prepared before the process starts. A
// source build without the worker has nothing to ask: the import goes through
// and the first use reports the missing worker.
struct ProbeLaunch {
    QString program;
    QStringList arguments;
    QString resultPath;
    bool withoutWorker = false;
};

bool prepareProbe(ModelStore *store, const QString &path, const QString &role, QTemporaryDir *directory,
                  ProbeLaunch *launch, QString *error)
{
    const QString worker = QDir(QCoreApplication::applicationDirPath())
                                   .filePath(
#ifdef Q_OS_WIN
                                           QStringLiteral("yacreader-ocr.exe")
#else
                                           QStringLiteral("yacreader-ocr")
#endif
                                   );
    if (!QFileInfo::exists(worker)) {
        launch->withoutWorker = true;
        return true;
    }

    const EnginePaths defaults = store->enginePaths(QStringLiteral("auto"));
    QString det = defaults.det;
    QString cls = defaults.cls;
    QString rec = defaults.rec;
    if (role == QStringLiteral("det")) {
        det = path;
    } else if (role == QStringLiteral("cls")) {
        cls = path;
    } else {
        rec = path;
    }
    if (det.isEmpty() || rec.isEmpty()) {
        if (error != nullptr) {
            *error = ModelManagerDialog::tr("Install the detection and recognition models before importing this file");
        }
        return false;
    }

    if (directory == nullptr || !directory->isValid()) {
        if (error != nullptr) {
            *error = ModelManagerDialog::tr("Could not create a temporary folder");
        }
        return false;
    }
    const QString imagePath = directory->filePath(QStringLiteral("probe.png"));
    const QString resultPath = directory->filePath(QStringLiteral("probe.json"));
    QImage image(64, 64, QImage::Format_RGB32);
    image.fill(Qt::white);
    if (!image.save(imagePath, "PNG")) {
        if (error != nullptr) {
            *error = ModelManagerDialog::tr("Could not create the probe image");
        }
        return false;
    }

    QStringList arguments;
    arguments << QStringLiteral("--image") << imagePath
              << QStringLiteral("--json") << resultPath
              << QStringLiteral("--det") << det
              << QStringLiteral("--rec") << rec;
    if (!cls.isEmpty()) {
        arguments << QStringLiteral("--cls") << cls;
    } else {
        arguments << QStringLiteral("--no-cls");
    }

    launch->program = worker;
    launch->arguments = arguments;
    launch->resultPath = resultPath;
    return true;
}

bool askImportMetadata(const QString &fileName, QString *role, QString *language, QWidget *parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(ModelManagerDialog::tr("Import OCR model"));
    auto layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(ModelManagerDialog::tr("Model file: %1").arg(QFileInfo(fileName).fileName()), &dialog));

    auto form = new QFormLayout();
    auto *roleCombo = new QComboBox(&dialog);
    roleCombo->addItem(ModelManagerDialog::tr("Text recognition"), QStringLiteral("rec"));
    roleCombo->addItem(ModelManagerDialog::tr("Text detection"), QStringLiteral("det"));
    roleCombo->addItem(ModelManagerDialog::tr("Orientation"), QStringLiteral("cls"));
    form->addRow(ModelManagerDialog::tr("Role"), roleCombo);

    auto *languageCombo = new QComboBox(&dialog);
    languageCombo->addItem(ModelManagerDialog::tr("Chinese"), QStringLiteral("ch"));
    languageCombo->addItem(ModelManagerDialog::tr("Japanese"), QStringLiteral("ja"));
    languageCombo->addItem(ModelManagerDialog::tr("English"), QStringLiteral("en"));
    languageCombo->addItem(ModelManagerDialog::tr("Traditional Chinese"), QStringLiteral("zh-Hant"));
    languageCombo->addItem(ModelManagerDialog::tr("Multilingual"), QStringLiteral("multi"));
    const QString lower = QFileInfo(fileName).fileName().toLower();
    if (lower.contains(QStringLiteral("japan"))) {
        languageCombo->setCurrentIndex(1);
    } else if (lower.contains(QStringLiteral("en_"))) {
        languageCombo->setCurrentIndex(2);
    } else if (lower.contains(QStringLiteral("chinese_cht"))) {
        languageCombo->setCurrentIndex(3);
    }
    form->addRow(ModelManagerDialog::tr("Language"), languageCombo);
    layout->addLayout(form);

    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    *role = roleCombo->currentData().toString();
    *language = languageCombo->currentData().toString();
    return true;
}

} // namespace

ModelManagerDialog::ModelManagerDialog(ModelStore *modelStore, QWidget *parent)
    : QDialog(parent), store(modelStore), network(new QNetworkAccessManager(this))
{
    setWindowTitle(tr("OCR models"));
    resize(760, 460);

    auto *layout = new QVBoxLayout(this);
    auto *intro = new QLabel(tr("The bundled models are listed even after they are deleted: use Download to restore a model, or Import to add your own ONNX file."), this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    table = new QTableWidget(this);
    table->setColumnCount(6);
    table->setHorizontalHeaderLabels({ tr("Model"), tr("Role"), tr("Language"), tr("Source"), tr("Size"), tr("Status") });
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    layout->addWidget(table, 1);

    auto *buttons = new QHBoxLayout();
    auto *downloadButton = new QPushButton(tr("Download"), this);
    downloadButton->setObjectName(QStringLiteral("ocrDownloadModel"));
    connect(downloadButton, &QPushButton::clicked, this, &ModelManagerDialog::downloadSelected);
    buttons->addWidget(downloadButton);

    auto *importButton = new QPushButton(tr("Import..."), this);
    importButton->setObjectName(QStringLiteral("ocrImportModel"));
    connect(importButton, &QPushButton::clicked, this, &ModelManagerDialog::importModel);
    buttons->addWidget(importButton);

    auto *deleteButton = new QPushButton(tr("Delete"), this);
    deleteButton->setObjectName(QStringLiteral("ocrDeleteModel"));
    connect(deleteButton, &QPushButton::clicked, this, &ModelManagerDialog::deleteSelected);
    buttons->addWidget(deleteButton);

    auto *activateButton = new QPushButton(tr("Use as default"), this);
    connect(activateButton, &QPushButton::clicked, this, &ModelManagerDialog::activateSelected);
    buttons->addWidget(activateButton);

    auto *folderButton = new QPushButton(tr("Open folder"), this);
    connect(folderButton, &QPushButton::clicked, this, &ModelManagerDialog::openSelectedFolder);
    buttons->addWidget(folderButton);

    buttons->addStretch();
    auto *closeButton = new QPushButton(tr("Close"), this);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    buttons->addWidget(closeButton);
    layout->addLayout(buttons);

    this->downloadButton = downloadButton;
    this->importButton = importButton;
    this->deleteButton = deleteButton;
    this->activateButton = activateButton;

    connect(table, &QTableWidget::itemSelectionChanged, this, &ModelManagerDialog::updateButtons);
    connect(store, &ModelStore::modelsChanged, this, &ModelManagerDialog::refresh);

    refresh();
}

ModelManagerDialog::~ModelManagerDialog()
{
    if (probe != nullptr && probe->state() != QProcess::NotRunning) {
        probe->kill();
        probe->waitForFinished(1000);
    }
}

void ModelManagerDialog::refresh()
{
    const QString previous = selectedId();
    table->clearSelection();
    table->setCurrentCell(-1, -1);
    table->setRowCount(0);

    for (const ModelInfo &info : store->models()) {
        const int row = table->rowCount();
        table->insertRow(row);

        auto *name = new QTableWidgetItem(QFileInfo(info.file).fileName());
        name->setData(Qt::UserRole, info.id);
        name->setToolTip(info.absolutePath);
        table->setItem(row, 0, name);
        table->setItem(row, 1, new QTableWidgetItem(roleLabel(info.role)));
        table->setItem(row, 2, new QTableWidgetItem(languageLabel(info.language)));
        table->setItem(row, 3, new QTableWidgetItem(sourceLabel(info.source)));
        table->setItem(row, 4, new QTableWidgetItem(formatSize(info.size)));

        auto *status = new QTableWidgetItem(info.available ? tr("Ready") : info.error);
        if (!info.available) {
            status->setForeground(QColor(0xC0, 0x39, 0x2B));
        }
        table->setItem(row, 5, status);

        if (info.id == previous) {
            table->selectRow(row);
        }
    }

    updateButtons();
}

QString ModelManagerDialog::selectedId() const
{
    const int row = table->currentRow();
    if (row < 0 || table->item(row, 0) == nullptr) {
        return { };
    }
    return table->item(row, 0)->data(Qt::UserRole).toString();
}

void ModelManagerDialog::updateButtons()
{
    const QString id = selectedId();
    const ModelInfo *info = id.isEmpty() ? nullptr : store->find(id);

    downloadButton->setEnabled(info != nullptr && !info->url.isEmpty() && !downloading);
    if (importButton != nullptr) {
        importButton->setEnabled(!downloading && !probing);
    }
    deleteButton->setEnabled(info != nullptr && QFileInfo::exists(info->absolutePath));
    activateButton->setEnabled(info != nullptr && info->role == QStringLiteral("rec") && info->available);
}

void ModelManagerDialog::downloadSelected()
{
    const ModelInfo *info = store->find(selectedId());
    if (info == nullptr || info->url.isEmpty()) {
        return;
    }
    startDownload(info->id);
}

void ModelManagerDialog::startDownload(const QString &id)
{
    const ModelInfo *info = store->find(id);
    if (info == nullptr || info->url.isEmpty() || downloading) {
        return;
    }

    const QString directory = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    // The catalog name alone is not unique: two readers, or two downloads of the
    // same file, would write the same temp path and truncate each other before
    // either is installed. A temporary file reserves a name of its own and keeps it
    // after closing, because the installer reads the path afterwards.
    auto *temporary = new QTemporaryFile(
            QDir(directory).filePath(QStringLiteral("yacreader-ocr-%1-XXXXXX").arg(QFileInfo(info->file).fileName())), this);
    temporary->setAutoRemove(false);
    if (!temporary->open()) {
        const QString error = temporary->errorString();
        delete temporary;
        failDownload(error);
        return;
    }
    downloadPath = temporary->fileName();
    downloadFile = temporary;

    downloadId = id;
    downloadUrl = info->url;
    downloadSha = info->sha256;
    downloadSize = info->size;
    downloading = true;

    progress = new QProgressDialog(tr("Downloading %1...").arg(QFileInfo(info->file).fileName()), tr("Cancel"), 0, 100, this);
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(0);
    connect(progress, &QProgressDialog::canceled, this, [this] {
        if (reply != nullptr) {
            reply->abort();
        }
    });

    QNetworkRequest request { QUrl(downloadUrl) };
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    reply = network->get(request);
    connect(reply, &QNetworkReply::readyRead, this, [this] {
        if (downloadFile == nullptr)
            return;
        if (downloadFile->write(reply->readAll()) < 0) {
            // A full disk must not turn a truncated model into a checksum error
            // long after the download looked complete. The reason is taken
            // before aborting: abort() emits finished() synchronously, and that
            // handler deletes the temporary file and clears `reply`. Disconnect
            // it so the failure is reported once and the file can still be read.
            const QString error = downloadFile->errorString();
            QNetworkReply *failed = reply;
            reply = nullptr;
            disconnect(failed, nullptr, this, nullptr);
            failed->abort();
            failed->deleteLater();
            QFile::remove(downloadPath);
            failDownload(error);
        }
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (progress == nullptr) {
            return;
        }
        if (total > 0) {
            progress->setRange(0, 100);
            progress->setValue(qBound(0, static_cast<int>(received * 100 / total), 100));
        } else if (downloadSize > 0) {
            progress->setValue(qBound(0, static_cast<int>(received * 100 / downloadSize), 100));
        }
    });
    connect(reply, &QNetworkReply::finished, this, &ModelManagerDialog::finishDownload);
    updateButtons();
}

void ModelManagerDialog::finishDownload()
{
    if (reply == nullptr) {
        return;
    }

    const QString replyError = reply->errorString();
    const bool cancelled = reply->error() == QNetworkReply::OperationCanceledError;
    bool ok = reply->error() == QNetworkReply::NoError && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() < 400 && downloadFile != nullptr;
    QString failure = replyError;
    if (downloadFile != nullptr) {
        downloadFile->write(reply->readAll());
        downloadFile->close();
        if (downloadFile->error() != QFileDevice::NoError) {
            failure = downloadFile->errorString();
            ok = false;
        }
        delete downloadFile;
        downloadFile = nullptr;
    }
    reply->deleteLater();
    reply = nullptr;
    if (progress != nullptr) {
        progress->close();
        progress->deleteLater();
        progress = nullptr;
    }
    downloading = false;

    if (!ok) {
        QFile::remove(downloadPath);
        failDownload(cancelled ? tr("Download cancelled") : failure);
        return;
    }

    const ModelInfo *info = store->find(downloadId);
    if (info == nullptr) {
        QFile::remove(downloadPath);
        failDownload(tr("The model disappeared from the catalog"));
        return;
    }

    QString error;
    if (!store->installUserModel(downloadPath, downloadId, info->role, info->language,
                                 downloadUrl, downloadSize, downloadSha, &error)) {
        QFile::remove(downloadPath);
        failDownload(error);
        return;
    }
    QFile::remove(downloadPath);
    refresh();
}

void ModelManagerDialog::failDownload(const QString &error)
{
    downloading = false;
    if (downloadFile != nullptr) {
        downloadFile->close();
        delete downloadFile;
        downloadFile = nullptr;
    }
    if (reply != nullptr) {
        reply->deleteLater();
        reply = nullptr;
    }
    if (progress != nullptr) {
        progress->close();
        progress->deleteLater();
        progress = nullptr;
    }
    QMessageBox::warning(this, tr("OCR model download"), error);
    updateButtons();
}

void ModelManagerDialog::importModel()
{
    if (probing) {
        return;
    }

    const QString path = QFileDialog::getOpenFileName(
            this, tr("Import OCR model"), QString(), tr("ONNX models (*.onnx)"));
    if (path.isEmpty()) {
        return;
    }

    QString role;
    QString language;
    if (!askImportMetadata(path, &role, &language, this)) {
        return;
    }

    auto directory = std::make_unique<QTemporaryDir>();
    ProbeLaunch launch;
    QString error;
    if (!prepareProbe(store, path, role, directory.get(), &launch, &error)) {
        QMessageBox::warning(this, tr("Import OCR model"), error);
        return;
    }
    if (launch.withoutWorker) {
        emit workerStopRequested();
        if (!store->installUserModel(path, QString(), role, language, QString(), 0, QString(), &error)) {
            QMessageBox::warning(this, tr("Import OCR model"), error);
            return;
        }
        refresh();
        return;
    }

    probeDirectory = std::move(directory);
    probePath = path;
    probeRole = role;
    probeLanguage = language;
    probeResultPath = launch.resultPath;
    probe = new QProcess(this);
    probe->setProgram(launch.program);
    probe->setArguments(launch.arguments);
    probe->setProcessChannelMode(QProcess::MergedChannels);
#ifdef Q_OS_WIN
    probe->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *arguments) {
        arguments->flags |= CREATE_NO_WINDOW;
    });
#endif
    connect(probe, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int, QProcess::ExitStatus) { finishProbe(); });
    connect(probe, &QProcess::errorOccurred, this, [this](QProcess::ProcessError processError) {
        if (processError == QProcess::FailedToStart) {
            failProbe(probe != nullptr ? probe->errorString() : QString());
        }
    });

    // A worker that never answers must not keep the import open for the session.
    probeTimeout = new QTimer(this);
    probeTimeout->setSingleShot(true);
    connect(probeTimeout, &QTimer::timeout, this, [this] { failProbe(tr("The model could not be loaded")); });
    probeTimeout->start(60000);

    probing = true;
    updateButtons();
    probe->start();
}

void ModelManagerDialog::finishProbe()
{
    if (!probing || probe == nullptr) {
        return;
    }

    const bool ok = probe->exitStatus() == QProcess::NormalExit && probe->exitCode() == 0 &&
            QFileInfo::exists(probeResultPath);
    const QString output = QString::fromUtf8(probe->readAll()).trimmed();
    cleanProbe();
    if (!ok) {
        QMessageBox::warning(this, tr("Import OCR model"),
                             output.isEmpty() ? tr("The model could not be loaded") : output);
        return;
    }
    installProbedModel();
}

void ModelManagerDialog::failProbe(const QString &error)
{
    if (!probing) {
        return;
    }

    if (probe != nullptr && probe->state() != QProcess::NotRunning) {
        probe->kill();
        probe->waitForFinished(1000);
    }
    cleanProbe();
    QMessageBox::warning(this, tr("Import OCR model"),
                         error.isEmpty() ? tr("The model could not be loaded") : error);
}

void ModelManagerDialog::installProbedModel()
{
    const QString path = probePath;
    const QString role = probeRole;
    const QString language = probeLanguage;
    probePath.clear();
    probeRole.clear();
    probeLanguage.clear();

    QString error;
    emit workerStopRequested();
    if (!store->installUserModel(path, QString(), role, language, QString(), 0, QString(), &error)) {
        QMessageBox::warning(this, tr("Import OCR model"), error);
        return;
    }
    refresh();
}

void ModelManagerDialog::cleanProbe()
{
    probing = false;
    if (probeTimeout != nullptr) {
        probeTimeout->stop();
        probeTimeout->deleteLater();
        probeTimeout = nullptr;
    }
    if (probe != nullptr) {
        probe->deleteLater();
        probe = nullptr;
    }
    probeDirectory.reset();
    probeResultPath.clear();
    updateButtons();
}

void ModelManagerDialog::deleteSelected()
{
    const ModelInfo *info = store->find(selectedId());
    if (info == nullptr) {
        return;
    }

    const auto answer = QMessageBox::question(
            this,
            tr("Delete OCR model"),
            tr("Delete %1?\nYou can download it again later from this window.").arg(QFileInfo(info->file).fileName()),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);
    if (answer != QMessageBox::Yes) {
        return;
    }

    emit workerStopRequested();
    QString error;
    if (!store->deleteModel(info->id, &error)) {
        QMessageBox::warning(this, tr("Delete OCR model"), error);
        return;
    }
    refresh();
}

void ModelManagerDialog::activateSelected()
{
    const ModelInfo *info = store->find(selectedId());
    if (info == nullptr || info->role != QStringLiteral("rec") || !info->available) {
        return;
    }

    const QString language = info->language == QStringLiteral("ch") ? QStringLiteral("zh")
                                                                    : (info->language == QStringLiteral("multi") ? QStringLiteral("auto") : info->language);
    const bool isChinese = info->language == QStringLiteral("ch");
    const QString id = info->id;
    store->setActiveRecForLanguage(language, id);
    if (isChinese) {
        store->setActiveRecForLanguage(QStringLiteral("auto"), id);
    }
    refresh();
}

void ModelManagerDialog::openSelectedFolder()
{
    const QString id = selectedId();
    const QString directory = store->directoryFor(id);
    if (!directory.isEmpty()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
    }
}

} // namespace Ocr
