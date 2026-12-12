#include "targetuploader.h"

#include "targetconfigparser.h"
#include "credentialstore.h"
#include "targetuploader_utils.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrlQuery>

namespace {
constexpr int kUploadTimeoutMs = 30000;
constexpr qint64 kResponseLimit = 1024 * 1024;
QNetworkReply *boundedReply(QNetworkReply *reply)
{
    if (!reply) return nullptr;
    reply->setReadBufferSize(kResponseLimit + 1);
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply]() {
        if (reply->bytesAvailable() > kResponseLimit) {
            reply->setProperty("responseTooLarge", true);
            reply->abort();
        }
    });
    return reply;
}

QString multipartParameter(const QString& value)
{
    // Escape quoted-string delimiters and encode controls before building a header.
    QString escaped;
    for (const QChar ch : value) {
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7f) {
            escaped += QString::fromLatin1(QUrl::toPercentEncoding(QString(ch)));
        } else {
            if (ch == QLatin1Char('"') || ch == QLatin1Char('\\')) {
                escaped += QLatin1Char('\\');
            }
            escaped += ch;
        }
    }
    return escaped;
}

UploadResponseInfo buildResponseInfo(QNetworkReply* reply, const QString& responseText)
{
    UploadResponseInfo info;
    if (!reply) {
        return info;
    }

    info.statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    info.reasonPhrase = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
    info.responseUrl = reply->url().toString(QUrl::FullyEncoded);

    const QList<QByteArray> rawHeaders = reply->rawHeaderList();
    for (const QByteArray& headerName : rawHeaders) {
        info.headers.insert(QString::fromUtf8(headerName).toLower(), QString::fromUtf8(reply->rawHeader(headerName)));
    }

    info.responseText = responseText;
    return info;
}

QByteArray createJsonBody(const QJsonValue& value, const QFileInfo& fileInfo, const QMap<QString, QString>& secrets)
{
    const QJsonValue substituted = TargetUploaderUtils::substituteJsonValue(value, fileInfo, secrets);
    if (substituted.isObject()) {
        return QJsonDocument(substituted.toObject()).toJson(QJsonDocument::Compact);
    }
    if (substituted.isArray()) {
        return QJsonDocument(substituted.toArray()).toJson(QJsonDocument::Compact);
    }
    // QJsonDocument only represents containers; unwrap a one-element array for scalars.
    const QByteArray wrapped = QJsonDocument(QJsonArray { substituted }).toJson(QJsonDocument::Compact);
    return wrapped.mid(1, wrapped.size() - 2);
}

QString extractConfiguredValue(
    const ParsedResponseExtractor& config, QNetworkReply* reply, const QByteArray& body, const QString& responseText)
{
    if (!config.valid) {
        return { };
    }

    if (config.type == ResponseExtractorType::TextUrl) {
        return responseText;
    }

    if (config.type == ResponseExtractorType::Regex) {
        const QRegularExpression regex(config.pattern);
        const QRegularExpressionMatch match = regex.match(responseText);
        return match.hasMatch() ? match.captured(config.group) : QString { };
    }

    if (config.type == ResponseExtractorType::JsonPointer) {
        // Wrapping permits top-level strings and other JSON scalars on Qt 6.8.
        const auto doc = QJsonDocument::fromJson(QByteArray("[") + body + QByteArray("]"));
        if (!doc.isArray() || doc.array().size() != 1)
            return { };
        const QJsonValue value = TargetUploaderUtils::resolveJsonPointer(doc.array().first(), config.pointer);
        return value.isString() ? value.toString() : QString { };
    }

    if (config.type == ResponseExtractorType::Header) {
        return QString::fromUtf8(reply->rawHeader(config.name.toUtf8()));
    }

    if (config.type == ResponseExtractorType::RedirectUrl) {
        const QVariant redirectTarget = reply->attribute(QNetworkRequest::RedirectionTargetAttribute);
        const auto location = redirectTarget.toUrl();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status < 300 || status >= 400 || !location.isValid() || location.isEmpty())
            return {};
        // Fragment-only redirects inherit the authenticated request query.
        const auto destination = reply->url().resolved(location);
        if (destination.matches(reply->url(), QUrl::RemoveFragment))
            return {};
        return destination.toString(QUrl::FullyEncoded);
    }

    if (config.type == ResponseExtractorType::XmlPath) {
        return TargetUploaderUtils::resolveXmlPath(body, config.path);
    }

    return { };
}

