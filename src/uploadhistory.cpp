#include "uploadhistory.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>

namespace UploadHistory {
using namespace Qt::StringLiterals;
QString path()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation)
        + u"/plasma-share-uploader/history.jsonl"_s;
}

bool validLink(const QString& text)
{
    const QUrl url(text, QUrl::StrictMode);
    return url.isValid() && !url.host().isEmpty() && (url.scheme() == u"http" || url.scheme() == u"https");
}

QByteArray Entry::serialize() const
{
    QJsonObject object { { u"id"_s, id.toString(QUuid::WithoutBraces) },
        { u"timestamp"_s, timestamp.toUTC().toString(Qt::ISODateWithMs) },
        { u"filename"_s, filename }, { u"targetId"_s, targetId }, { u"targetName"_s, targetName }, { u"url"_s, url } };
    if (!thumbnailUrl.isEmpty()) object.insert(u"thumbnailUrl"_s, thumbnailUrl);
    if (!deletionUrl.isEmpty()) object.insert(u"deletionUrl"_s, deletionUrl);
    return QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
}

namespace {
const auto privateFile = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
const auto readError = u"Cannot read upload history."_s;
const auto writeError = u"Cannot save upload history."_s;
struct Guard {
    QLockFile lock { path() + u".lock"_s };
    QString acquire()
    {
        const QFileInfo dir(QFileInfo(path()).absolutePath());
        if (!QDir().mkpath(dir.filePath()) || dir.isSymLink()
            || !QFile::setPermissions(dir.filePath(), privateFile | QFileDevice::ExeOwner))
            return u"Cannot secure the history folder."_s;
        if (!lock.tryLock(5000)) return u"History is locked or inaccessible. Try again."_s;
        const QFileInfo file(path());
        if (file.isSymLink() || (file.exists() && (!file.isFile() || !QFile::setPermissions(path(), privateFile))))
            return u"Cannot secure the history file."_s;
        return {};
    }
};

Entry parse(const QByteArray& line)
{
    const auto o = QJsonDocument::fromJson(line).object();
    return { QUuid(o.value(u"id").toString()), QDateTime::fromString(o.value(u"timestamp").toString(), Qt::ISODateWithMs),
        o.value(u"targetId").toString(), o.value(u"targetName").toString(), o.value(u"filename").toString(),
        o.value(u"url").toString(), o.value(u"thumbnailUrl").toString(), o.value(u"deletionUrl").toString() };
}

// Keep offsets so pruning preserves malformed lines and future fields byte for byte.
struct Scan {
    struct Span { qint64 start, end; };
    QList<Span> spans;
    Result result;
    QSet<QUuid> removed;

    void read(const AppPreferences& policy, const QSet<QUuid>& manual = {})
    {
        QFile input(path());
        if (!input.exists()) return;
        if (!input.open(QIODevice::ReadOnly)) {
            result.error = readError;
            return;
        }
        const auto cutoff = QDateTime::currentDateTimeUtc().addDays(-policy.historyMaxAgeDays);
        QSet<QUuid> seen;
        QList<qsizetype> candidates;
        while (!input.atEnd()) {
            const auto start = input.pos();
            const auto line = input.readLine();
            if (line.isEmpty()) break;
            auto entry = parse(line);
            if (entry.id.isNull() || !entry.timestamp.isValid() || entry.targetId.isEmpty()
                || entry.filename.isEmpty() || !validLink(entry.url) || seen.contains(entry.id)
                || (!entry.thumbnailUrl.isEmpty() && !validLink(entry.thumbnailUrl))
                || (!entry.deletionUrl.isEmpty() && !validLink(entry.deletionUrl))) {
                ++result.malformed;
                continue;
            }
            seen.insert(entry.id);
            if (manual.contains(entry.id) || (policy.historyMaxAgeDays && entry.timestamp < cutoff))
                removed.insert(entry.id);
            else if (policy.historyMaxEntries)
                candidates.append(result.entries.size());
            spans.append({start, input.pos()});
            result.entries.append(std::move(entry));
        }
        if (input.error() != QFileDevice::NoError || input.pos() != input.size()) {
            result.error = readError;
            return;
        }
        if (policy.historyMaxEntries && candidates.size() > policy.historyMaxEntries) {
            auto boundary = candidates.begin() + policy.historyMaxEntries;
            std::nth_element(candidates.begin(), boundary, candidates.end(), [&](qsizetype a, qsizetype b) {
                const auto& x = result.entries.at(a).timestamp;
                const auto& y = result.entries.at(b).timestamp;
                return x == y ? a > b : x > y;
            });
            for (auto it = boundary; it != candidates.end(); ++it)
                removed.insert(result.entries.at(*it).id);
        }
    }

    void rewrite()
    {
        if (!result.error.isEmpty() || removed.isEmpty()) return;
        QFile input(path());
        QSaveFile output(path());
        result.error = writeError;
        if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)
            || !output.setPermissions(privateFile)) return;
        auto copyUntil = [&](qint64 end) {
            while (input.pos() < end) {
                const auto chunk = input.read(qMin<qint64>(end - input.pos(), 65536));
                if (chunk.isEmpty() || output.write(chunk) != chunk.size()) return false;
            }
            return true;
        };
        for (qsizetype i = 0; i < result.entries.size(); ++i) {
            if (!removed.contains(result.entries.at(i).id)) continue;
            if (!copyUntil(spans.at(i).start) || !input.seek(spans.at(i).end)) return;
        }
        if (!copyUntil(input.size()) || !output.commit()) return;
        result.error.clear();
        result.entries.removeIf([&](const Entry& entry) { return removed.contains(entry.id); });
    }
};
}

QString append(const Entry& entry)
{
    Guard guard;
    const auto error = guard.acquire();
    if (!error.isEmpty()) return error;
    const auto settings = AppPreferences::load();
    if (!settings.records(entry.targetId)) return {};
    QFile file(path());
    if (!file.open(QIODevice::ReadWrite | QIODevice::Append, privateFile)) return writeError;
    if (file.size()) {
        if (!file.seek(file.size() - 1)) return readError;
        const auto tail = file.read(1);
        if (tail.isEmpty()) return readError;
        if (tail != "\n" && file.write("\n") != 1) return writeError;
    }
    const auto line = entry.serialize();
    if (file.write(line) != line.size() || !file.flush()) return writeError;
    file.close();
    if (!settings.limitsHistory()) return {};
    Scan scan;
    scan.read(settings);
    scan.rewrite();
    return scan.result.error;
}

Result load(const QSet<QUuid>& remove)
{
    if (!QFileInfo::exists(path())) return {};
    Scan scan;
    Guard guard;
    scan.result.error = guard.acquire();
    if (scan.result.error.isEmpty()) {
        scan.read(AppPreferences::load(), remove);
        scan.rewrite();
    }
    return std::move(scan.result);
}

Result saveRetention(const AppPreferences& preferences, const QByteArray& snapshot, int confirmedCount)
{
    Scan scan;
    Guard guard;
    auto& result = scan.result;
    result.error = guard.acquire();
    if (result.error.isEmpty()) scan.read(preferences);
    if (result.error.isEmpty()) {
        if (scan.removed.size() > confirmedCount) result.previewCount = int(scan.removed.size());
        else {
            result.error = preferences.save(snapshot);
            result.preferencesSaved = result.error.isEmpty();
            scan.rewrite();
            if (result.preferencesSaved && !result.error.isEmpty())
                result.error = u"Preferences saved. History cleanup failed. Open History to retry."_s;
        }
    }
    result.entries.clear();
    return std::move(result);
}
}
