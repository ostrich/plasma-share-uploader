#pragma once

#include <QFileInfo>
#include <QStringList>

enum class TargetDiagnosticSeverity
{
    Error
};

struct TargetDiagnostic
{
    TargetDiagnosticSeverity severity = TargetDiagnosticSeverity::Error;
    QString filePath;
    QString jsonPath;
    QString code;
    QString message;

    int cursor = -1;

    QString detail() const
    {
        return jsonPath.isEmpty() ? message : jsonPath + QStringLiteral(": ") + message;
    }

    static QStringList messages(const QList<TargetDiagnostic>& diagnostics)
    {
        QStringList result;
        for (const auto& d : diagnostics) result.append(d.detail());
        return result;
    }

    QString displayText() const
    {
        if (filePath.isEmpty()) {
            return detail();
        }

        const QString fileName = QFileInfo(filePath).fileName();
        if (fileName.isEmpty()) {
            return QStringLiteral("%1: %2").arg(filePath, detail());
        }
        return QStringLiteral("%1: %2").arg(fileName, detail());
    }
};