QString extractErrorMessage(const ParsedResponseConfig& responseConfig, QNetworkReply* reply, const QByteArray& body,
    const QString& responseText)
{
    const QString extracted = extractConfiguredValue(responseConfig.error, reply, body, responseText);
    if (!extracted.isEmpty()) {
        return extracted;
    }
    return responseText.isEmpty() ? QStringLiteral("Upload failed with an empty response.") : responseText;
}
}

QJsonObject UploadResponseInfo::toJson() const
{
    if (omitted)
        return {{QStringLiteral("statusCode"), statusCode}, {QStringLiteral("metadataOmitted"), true}};
    return QJsonObject {
        { QStringLiteral("statusCode"), statusCode },
        { QStringLiteral("reasonPhrase"), reasonPhrase },
        { QStringLiteral("responseUrl"), responseUrl },
        { QStringLiteral("headers"), headers },
        { QStringLiteral("responseText"), responseText },
    };
}

void UploadResult::redactDiagnostics(const QStringList& secrets)
{
    errorMessage = CredentialStore::redact(errorMessage, secrets);
    responseInfo.responseText = CredentialStore::redact(responseInfo.responseText, secrets).left(kResponseLimit);
    QUrl endpoint(responseInfo.responseUrl);
    if (endpoint.isValid() && endpoint.hasQuery()) {
        QUrlQuery query(endpoint);
        auto items = query.queryItems(QUrl::FullyEncoded);
        for (auto& item : items) {
            if (CredentialStore::sensitiveField(QUrl::fromPercentEncoding(item.first.toUtf8())))
                item.second = QStringLiteral("[redacted]");
        }
        query.setQueryItems(items);
        endpoint.setQuery(query);
        responseInfo.responseUrl = endpoint.toString(QUrl::FullyEncoded);
    }
    responseInfo.responseUrl = CredentialStore::redact(responseInfo.responseUrl, secrets);
    responseInfo.reasonPhrase = CredentialStore::redact(responseInfo.reasonPhrase, secrets);
    for (auto it = responseInfo.headers.begin(); it != responseInfo.headers.end(); ++it)
        it.value() = it.key().compare(QStringLiteral("set-cookie"), Qt::CaseInsensitive) == 0
            ? QStringLiteral("[redacted]") : CredentialStore::redact(it.value().toString(), secrets);
}

void UploadResult::redactTestResult(const QStringList& secrets)
{
    redactDiagnostics(secrets);
    url = CredentialStore::redact(url, secrets);
    thumbnailUrl = CredentialStore::redact(thumbnailUrl, secrets);
    deletionUrl = CredentialStore::redact(deletionUrl, secrets);
}

QJsonObject UploadResult::toJson() const
{
    QJsonObject object {
        { QStringLiteral("ok"), ok },
        { QStringLiteral("url"), url },
        { QStringLiteral("errorMessage"), errorMessage },
        { QStringLiteral("response"), responseInfo.toJson() },
    };
    if (!thumbnailUrl.isEmpty()) {
        object.insert(QStringLiteral("thumbnailUrl"), thumbnailUrl);
    }
    if (!deletionUrl.isEmpty()) {
        object.insert(QStringLiteral("deletionUrl"), deletionUrl);
    }
    return object;
}

TargetUploader::TargetUploader(const QJsonObject& config) { setConfig(config); }

TargetUploader::TargetUploader(const ParsedTargetConfig& config) { setConfig(config); }

