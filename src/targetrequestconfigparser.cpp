#include "targetrequestconfigparser.h"
#include "targetformat.h"
#include "targetuploader_utils.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

namespace {
using TargetFormat::appendDiagnostic;

bool validateReferences(const QJsonValue& value, const QString& path, QList<TargetDiagnostic>* diagnostics,
    bool jsonBody = false)
{
    bool ok = true;
    if (value.isString()) {
        const auto text = value.toString();
        static const QRegularExpression token(QStringLiteral(R"(\$\{(WALLET:|ENV:|[A-Z_]+\}))"));
        auto matches = token.globalMatch(text);
        while (matches.hasNext()) {
            const auto match = matches.next();
            const auto name = match.capturedView(1);
            if (!jsonBody && !name.endsWith(QLatin1Char(':'))) continue;
            if (TargetUploaderUtils::requestPlaceholder().match(text, match.capturedStart(),
                    QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption).hasMatch()) continue;
            if (name == u"WALLET:")
                return appendDiagnostic(diagnostics, path, QStringLiteral("request.wallet.invalid"),
                    QStringLiteral("Use ${WALLET:name} with letters, digits, dot, dash or underscore."));
            if (name == u"ENV:")
                return appendDiagnostic(diagnostics, path, QStringLiteral("request.env.invalid"),
                    QStringLiteral("Use ${ENV:NAME} with letters, digits or underscores. The name cannot start with a digit."));
            return appendDiagnostic(diagnostics, path, QStringLiteral("request.body.value.placeholder.unsupported"),
                QStringLiteral("Unsupported JSON placeholder %1.").arg(match.captured()));
        }
    } else if (value.isObject()) {
        const auto object = value.toObject();
        for (auto it = object.begin(); it != object.end(); ++it)
            ok = validateReferences(it.value(), path + QLatin1Char('/') + TargetUploaderUtils::encodeJsonPointerToken(it.key()),
                     diagnostics, jsonBody) && ok;
    } else if (value.isArray()) {
        const auto array = value.toArray();
        for (qsizetype i = 0; i < array.size(); ++i)
            ok = validateReferences(array.at(i), path + QLatin1Char('/') + QString::number(i), diagnostics, jsonBody) && ok;
    }
    return ok;
}

bool parseStringMap(const QJsonValue& value, const QString& path, const QString& jsonPath,
    QMap<QString, QString>* out, QList<TargetDiagnostic>* diagnostics)
{
    if (!value.isUndefined() && !value.isObject()) {
        return appendDiagnostic(diagnostics, jsonPath, QStringLiteral("%1.type").arg(path),
            QStringLiteral("Use a JSON object."));
    }

    bool ok = true;
    QMap<QString, QString> parsed;
    const QJsonObject object = value.toObject();
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (it.key().isEmpty()) {
            ok = appendDiagnostic(diagnostics, jsonPath, QStringLiteral("%1.key.empty").arg(path),
                QStringLiteral("Enter a non-empty field name."));
        }
        if (!it.value().isString()) {
            ok = appendDiagnostic(diagnostics, QStringLiteral("%1/%2").arg(jsonPath, TargetUploaderUtils::encodeJsonPointerToken(it.key())),
                QStringLiteral("%1.value.type").arg(path),
                QStringLiteral("Use a string value."));
            continue;
        }
        parsed.insert(it.key(), it.value().toString());
    }

    if (out) {
        *out = parsed;
    }
    return ok;
}

}

