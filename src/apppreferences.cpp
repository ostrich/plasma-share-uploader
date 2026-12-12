#include "apppreferences.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>

namespace {
using namespace Qt::StringLiterals;
QString selectionPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation)
        + u"/plasma-share-uploader/last-target"_s;
}

bool writeFile(const QString& path, const QByteArray& data)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}
}

QString AppPreferences::filePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + u"/plasma-share-uploader/settings.json"_s;
}

AppPreferences AppPreferences::load(QByteArray* snapshot, QString* error)
{
    if (snapshot) snapshot->clear();
    if (error) error->clear();
    QFile file(filePath());
    if (!file.exists()) return {};
    if (file.open(QIODevice::ReadOnly) && file.size() <= 1024 * 1024) {
        const auto bytes = file.readAll();
        const auto doc = QJsonDocument::fromJson(bytes);
        if (doc.isObject() && file.error() == QFile::NoError) {
            if (snapshot) *snapshot = bytes;
            return fromJson(doc.object());
        }
    }
    if (error) *error = u"Cannot read preferences. Check %1 and reopen Preferences."_s.arg(file.fileName());
    // A broken preferences file must not turn on incidental network requests.
    AppPreferences fallback;
    fallback.fetchFavicons = fallback.fetchRemoteIcons = false;
    return fallback;
}

AppPreferences AppPreferences::fromJson(const QJsonObject& object)
{
    AppPreferences p;
    p.fetchFavicons = object.value(u"fetchFavicons").toBool(p.fetchFavicons);
    p.fetchRemoteIcons = object.value(u"fetchRemoteIcons").toBool(p.fetchRemoteIcons);
    p.rememberLast = object.value(u"rememberLast").toBool(p.rememberLast);
    p.preferredTarget = object.value(u"preferredTarget").toString();
    p.copyLinks = object.value(u"copyLinks").toBool(p.copyLinks);
    p.copyPartial = object.value(u"copyPartial").toBool(p.copyPartial);
    const auto format = object.value(u"linkFormat").toString();
    if (format == u"markdown" || format == u"bbcode" || format == u"html") p.linkFormat = format;
    const auto separator = object.value(u"separator").toString();
    if (separator == u" " || separator == u", " || separator == u"\n\n") p.separator = separator;
    p.notifySuccess = object.value(u"notifySuccess").toBool(p.notifySuccess);
    p.notifyFailure = object.value(u"notifyFailure").toBool(p.notifyFailure);
    p.notifyPartial = object.value(u"notifyPartial").toBool(p.notifyPartial);
    const auto seconds = object.value(u"timeoutSeconds").toInt();
    if (seconds >= 1 && seconds <= 3600) p.timeoutSeconds = seconds;
    p.stopOnFailure = object.value(u"stopOnFailure").toBool(p.stopOnFailure);
    p.historyEnabled = object.value(u"historyEnabled").toBool();
    const auto age = object.value(u"historyMaxAgeDays").toInt();
    const auto count = object.value(u"historyMaxEntries").toInt();
    if (age > 0 && age <= 36500) p.historyMaxAgeDays = age;
    if (count > 0 && count <= 1000000) p.historyMaxEntries = count;
    const auto excluded = object.value(u"historyExcludedTargets");
    if (!excluded.isUndefined() && !excluded.isArray()) p.historyEnabled = false;
    for (const auto& id : excluded.toArray()) {
        if (!id.isString()) p.historyEnabled = false;
        else p.historyExcludedTargets.append(id.toString());
    }
    return p;
}

QJsonObject AppPreferences::toJson() const
{
    return { { u"fetchFavicons"_s, fetchFavicons }, { u"fetchRemoteIcons"_s, fetchRemoteIcons },
        { u"rememberLast"_s, rememberLast }, { u"preferredTarget"_s, preferredTarget },
        { u"copyLinks"_s, copyLinks }, { u"copyPartial"_s, copyPartial },
        { u"linkFormat"_s, linkFormat }, { u"separator"_s, separator },
        { u"notifySuccess"_s, notifySuccess }, { u"notifyFailure"_s, notifyFailure },
        { u"notifyPartial"_s, notifyPartial }, { u"timeoutSeconds"_s, timeoutSeconds },
        { u"stopOnFailure"_s, stopOnFailure }, { u"historyEnabled"_s, historyEnabled },
        { u"historyMaxAgeDays"_s, historyMaxAgeDays }, { u"historyMaxEntries"_s, historyMaxEntries },
        { u"historyExcludedTargets"_s, QJsonArray::fromStringList(historyExcludedTargets) } };
}

QString AppPreferences::save(const QByteArray& snapshot) const
{
    const auto path = filePath();
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return u"Cannot create the preferences directory."_s;
    QLockFile lock(path + u".lock"_s);
    if (!lock.tryLock(0)) return u"Preferences are being saved elsewhere. Try again."_s;
    QByteArray current;
    QString error;
    load(&current, &error);
    if (!error.isEmpty()) return error;
    if (current != snapshot) return u"Preferences changed on disk. Reopen Preferences before saving."_s;
    auto object = QJsonDocument::fromJson(current).object();
    const auto fields = toJson();
    for (auto it = fields.begin(); it != fields.end(); ++it) object.insert(it.key(), it.value());
    if (!writeFile(path, QJsonDocument(object).toJson())) return u"Could not save preferences to %1."_s.arg(path);
    if (!rememberLast && QFile::exists(selectionPath())) QFile::remove(selectionPath());
    return {};
}

QString AppPreferences::clipboardText(const QStringList& urls) const
{
    QStringList links;
    for (auto url : urls) {
        if (linkFormat == u"markdown") {
            url.replace(u'<', u"%3C"_s).replace(u'>', u"%3E"_s);
            links << u"[Link](<"_s + url + u">)"_s;
        } else if (linkFormat == u"bbcode") {
            url.replace(u'[', u"%5B"_s).replace(u']', u"%5D"_s);
            links << u"[url]"_s + url + u"[/url]"_s;
        } else if (linkFormat == u"html") {
            links << u"<a href=\""_s + url.toHtmlEscaped() + u"\">Link</a>"_s;
        } else links << url;
    }
    return links.join(separator);
}

int AppPreferences::initialIndex(const QStringList& ids) const
{
    if (ids.isEmpty()) return -1;
    if (rememberLast) {
        QFile file(selectionPath());
        if (file.open(QIODevice::ReadOnly)) {
            const auto index = ids.indexOf(QString::fromUtf8(file.read(4096)));
            if (index >= 0) return int(index);
        }
    }
    return qMax(0, int(ids.indexOf(preferredTarget)));
}

void AppPreferences::remember(const QString& id) const
{
    if (!rememberLast || id.isEmpty()) return;
    const auto path = selectionPath();
    if (QDir().mkpath(QFileInfo(path).absolutePath())) writeFile(path, id.toUtf8());
}