void TargetUploader::setConfig(const QJsonObject& config)
{
    QList<TargetDiagnostic> diagnostics;
    ParsedTargetConfig parsed;
    const bool valid = TargetConfigParser::parse(config, &parsed, &diagnostics);
    setConfig(parsed);
    m_requestConfigValid = valid;
    m_responseConfigValid = valid && parsed.response.success.valid;
}

void TargetUploader::setConfig(const ParsedTargetConfig& config)
{
    m_targetConfig = config;
    m_requestConfigValid = config.valid;
    m_responseConfigValid = config.valid && config.response.success.valid;
}

QString TargetUploader::id() const { return m_targetConfig.core.id; }

QString TargetUploader::displayName() const { return m_targetConfig.core.displayName; }

QNetworkReply* TargetUploader::upload(const QString& filePath, QNetworkAccessManager* manager)
{
    m_lastError = QStringLiteral("Could not start upload. Check the configuration and selected file.");
    for (const auto& key : CredentialStore::walletKeys(m_targetConfig.request)) {
        if (m_secrets.value(key).isEmpty()) {
            m_lastError = QStringLiteral("Credential '%1' has not been resolved.").arg(key);
            return nullptr;
        }
    }
    if (!manager) {
        return nullptr;
    }

    QFileInfo fileInfo(filePath);
    if (!fileInfo.exists() || !fileInfo.isFile()) {
        return nullptr;
    }

    if (!m_requestConfigValid || m_targetConfig.request.url.isEmpty() || m_targetConfig.request.method.isEmpty()) {
        return nullptr;
    }

    QNetworkRequest requestObj { TargetUploaderUtils::applyQueryParameters(
        m_targetConfig.request.url, m_targetConfig.request.query, fileInfo, m_secrets) };
    const auto endpoint = requestObj.url();
    if (!endpoint.isValid() || endpoint.host().isEmpty() || endpoint.isRelative()
        || (endpoint.scheme() != QLatin1StringView("http") && endpoint.scheme() != QLatin1StringView("https"))) {
        m_lastError = QStringLiteral("Upload endpoint must be an absolute HTTP or HTTPS URL after substitution.");
        return nullptr;
    }
    requestObj.setHeader(
        QNetworkRequest::UserAgentHeader, QStringLiteral("plasma-share-uploader/" PLASMA_SHARE_UPLOADER_VERSION));
    requestObj.setTransferTimeout(kUploadTimeoutMs);
    if (m_targetConfig.response.success.valid
        && m_targetConfig.response.success.type == ResponseExtractorType::RedirectUrl) {
        requestObj.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    }
    TargetUploaderUtils::applyHeaders(m_targetConfig.request.headers, fileInfo, requestObj, m_secrets);

    if (m_targetConfig.request.type == RequestBodyType::Raw) {
        auto* file = new QFile(filePath);
        if (!file->open(QIODevice::ReadOnly)) {
            file->deleteLater();
            return nullptr;
        }

        requestObj.setHeader(QNetworkRequest::ContentTypeHeader,
            m_targetConfig.request.contentType.isEmpty() ? QStringLiteral("application/octet-stream")
                                                         : m_targetConfig.request.contentType);

        QNetworkReply* reply = nullptr;
        if (m_targetConfig.request.method == QLatin1StringView("PUT")) {
            reply = manager->put(requestObj, file);
        } else if (m_targetConfig.request.method == QLatin1StringView("POST")) {
            reply = manager->post(requestObj, file);
        }

        if (!reply) {
            file->deleteLater();
            return nullptr;
        }
        file->setParent(reply);
        return boundedReply(reply);
    }

    if (m_targetConfig.request.type == RequestBodyType::Multipart) {
        if (m_targetConfig.request.method != QLatin1StringView("POST")) {
            return nullptr;
        }
        if (m_targetConfig.request.fileField.isEmpty()) {
            return nullptr;
        }

        auto* multi = new QHttpMultiPart(QHttpMultiPart::FormDataType);
        for (auto it = m_targetConfig.request.multipartFields.begin();
            it != m_targetConfig.request.multipartFields.end(); ++it) {
            QHttpPart fieldPart;
            const QString disposition = QStringLiteral("form-data; name=\"%1\"").arg(multipartParameter(it.key()));
            fieldPart.setHeader(QNetworkRequest::ContentDispositionHeader, disposition);
            fieldPart.setBody(TargetUploaderUtils::substituteRequestValue(it.value(), fileInfo, m_secrets).toUtf8());
            multi->append(fieldPart);
        }

        auto* file = new QFile(filePath);
        if (!file->open(QIODevice::ReadOnly)) {
            file->deleteLater();
            delete multi;
            return nullptr;
        }

        QHttpPart filePart;
        const QString disposition
            = QStringLiteral("form-data; name=\"%1\"; filename=\"%2\"")
                  .arg(multipartParameter(m_targetConfig.request.fileField), multipartParameter(fileInfo.fileName()));
        filePart.setHeader(QNetworkRequest::ContentDispositionHeader, disposition);
        filePart.setBodyDevice(file);
        file->setParent(multi);
        multi->append(filePart);

        QNetworkReply* reply = manager->post(requestObj, multi);
        multi->setParent(reply);
        return boundedReply(reply);
    }

    if (m_targetConfig.request.type == RequestBodyType::FormUrlencoded) {
        const QByteArray body
            = TargetUploaderUtils::createFormUrlencodedBody(m_targetConfig.request.formFields, fileInfo, m_secrets);
        auto* buffer = new QBuffer;
        buffer->setData(body);
        buffer->open(QIODevice::ReadOnly);
        requestObj.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));

        QNetworkReply* reply = nullptr;
        if (m_targetConfig.request.method == QLatin1StringView("POST")) {
            reply = manager->post(requestObj, buffer);
        } else if (m_targetConfig.request.method == QLatin1StringView("PUT")) {
            reply = manager->put(requestObj, buffer);
        }
        if (!reply) {
            buffer->deleteLater();
            return nullptr;
        }
        buffer->setParent(reply);
        return boundedReply(reply);
    }

    if (m_targetConfig.request.type == RequestBodyType::Json) {
        const QByteArray body = createJsonBody(m_targetConfig.request.jsonValue, fileInfo, m_secrets);
        auto* buffer = new QBuffer;
        buffer->setData(body);
        buffer->open(QIODevice::ReadOnly);
        requestObj.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));

        QNetworkReply* reply = nullptr;
        if (m_targetConfig.request.method == QLatin1StringView("POST")) {
            reply = manager->post(requestObj, buffer);
        } else if (m_targetConfig.request.method == QLatin1StringView("PUT")) {
            reply = manager->put(requestObj, buffer);
        }
        if (!reply) {
            buffer->deleteLater();
            return nullptr;
        }
        buffer->setParent(reply);
        return boundedReply(reply);
    }

    return nullptr;
}