bool TargetRequestConfigParser::parse(
    const QJsonObject& target, ParsedRequestConfig* parsed, QList<TargetDiagnostic>* diagnostics)
{
    const auto requestValue = target.value(QStringLiteral("request"));
    if (!requestValue.isObject())
        return TargetFormat::problem(diagnostics, QStringLiteral("/request"), QStringLiteral("Must be an object"));
    const auto request = requestValue.toObject();
    const auto requestPath = QStringLiteral("/request");
    const auto bodyPath = QStringLiteral("/request/body");
    ParsedRequestConfig local;
    local.url = request.value(QStringLiteral("url")).toString();
    local.method = request.value(QStringLiteral("method")).toString();
    bool ok = TargetFormat::string(request, QStringLiteral("url"), requestPath, diagnostics, true, true);
    if (ok) {
        const auto path = QStringLiteral("/request/url");
        ok = validateReferences(local.url, path, diagnostics);
        // A leading credential can supply the entire endpoint. For fixed URLs,
        // check the static structure without reading credentials or files.
        const auto& token = TargetUploaderUtils::requestPlaceholder();
        const auto first = token.match(local.url);
        const bool dynamicOrigin = first.capturedStart() == 0 && (first.hasCaptured(u"env") || first.hasCaptured(u"wallet"));
        if (ok && !dynamicOrigin && !TargetUploaderUtils::isHttpUrl(
                QUrl(QString(local.url).replace(token, QStringLiteral("1")), QUrl::StrictMode)))
            ok = TargetFormat::problem(diagnostics, path, QStringLiteral("Enter an absolute HTTP or HTTPS URL with a host."),
                QStringLiteral("request.url.invalid"));
    }
    if (local.method != QLatin1StringView("POST") && local.method != QLatin1StringView("PUT"))
        ok = TargetFormat::problem(
            diagnostics, requestPath + QStringLiteral("/method"), QStringLiteral("Must be POST or PUT"));
    ok = TargetFormat::removed(
             request, { "type", "multipart", "formUrlencoded", "json", "contentType" }, requestPath, diagnostics)
        && ok;
    for (const auto key : { "headers", "query" })
        ok = validateReferences(request.value(QLatin1StringView(key)),
                 requestPath + QLatin1Char('/') + QString::fromLatin1(key), diagnostics)
            && ok;
    ok = parseStringMap(request.value(QStringLiteral("headers")), QStringLiteral("request.headers"),
             requestPath + QStringLiteral("/headers"), &local.headers, diagnostics)
        && ok;
    QSet<QString> names;
    for (auto it = local.headers.cbegin(); it != local.headers.cend(); ++it) {
        const auto name = it.key().toLower();
        const auto path = QStringLiteral("/request/headers/") + TargetUploaderUtils::encodeJsonPointerToken(it.key());
        if (!name.isEmpty() && !TargetFormat::headerName(it.key()))
            ok = TargetFormat::problem(diagnostics, path, QStringLiteral("Use a valid HTTP header name without spaces or colons."),
                QStringLiteral("request.headers.key.invalid"));
        else if (names.contains(name))
            ok = TargetFormat::problem(diagnostics, path, QStringLiteral("Duplicate HTTP header. Names are case-insensitive."),
                QStringLiteral("request.headers.key.duplicate"));
        names.insert(name);
    }
    ok = parseStringMap(request.value(QStringLiteral("query")), QStringLiteral("request.query"),
             requestPath + QStringLiteral("/query"), &local.query, diagnostics)
        && ok;
    const auto bodyValue = request.value(QStringLiteral("body"));
    if (!bodyValue.isObject()) {
        ok = TargetFormat::problem(diagnostics, bodyPath, QStringLiteral("Must be an object"));
    } else {
        const auto body = bodyValue.toObject();
        const auto type = body.value(QStringLiteral("type")).toString();
        // Retain inactive body settings when the editor switches formats, but
        // validate their types too so mistyped known fields cannot be ignored.
        ok = TargetFormat::string(body, QStringLiteral("fileField"), bodyPath, diagnostics,
                 type == QLatin1StringView("multipart"), type == QLatin1StringView("multipart"))
            && ok;
        ok = TargetFormat::string(body, QStringLiteral("contentType"), bodyPath, diagnostics) && ok;
        QMap<QString, QString> fields;
        ok = parseStringMap(body.value(QStringLiteral("fields")), QStringLiteral("request.body.fields"),
                 bodyPath + QStringLiteral("/fields"), &fields, diagnostics)
            && ok;
        if (type == QLatin1StringView("multipart")) {
            local.type = RequestBodyType::Multipart;
            local.fileField = body.value(QStringLiteral("fileField")).toString();
            local.multipartFields = fields;

            if (local.method == QLatin1StringView("PUT"))
                ok = TargetFormat::problem(diagnostics, requestPath + QStringLiteral("/method"),
                    QStringLiteral("Multipart uploads require POST"));
        } else if (type == QLatin1StringView("raw")) {
            local.type = RequestBodyType::Raw;
            local.contentType = body.value(QStringLiteral("contentType")).toString();
        } else if (type == QLatin1StringView("form_urlencoded")) {
            local.type = RequestBodyType::FormUrlencoded;
            local.formFields = fields;
            if (!body.contains(QStringLiteral("fields")))
                ok = TargetFormat::problem(diagnostics, bodyPath + QStringLiteral("/fields"),
                    QStringLiteral("Must be a string map (an empty object is allowed)"));
        } else if (type == QLatin1StringView("json")) {
            local.type = RequestBodyType::Json;
            if (!body.contains(QStringLiteral("value")))
                ok = TargetFormat::problem(diagnostics, bodyPath + QStringLiteral("/value"),
                    QStringLiteral("Must be present; any JSON value, including null, is allowed"));
            else {
                local.jsonValue = body.value(QStringLiteral("value"));
            }
        } else {
            ok = TargetFormat::problem(diagnostics, bodyPath + QStringLiteral("/type"),
                QStringLiteral("Must be multipart, raw, form_urlencoded, or json"));
        }
    }
    if (local.type == RequestBodyType::Json)
        ok = validateReferences(local.jsonValue, bodyPath + QStringLiteral("/value"), diagnostics, true) && ok;
    else if (local.type == RequestBodyType::Multipart || local.type == RequestBodyType::FormUrlencoded)
        ok = validateReferences(bodyValue.toObject().value(QStringLiteral("fields")),
                 bodyPath + QStringLiteral("/fields"), diagnostics)
            && ok;
    if (parsed)
        *parsed = local;
    return ok;
}
