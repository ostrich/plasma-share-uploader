#pragma once

#include "targetconfigparser.h"

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QString>

struct UploadResponseInfo {
    int statusCode = 0;
    QString reasonPhrase;
    QString responseUrl;
    QJsonObject headers;
    QString responseText;
    bool omitted = false;

    QJsonObject toJson() const;
};

struct UploadResult {
    bool ok = false;
    QString url;
    QString thumbnailUrl;
    QString deletionUrl;
    QString errorMessage;
    UploadResponseInfo responseInfo;
    void redactDiagnostics(const QStringList& secrets);
    void redactTestResult(const QStringList& secrets);

    QJsonObject toJson() const;
};

class TargetUploader
{
public:
    TargetUploader() = default;
    explicit TargetUploader(const QJsonObject &config);
    explicit TargetUploader(const ParsedTargetConfig &config);
    void setConfig(const QJsonObject &config);
    void setConfig(const ParsedTargetConfig &config);

    QString id() const;
    QString displayName() const;

    QNetworkReply *upload(const QString &filePath, QNetworkAccessManager *manager, int timeoutSeconds = 30);
    UploadResult parseReply(QNetworkReply *reply) const;
    UploadResult parseResponse(const UploadResponseInfo &response) const;
    void setSecrets(const QMap<QString, QString> &secrets) { m_secrets = secrets; }
    QString lastError() const { return m_lastError; }

private:
    ParsedTargetConfig m_targetConfig;
    QMap<QString, QString> m_secrets;
    QString m_lastError;
    QString m_configError;
    bool m_requestConfigValid = false;
    bool m_responseConfigValid = false;
};

Q_DECLARE_METATYPE(UploadResult)