UploadResult TargetUploader::parseReply(QNetworkReply* reply) const
{
    UploadResult result;
    if (!reply) {
        result.errorMessage = QStringLiteral("No reply received from server.");
        return result;
    }

    const QByteArray body = reply->isOpen() ? reply->readAll().trimmed() : QByteArray { };
    const QString responseText = QString::fromUtf8(body);
    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    result.responseInfo = buildResponseInfo(reply, responseText);

    if (reply->property("responseTooLarge").toBool()) {
        result.responseInfo.responseText = result.responseInfo.responseText.left(kResponseLimit);
        result.errorMessage = QStringLiteral("Upload stopped: response exceeds 1 MiB.");
        return result;
    }
    if (statusCode >= 400) {
        result.errorMessage = extractErrorMessage(m_targetConfig.response, reply, body, responseText);
        return result;
    }

    if (reply->error() != QNetworkReply::NoError) {
        result.errorMessage = reply->errorString();
        return result;
    }

    if (!m_responseConfigValid || !m_targetConfig.response.success.valid) {
        result.errorMessage = QStringLiteral("Missing valid response extractor configuration.");
        return result;
    }

    if (m_targetConfig.response.success.type == ResponseExtractorType::JsonPointer) {
        const auto document = QJsonDocument::fromJson(QByteArray("[") + body + QByteArray("]"));
        if (!document.isArray() || document.array().size() != 1) {
            result.errorMessage = QStringLiteral("Upload response was not valid JSON.");
            return result;
        }
    }
    auto validUrl = [](QString& text) {
        text = text.trimmed();
        const QUrl url(text, QUrl::StrictMode);
        return url.isValid() && !url.host().isEmpty() && !url.isRelative()
            && (url.scheme() == QLatin1StringView("http") || url.scheme() == QLatin1StringView("https"));
    };
    result.url = extractConfiguredValue(m_targetConfig.response.success, reply, body, responseText);
    if (result.url.isEmpty() || !validUrl(result.url)) {
        result.errorMessage = extractConfiguredValue(m_targetConfig.response.error, reply, body, responseText);
        if (result.errorMessage.isEmpty())
            result.errorMessage = m_targetConfig.response.success.type == ResponseExtractorType::RedirectUrl
                ? QStringLiteral("Expected an HTTP redirect to a different HTTP or HTTPS URL.")
                : QStringLiteral("Response URL must be an absolute HTTP or HTTPS URL.");
        result.url.clear();
        return result;
    }
    result.thumbnailUrl = extractConfiguredValue(m_targetConfig.response.thumbnail, reply, body, responseText);
    result.deletionUrl = extractConfiguredValue(m_targetConfig.response.deletion, reply, body, responseText);
    for (auto output : { std::pair<QString*, QString> { &result.thumbnailUrl, QStringLiteral("Thumbnail URL") },
             { &result.deletionUrl, QStringLiteral("Deletion URL") } }) {
        if (!output.first->isEmpty() && !validUrl(*output.first)) {
            result.errorMessage = output.second + QStringLiteral(" must be an absolute HTTP or HTTPS URL.");
            result.url.clear();
            result.thumbnailUrl.clear();
            result.deletionUrl.clear();
            return result;
        }
    }
    result.ok = true;
    return result;
}

