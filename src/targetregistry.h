#pragma once

#include "targetdiagnostic.h"
#include "targetdefinition.h"

#include <QList>
#include <QHash>
#include <optional>
#include <QString>

class TargetRegistry
{
public:
    struct ActiveIds {
        QHash<QString, QString> paths;
        std::optional<TargetDiagnostic> conflict(const QString& id, const QString& path) const;
    };

    struct LoadResult {
        ActiveIds activeIds;
        QList<TargetDefinition> targets;
        QList<TargetDiagnostic> diagnostics;
    };

    explicit TargetRegistry(QString bundledPath = {}, QString activePath = {});

    static constexpr qsizetype maxTargetBytes = 4 * 1024 * 1024;
    static QString readFile(const QString &path, QByteArray &bytes);
    struct File {
        QString path;
        QByteArray bytes;
        QByteArray link;
        QString readError;
        QJsonObject object;
        QList<TargetDiagnostic> diagnostics;
    };
    static File inspect(const QString& path, ParsedTargetConfig* parsed = nullptr);
    LoadResult loadTargets(QList<File>* files = nullptr) const;
    QString bundledTargetsPath() const;
    QString activeTargetsPath() const;

private:
    QString m_bundledPath;
    QString m_activePath;
};
