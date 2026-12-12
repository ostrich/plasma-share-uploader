#pragma once

#include <QJsonObject>
#include <QStringList>

// One snapshot per Share operation. The last selection is state, not a setting.
struct AppPreferences {
    bool fetchFavicons = true;
    bool fetchRemoteIcons = true;
    bool rememberLast = false;
    QString preferredTarget;
    bool copyLinks = true;
    bool copyPartial = true;
    QString linkFormat = QStringLiteral("plain");
    QString separator = QStringLiteral("\n");
    bool notifySuccess = true;
    bool notifyFailure = true;
    bool notifyPartial = true;
    int timeoutSeconds = 30;
    bool stopOnFailure = true;
    bool historyEnabled = false;
    int historyMaxAgeDays = 0;
    int historyMaxEntries = 0;
    QStringList historyExcludedTargets;
    bool records(const QString& id) const { return historyEnabled && !historyExcludedTargets.contains(id); }
    bool limitsHistory() const { return historyMaxAgeDays || historyMaxEntries; }

    static QString filePath();
    static AppPreferences load(QByteArray* snapshot = nullptr, QString* error = nullptr);
    static AppPreferences fromJson(const QJsonObject& object);
    QJsonObject toJson() const;
    QString save(const QByteArray& snapshot) const;
    QString clipboardText(const QStringList& urls) const;
    int initialIndex(const QStringList& ids) const;
    void remember(const QString& id) const;
};