UploadResult TargetUploader::parseResponse(const UploadResponseInfo& response) const
{
    // Feed offline fixtures through the exact network-reply parser used by uploads.
    class FixtureReply final : public QNetworkReply {
    public:
        explicit FixtureReply(const UploadResponseInfo& info)
            : body(info.responseText.toUtf8())
        {
            open(QIODevice::ReadOnly);
            setUrl(QUrl(info.responseUrl));
            setAttribute(QNetworkRequest::HttpStatusCodeAttribute, info.statusCode);
            setAttribute(QNetworkRequest::HttpReasonPhraseAttribute, info.reasonPhrase);
            for (auto it = info.headers.begin(); it != info.headers.end(); ++it) {
                setRawHeader(it.key().toUtf8(), it.value().toString().toUtf8());
                if (it.key().compare(QStringLiteral("location"), Qt::CaseInsensitive) == 0)
                    setAttribute(QNetworkRequest::RedirectionTargetAttribute, QUrl(it.value().toString()));
            }
            setFinished(true);
        }
        void abort() override { }
        qint64 bytesAvailable() const override { return body.size() - offset + QNetworkReply::bytesAvailable(); }
        qint64 readData(char* data, qint64 size) override
        {
            const auto count = qMin(size, body.size() - offset);
            if (count <= 0)
                return -1;
            memcpy(data, body.constData() + offset, size_t(count));
            offset += count;
            return count;
        }
        QByteArray body;
        qint64 offset = 0;
    } reply(response);
    return parseReply(&reply);
}
