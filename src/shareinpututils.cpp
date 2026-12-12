#include "shareinpututils.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonValue>
#include <QUrl>

namespace {
void appendLocalFilePath(QStringList &paths, const QString &urlText)
{
    if (urlText.isEmpty()) {
        return;
    }

    // Purpose supplies serialized URLs or absolute paths. User-input parsing
    // trims legitimate whitespace and can select a different file.
    const QUrl url = QDir::isAbsolutePath(urlText) ? QUrl::fromLocalFile(urlText) : QUrl(urlText);
    if (!url.isLocalFile()) {
        return;
    }

    const QString path = url.toLocalFile();
    QFileInfo info(path);
    if (info.exists() && info.isFile()) {
        paths.append(info.absoluteFilePath());
    }
}
}

QStringList collectSharedFilePaths(const QJsonObject &data, bool *incomplete)
{
    if (incomplete) *incomplete = false;
    QStringList paths;

    const QJsonValue urlsValue = data.value(QStringLiteral("urls"));
    if (urlsValue.isArray()) {
        const QJsonArray urlsArray = urlsValue.toArray();
        for (const QJsonValue &value : urlsArray) {
            appendLocalFilePath(paths, value.toString());
        }
        if (!paths.isEmpty() && paths.size() != urlsArray.size()) {
            if (incomplete) *incomplete = true;
            return {};
        }
    }

    if (!paths.isEmpty()) {
        return paths;
    }

    appendLocalFilePath(paths, data.value(QStringLiteral("url")).toString());
    return paths;
}
