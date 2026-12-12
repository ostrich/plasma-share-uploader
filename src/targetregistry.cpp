#include "targetregistry.h"

#include "targetconfigparser.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QMap>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
void appendRegistryDiagnostic(QList<TargetDiagnostic> &diagnostics,
                              const QString &filePath,
                              const QString &jsonPath,
                              const QString &code,
                              const QString &message)
{
    diagnostics.append(TargetDiagnostic{TargetDiagnosticSeverity::Error, filePath, jsonPath, code, message});
}

bool initializeActiveTargets(const QString &bundledPath, const QString &activePath,
                             QList<TargetDiagnostic> &diagnostics)
{
    const QFileInfo activeInfo(activePath);
    // An existing directory, even an empty one, is the user's complete selection.
    // Also leave invalid paths untouched so the loader can diagnose them.
    if (activeInfo.exists() || activeInfo.isSymLink()) {
        return true;
    }

    const QDir bundledDir(bundledPath);
    if (!bundledDir.exists() || !bundledDir.isReadable()) {
        appendRegistryDiagnostic(diagnostics, bundledPath, {}, QStringLiteral("directory.unavailable"),
                                 QStringLiteral("Cannot read bundled presets to initialize upload targets"));
        return false;
    }

    const QString parentPath = activeInfo.absolutePath();
    if (!QDir().mkpath(parentPath)) {
        appendRegistryDiagnostic(diagnostics, parentPath, {}, QStringLiteral("directory.create_failed"),
                                 QStringLiteral("Failed to create upload configuration directory"));
        return false;
    }

    // Publish all default links together; failed initialization can be retried.
    QTemporaryDir pending(QDir(parentPath).filePath(QStringLiteral(".targets-XXXXXX")));
    if (!pending.isValid()) {
        appendRegistryDiagnostic(diagnostics, activePath, {}, QStringLiteral("directory.create_failed"),
                                 QStringLiteral("Failed to prepare upload targets directory"));
        return false;
    }
    const auto presets = bundledDir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QFileInfo &preset : presets) {
        if (!QFile::link(preset.absoluteFilePath(), pending.filePath(preset.fileName()))) {
            appendRegistryDiagnostic(diagnostics, preset.absoluteFilePath(), {}, QStringLiteral("preset.link_failed"),
                                     QStringLiteral("Failed to enable bundled preset"));
            return false;
        }
    }

    if (!QDir().rename(pending.path(), activeInfo.absoluteFilePath())) {
        // Another host application may have initialized the directory first.
        if (QFileInfo(activePath).isDir()) {
            return true;
        }
        appendRegistryDiagnostic(diagnostics, activePath, {}, QStringLiteral("directory.create_failed"),
                                 QStringLiteral("Failed to create upload targets directory"));
        return false;
    }
    pending.setAutoRemove(false);
    return true;
}

}

TargetRegistry::File TargetRegistry::inspect(const QString& path, ParsedTargetConfig* parsed)
{
    File file;
    file.path = path;
    const QFileInfo info(path);
    file.link = info.readSymLink().toUtf8();
    file.readError = readFile(path, file.bytes);
    if (!file.readError.isEmpty()) {
        const bool unavailable = !info.isFile();
        appendRegistryDiagnostic(file.diagnostics, path, {},
            unavailable ? QStringLiteral("file.unavailable") : QStringLiteral("file.open_failed"), file.readError);
    } else {
        TargetConfigParser::parseBytes(file.bytes, parsed, file.diagnostics, &file.object);
        for (auto& diagnostic : file.diagnostics) diagnostic.filePath = path;
    }
    return file;
}

QString TargetRegistry::readFile(const QString &path, QByteArray &bytes)
{
    bytes.clear();
    const QFileInfo source(path);
    if (!source.isFile())
        return source.isSymLink() ? QStringLiteral("Target link does not point to an existing file")
                                  : QStringLiteral("Target must be an existing regular file.");
    // Recheck the opened descriptor. A replaced symlink must never block the UI on a FIFO.
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return QStringLiteral("Cannot open target file.");
    struct stat info {};
    QFile file;
    if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode)
        || !file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return QStringLiteral("Cannot open a regular target file.");
    }
    if (info.st_size < 0 || info.st_size > maxTargetBytes) return QStringLiteral("Target exceeds 4 MiB.");
    // Read one byte past the reported size to detect concurrent growth.
    const auto data = file.read(info.st_size + 1);
    if (file.error() != QFileDevice::NoError) return file.errorString();
    if (data.size() != info.st_size) return QStringLiteral("Target changed while being read. Reload it.");
    bytes = data;
    return {};
}

TargetRegistry::TargetRegistry(QString bundledPath, QString activePath)
    : m_bundledPath(std::move(bundledPath))
    , m_activePath(std::move(activePath))
{
}

std::optional<TargetDiagnostic> TargetRegistry::ActiveIds::conflict(const QString& id, const QString& path) const
{
    const auto owner = paths.value(id);
    if (owner.isEmpty() || owner == path) return std::nullopt;
    return TargetDiagnostic { TargetDiagnosticSeverity::Error, path, QStringLiteral("/id"),
        QStringLiteral("target.duplicate_id"),
        QStringLiteral("Target '%1' is already defined by %2").arg(id, QFileInfo(owner).fileName()) };
}

TargetRegistry::LoadResult TargetRegistry::loadTargets(QList<File>* files) const
{
    LoadResult result;
    const QString activePath = activeTargetsPath();
    if (!initializeActiveTargets(bundledTargetsPath(), activePath, result.diagnostics)) {
        return result;
    }
    const QDir activeDir(activePath);
    if (!activeDir.exists() || !activeDir.isReadable()) {
        appendRegistryDiagnostic(result.diagnostics, activePath, {}, QStringLiteral("directory.unavailable"),
                                 QStringLiteral("Cannot read active upload targets directory"));
        return result;
    }

    QMap<QString, TargetDefinition> targets;
    // System includes broken symlinks so they produce a diagnostic instead of disappearing.
    const auto entries = activeDir.entryInfoList({QStringLiteral("*.json")}, QDir::Files | QDir::System, QDir::Name);
    for (const QFileInfo &entry : entries) {
        if (!entry.isDir()) {
            TargetDefinition definition;
            auto file = inspect(entry.absoluteFilePath(), &definition.target);
            if (file.diagnostics.isEmpty()) {
                const auto id = definition.id();
                if (auto issue = result.activeIds.conflict(id, file.path)) {
                    file.diagnostics.append(*issue);
                } else {
                    result.activeIds.paths.insert(id, file.path);
                    targets.insert(id, definition);
                }
            }
            result.diagnostics += file.diagnostics;
            if (files) files->append(std::move(file));
        }
    }
    result.targets = targets.values();
    return result;
}

QString TargetRegistry::bundledTargetsPath() const
{
    if (!m_bundledPath.isEmpty()) {
        return m_bundledPath;
    }

#ifdef PLASMA_SHARE_UPLOADER_DEV_TARGETS_PATH
    const QString devPath = QStringLiteral(PLASMA_SHARE_UPLOADER_DEV_TARGETS_PATH);
    if (QDir(devPath).exists()) {
        return devPath;
    }
#endif

    return QStringLiteral(PLASMA_SHARE_UPLOADER_SYSTEM_TARGETS_PATH);
}

QString TargetRegistry::activeTargetsPath() const
{
    return m_activePath.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/plasma-share-uploader/targets")
        : m_activePath;
}
