#pragma once

#include "targetdiagnostic.h"
#include <QJsonObject>
#include <QRegularExpression>

namespace TargetFormat {
inline bool appendDiagnostic(QList<TargetDiagnostic>* diagnostics, const QString& path, const QString& code,
    const QString& message)
{
    // Keep a pathological target from creating thousands of UI rows.
    constexpr int limit = 200;
    if (diagnostics && diagnostics->size() < limit)
        diagnostics->append({ TargetDiagnosticSeverity::Error, {}, path, code, message });
    else if (diagnostics && diagnostics->size() == limit)
        diagnostics->append({ TargetDiagnosticSeverity::Error, {}, {}, QStringLiteral("format.truncated"),
            QStringLiteral("More issues exist. Fix the first 200 to see the rest.") });
    return false;
}

inline bool problem(QList<TargetDiagnostic>* diagnostics, const QString& path, const QString& message,
    const QString& code = QStringLiteral("format.invalid"))
{
    return appendDiagnostic(diagnostics, path, code, message);
}

inline bool string(const QJsonObject& object, const QString& key, const QString& path,
    QList<TargetDiagnostic>* diagnostics, bool required = false, bool nonempty = false)
{
    const auto value = object.value(key);
    if (value.isUndefined() && !required)
        return true;
    if (!value.isString() || (nonempty && value.toString().isEmpty()))
        return problem(diagnostics, path + QLatin1Char('/') + key,
            nonempty ? QStringLiteral("Must be a non-empty string") : QStringLiteral("Must be a string"));
    return true;
}
inline bool removed(const QJsonObject& object, std::initializer_list<const char*> keys, const QString& path,
    QList<TargetDiagnostic>* diagnostics)
{
    bool ok = true;
    for (const auto key : keys) {
        const auto name = QString::fromLatin1(key);
        if (object.contains(name))
            ok = problem(diagnostics, path + QLatin1Char('/') + name,
                     QStringLiteral(
                         "This field is not supported in schemaVersion 1; see the target format documentation"),
                     QStringLiteral("format.removed"))
                && ok;
    }
    return ok;
}
inline bool headerName(const QString& name)
{
    static const QRegularExpression token(QStringLiteral(R"(\A[!#$%&'*+.^_`|~A-Za-z0-9-]+\z)"));
    return token.match(name).hasMatch();
}
inline bool mimeMatchesPattern(const QString& type, const QString& pattern)
{
    if (pattern == QLatin1StringView("*/*"))
        return true;
    if (pattern.endsWith(QLatin1StringView("/*")))
        return QStringView(type).startsWith(QStringView(pattern).chopped(1), Qt::CaseInsensitive);
    return type.compare(pattern, Qt::CaseInsensitive) == 0;
}
inline bool mimePattern(const QString& value)
{
    static const QRegularExpression pattern(
        QStringLiteral(R"(\A(?:\*/\*|[A-Za-z0-9!#$%&'+.^_`|~-]+/(?:\*|[A-Za-z0-9!#$%&'+.^_`|~-]+))\z)"));
    return pattern.match(value).hasMatch();
}
inline bool extension(const QString& value)
{
    static const QRegularExpression pattern(QStringLiteral(R"(\A\.?[^.\s/*\\]+\z)"));
    return pattern.match(value).hasMatch();
}
}
