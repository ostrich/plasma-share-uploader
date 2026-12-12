#pragma once

#include "preuploadprocessor.h"
#include "apppreferences.h"
#include "targetconfigparser.h"
#include "targetdefinition.h"
#include "targetuploader.h"
#include "credentialstore.h"

#include <Purpose/Job>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QStringList>

class TargetPickerDialog;
class QWindow;

class ShareJob final : public Purpose::Job
{
    Q_OBJECT
public:
    explicit ShareJob(const QByteArray &configJson, QObject *parent = nullptr, CredentialStore *credentials = nullptr);
    ~ShareJob() override;

    void start() override;

private:
    void startNextUpload();
    void prepareTarget();
    void selectTarget();
    void uploadPreparedFile();
    bool publishResults(bool partial = false);
    void fileFailed(const QString &message);
    void cleanupTempArtifacts();
    void finishCancelled();
    void finishError(const QString &message);
    bool doKill() override;
    void stageInputFiles();

    AppPreferences m_preferences;
    QString m_firstFailure;
    int m_failures = 0;
    bool m_historyWarning = false;
    QString m_configError;
    ParsedTargetConfig m_targetConfig;
    TargetUploader m_uploader;
    QStringList m_files;
    QStringList m_originalFiles;
    QList<UploadResult> m_uploadResults;
    QStringList m_uploadedUrls;
    QStringList m_secretValues;
    std::shared_ptr<QTemporaryDir> m_staging;
    QPointer<QObject> m_copying;
    QPointer<QNetworkReply> m_reply;
    PreUploadProcessor::Result m_prepared;
    QPointer<QObject> m_preprocessing;
    QPointer<TargetPickerDialog> m_picker;
    QPointer<QWindow> m_pickerParent;
    // Finished is terminal, including errors and picker cancellation.
    enum class Phase { Idle, Staging, SelectingTarget, ResolvingCredentials, Preprocessing, Uploading, Finished };
    Phase m_phase = Phase::Idle;
    qsizetype m_metadataRemaining = 4 * 1024 * 1024;
    int m_nextIndex = 0;
    QNetworkAccessManager m_network;
    CredentialStore *m_credentials;
};
