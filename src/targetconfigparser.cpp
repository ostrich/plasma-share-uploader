#include "targetconfigparser.h"
#include "targetformat.h"
#include <QJsonDocument>

QJsonObject TargetConfigParser::decode(const QByteArray& bytes, QList<TargetDiagnostic>& diagnostics)
{
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(bytes, &error);
    if (document.isObject()) return document.object();

    TargetDiagnostic issue;
    issue.code = QStringLiteral("file.invalid_json_object");
    issue.message = QStringLiteral("A target must be a JSON object.");
    if (error.error != QJsonParseError::NoError) {
        auto prefix = QString::fromUtf8(bytes.constData(), error.offset);
        prefix.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        issue.cursor = int(prefix.size());
        issue.message = QStringLiteral("JSON at line %1, column %2 (byte %3): %4")
                            .arg(prefix.count(QLatin1Char('\n')) + 1)
                            .arg(prefix.size() - prefix.lastIndexOf(QLatin1Char('\n')))
                            .arg(error.offset).arg(error.errorString());
    }
    diagnostics.append(issue);
    return {};
}

bool TargetConfigParser::parseBytes(const QByteArray& bytes, ParsedTargetConfig* parsed,
    QList<TargetDiagnostic>& diagnostics, QJsonObject* object)
{
    const auto before = diagnostics.size();
    const auto target = decode(bytes, diagnostics);
    if (object) *object = target;
    if (diagnostics.size() != before) {
        if (parsed) *parsed = {};
        return false;
    }
    return parse(target, parsed, &diagnostics);
}

bool TargetConfigParser::parse(
    const QJsonObject& target, ParsedTargetConfig* parsed, QList<TargetDiagnostic>* diagnostics)
{
    ParsedTargetConfig local;
    const auto version = target.value(QStringLiteral("schemaVersion"));
    if (!version.isDouble() || version.toDouble() != 1) {
        if (parsed)
            *parsed = local;
        return TargetFormat::problem(diagnostics, QStringLiteral("/schemaVersion"),
            QStringLiteral("Set schemaVersion to the number 1. Other versions are unsupported."),
            QStringLiteral("schemaVersion.unsupported"));
    }

    bool ok = TargetCoreConfigParser::parse(target, &local.core, diagnostics);
    ok = TargetRequestConfigParser::parse(target, &local.request, diagnostics) && ok;
    ok = TargetResponseConfigParser::parse(target, &local.response, diagnostics) && ok;
    ok = TargetPreUploadConfigParser::parse(target, &local.preUpload, diagnostics) && ok;
    local.valid = ok;

    if (parsed) {
        *parsed = local;
    }
    return ok;
}
