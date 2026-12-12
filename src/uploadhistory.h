#pragma once
#include "apppreferences.h"
#include <QDateTime>
#include <QSet>
#include <QUuid>

namespace UploadHistory {
struct Entry {
    QUuid id;
    QDateTime timestamp;
    QString targetId, targetName, filename, url, thumbnailUrl, deletionUrl;
    QByteArray serialize() const;
};
struct Result {
    QList<Entry> entries;
    QString error;
    int malformed = 0;
    int previewCount = 0;
    bool preferencesSaved = false;
};

QString path();
bool validLink(const QString& text);
// These operations may wait for other processes or scan the file. Run on a worker.
QString append(const Entry& entry);
Result load(const QSet<QUuid>& remove = {});
Result saveRetention(const AppPreferences& preferences, const QByteArray& snapshot, int confirmedCount = 0);
}
