#include "targetuploader_utils.h"
#include "targetmanagercontroller.h"
#include "apppreferences.h"
#include "uploadhistory.h"
#include <QtConcurrentRun>
#include <QFutureWatcher>
#include <QProcess>
#include <QCoreApplication>
#include "targeticonprovider.h"
#include "jsonutils.h"
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>

TargetManagerController::TargetManagerController(
    QString bundled, QString active, QObject* parent, CredentialStore* store)
    : QObject(parent)
    , m_store(std::move(bundled), std::move(active))
    , m_draft(this)
    , m_targets(this)
    , m_credentials(&m_draft, store ? store : new CredentialStore(this), this)
    , m_test(&m_draft, m_credentials.draftWallet(), this)
    , m_watcher(this)
{
    connect(this, &TargetManagerController::changed, this, &TargetManagerController::selectedIndexChanged);
    connect(&m_targets, &QAbstractItemModel::modelReset, this, &TargetManagerController::selectedIndexChanged);
    connect(&m_draft, &TargetDraft::edited, this, [this]() {
        if (m_editState != EditState::Loading) {
            m_editState = EditState::Dirty;
            emit changed();
        }
    });
    connect(&m_draft, &TargetDraft::problemsChanged, this, [this]() {
        if (m_editState != EditState::Loading)
            emit changed();
    });
    connect(&m_credentials, &CredentialController::changed, this, &TargetManagerController::changed);
    connect(&m_test, &TestController::busyChanged, this, &TargetManagerController::changed);
    auto diskChange = [this]() {
        m_diskChanged = hasEntry() && m_entry.revision != TargetFileStore::revision(m_entry.path);
        m_test.setConflict(m_diskChanged);
        emit changed();
    };
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, diskChange);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, diskChange);
    refresh();
}
QString TargetManagerController::title() const
{
    if (!hasEntry())
        return tr("Add an upload target");
    return TargetListModel::displayName(m_draft.document(), m_entry.path)
        + (dirty() ? QStringLiteral(" *") : QString { });
}
QString TargetManagerController::state() const
{
    if (m_change == Change::Delete) return tr("Will be deleted on Save");
    if (m_change == Change::Restore) return tr("Will revert to the preset on Save");
    if (m_change == Change::Toggle)
        return m_entry.kind == TargetFileStore::Kind::Active ? tr("Will be disabled on Save") : tr("Will be enabled on Save");
    if (hasEntry() && selectedIndex() < 0)
        return m_entry.revision.isEmpty() ? tr("Unsaved disabled draft")
                                         : tr("Outside current filter · %1").arg(TargetListModel::kindName(m_entry));
    return hasEntry() ? TargetListModel::kindName(m_entry) : tr("Choose Add Target to get started.");
}
QList<TargetDiagnostic> TargetManagerController::diagnostics() const
{
    if (!hasEntry()) return {};
    const auto& stored = m_entry.diagnostics;
    if (!stored.isEmpty() && (stored.first().code == u"file.unavailable" || stored.first().code == u"file.open_failed"))
        return stored;
    auto result = m_draft.diagnostics();
    const auto id = m_draft.parsed().core.id;
    const bool active = m_entry.kind == TargetFileStore::Kind::Active;
    const bool enabling = !active && m_change == Change::Toggle;
    if (active || enabling) {
        if (const auto issue = m_activeIds.conflict(id, m_entry.path)) result.append(*issue);
    }
    if (m_diskChanged)
        result.prepend({ TargetDiagnosticSeverity::Error, {}, {}, QStringLiteral("file.changed"),
            tr("This file changed on disk. Reload before saving. Your edits will not overwrite it.") });
    return result;
}
QString TargetManagerController::diagnosticText() const
{
    auto details = TargetDiagnostic::messages(diagnostics());
    if (!m_notice.isEmpty())
        details.prepend(m_notice);
    return details.join(QStringLiteral("\n\n"));
}
QString TargetManagerController::status() const
{
    if (!hasEntry())
        return tr("Enable a preset, import JSON, or create a custom target.");
    if (m_diskChanged)
        return tr("File changed on disk. Reload before saving or testing.");
    const auto errors = diagnostics();
    if (std::any_of(errors.cbegin(), errors.cend(), [](const auto& d) { return d.code == u"format.truncated"; }))
        return tr("Needs attention: more than 200 issues");
    if (!errors.isEmpty())
        return errors.size() == 1 ? tr("Needs attention: 1 issue")
                                  : tr("Needs attention: %1 issues").arg(errors.size());
    return m_notice.isEmpty() ? tr("Configuration valid. Check upload compatibility in Test.") : m_notice;
}
QVariantMap TargetManagerController::actions() const
{
    using Kind = TargetFileStore::Kind;
    const bool selected = hasEntry() && !m_test.busy() && !m_saving;
    const bool destructive = m_change == Change::Delete || m_change == Change::Restore;
    const bool toggling = m_change == Change::Toggle;
    const bool canToggle = hasEntry()
        && m_entry.presetStatus == TargetFileStore::Entry::PresetStatus::Available;
    const bool isTemplate = m_entry.kind == Kind::Template;
    const bool canCustomize = hasEntry() && (m_entry.kind == Kind::Preset || (m_entry.linked && !m_customizing));
    const bool canDelete = m_entry.editable() && !m_entry.revision.isEmpty() && m_store.linkedPresetPath(m_entry).isEmpty();
    const bool canRestore = canDelete && m_entry.kind == Kind::Active && !m_entry.linked
        && QFileInfo::exists(m_store.bundledPath() + QLatin1Char('/') + QFileInfo(m_entry.path).fileName());
    return { { QStringLiteral("showToggle"), canToggle },
        { QStringLiteral("showDelete"), canDelete },
        { QStringLiteral("showRestore"), canRestore },
        { QStringLiteral("showCustomize"), canCustomize },
        { QStringLiteral("showDuplicate"), hasEntry() && m_entry.editable() },
        { QStringLiteral("save"), selected && !m_diskChanged && dirty() && !m_credentials.busy() },
        { QStringLiteral("saveText"), tr("Save") },
        { QStringLiteral("toggle"), selected && canToggle && !destructive },
        { QStringLiteral("toggleText"),
            toggling ? tr("Undo") : m_entry.kind == Kind::Active ? tr("Disable") : isTemplate ? tr("Set up copy") : tr("Enable") },
        { QStringLiteral("customize"), selected && canCustomize && !destructive && !toggling },
        { QStringLiteral("customizeText"), m_entry.editable() ? tr("Customize") : tr("Set up copy") },
        { QStringLiteral("duplicate"), selected && !destructive }, { QStringLiteral("export"), selected },
        { QStringLiteral("delete"), selected && !destructive && canDelete },
        { QStringLiteral("restore"), selected && !destructive && canRestore },
        { QStringLiteral("open"), selected && m_entry.editable() && !m_entry.linked && !m_entry.revision.isEmpty() } };
}
void TargetManagerController::setSearch(const QString& text)
{
    if (m_search == text)
        return;
    m_search = text;
    m_targets.filter(m_search, m_filter);
    emit filterChanged();
    emit changed();
}
void TargetManagerController::setFilterKind(int kind)
{
    if (kind < 0 || kind > 5 || m_filter == kind)
        return;
    m_filter = kind;
    m_targets.filter(m_search, m_filter);
    emit filterChanged();
    emit changed();
}
void TargetManagerController::refresh(const QString& select)
{
    QStringList problems;
    m_entries = m_store.entries(&problems, &m_activeIds);
    m_targets.setEntries(m_entries);
    int selected = -1;
    for (int i = 0; i < m_entries.size(); ++i)
        if (m_entries.at(i).path == select) {
            selected = i;
            break;
        }
    if (selected >= 0 && m_targets.indexOfPath(select) < 0) {
        setFilterKind(5);
        if (m_targets.indexOfPath(select) < 0)
            setSearch({ });
    }
    if (selected < 0 && m_targets.rowCount() > 0) {
        const auto first = m_targets.data(m_targets.index(0), TargetListModel::PathRole).toString();
        for (int i = 0; i < m_entries.size(); ++i)
            if (m_entries.at(i).path == first) {
                selected = i;
                break;
            }
    }
    load(selected < 0 ? TargetFileStore::Entry { } : m_entries.at(selected));
    if (problems.isEmpty()) {
        m_message = tr("Targets reload on the next share.");
    } else {
        qsizetype affectedTargets = 0;
        for (const auto& entry : m_entries) {
            if (entry.kind == TargetFileStore::Kind::Active && !entry.diagnostics.isEmpty())
                ++affectedTargets;
        }
        const auto issues
            = problems.size() == 1 ? tr("1 configuration issue") : tr("%1 configuration issues").arg(problems.size());
        if (affectedTargets == 0) {
            m_message = issues;
        } else {
            const auto targets = affectedTargets == 1 ? tr("1 target") : tr("%1 targets").arg(affectedTargets);
            m_message
                = tr("%1 across %2", "Configuration issue count across affected target count").arg(issues, targets);
        }
    }
    emit changed();
}
void TargetManagerController::load(const TargetFileStore::Entry& entry)
{
    cancelExport();
    m_editState = EditState::Loading;
    m_change = Change::None;
    const bool switchTarget = entry.path != m_entry.path || entry.revision.isEmpty()
        || (entry.revision != m_entry.revision && entry.bytes != m_draft.bytes());
    m_entry = entry;
    m_customizing = false;
    m_diskChanged = hasEntry() && entry.revision != TargetFileStore::revision(entry.path);
    m_notice.clear();
    m_draft.setEditable(hasEntry() && entry.editable() && !entry.linked);
    m_draft.load(hasEntry() ? entry.bytes : QByteArray("{}"));
    m_credentials.reset();
    m_test.reset(switchTarget);
    m_test.setConflict(m_diskChanged);
    if (!m_watcher.files().isEmpty())
        m_watcher.removePaths(m_watcher.files());
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    if (hasEntry()) {
        if (QFileInfo::exists(entry.path))
            m_watcher.addPath(entry.path);
        if (QFileInfo(QFileInfo(entry.path).absolutePath()).isDir())
            m_watcher.addPath(QFileInfo(entry.path).absolutePath());
    }
    m_editState = EditState::Clean;
    emit changed();
    if (hasEntry() && !m_draft.hasObject())
        emit showTab(5);
}
void TargetManagerController::guard(std::function<void()> next)
{
    if (m_test.busy()) {
        emit error(tr("Cancel the running test before switching targets or closing."));
        return;
    }
    if (m_pendingAction != PendingAction::None)
        return;
    if (!dirty()) {
        next();
        return;
    }
    m_pendingAction = PendingAction::ResolveDraft;
    m_continuation = std::move(next);
    emit discardRequested();
}
void TargetManagerController::resolveDraft(const QString& choice)
{
    if (m_pendingAction != PendingAction::ResolveDraft)
        return;
    auto next = std::move(m_continuation);
    m_continuation = { };
    m_pendingAction = PendingAction::None;
    if (choice == QLatin1StringView("cancel"))
        return;
    if (choice == QLatin1StringView("save")) {
        saveThen(std::move(next));
        return;
    } else if (choice == QLatin1StringView("discard"))
        load(m_entry);
    else
        return;
    next();
}
void TargetManagerController::confirm(bool accepted)
{
    if (m_pendingAction != PendingAction::Confirm) return;
    auto action = std::move(m_continuation);
    m_continuation = { };
    m_pendingAction = PendingAction::None;
    if (accepted && action)
        action();
}
bool TargetManagerController::save()
{
    return saveThen({});
}

bool TargetManagerController::saveThen(std::function<void()> next)
{
    if (m_saving || m_pendingAction != PendingAction::None || !hasEntry()) return false;
    if (m_test.busy() || m_credentials.busy()) {
        emit error(tr("Wait for the test or credential check to finish before saving."));
        return false;
    }
    if (m_diskChanged || TargetFileStore::revision(m_entry.path) != m_entry.revision) {
        emit error(tr("The target changed outside this editor. Reload it before saving."));
        return false;
    }
    if (m_credentials.inputPending()) {
        emit m_credentials.prepareSave();
        if (m_credentials.busy()) {
            m_saving = true;
            emit changed();
            connect(&m_credentials, &CredentialController::linkFinished, this, [this, next](bool ok) {
                m_saving = false;
                emit changed();
                if (ok) saveThen(next);
                else {
                    emit showTab(2);
                    emit error(m_credentials.message());
                }
            }, Qt::SingleShotConnection);
            return true;
        }
        if (m_credentials.inputPending()) {
            emit showTab(2);
            emit error(m_credentials.message().isEmpty() ? tr("Finish the credential entry before saving.") : m_credentials.message());
            return false;
        }
    }
    const bool active = (m_entry.kind == TargetFileStore::Kind::Active) != (m_change == Change::Toggle);
    if (m_editState == EditState::Dirty && ((active && !m_draft.problems().isEmpty()) || m_draft.hasFormErrors())) {
        emit error(m_draft.problems().join(QLatin1Char('\n')));
        return false;
    }
    if (!m_credentials.dirty()) {
        QString destination;
        const auto result = saveFiles(destination);
        finishSave(result, destination, std::move(next));
        return result.isEmpty();
    }
    // All Save entry points use the same confirmation and completion path.
    // Keep the current target alive until KWallet and the file operation finish.
    const auto revision = m_draft.revision();
    m_pendingAction = PendingAction::Confirm;
    m_continuation = [this, revision, next = std::move(next)]() {
        m_saving = true;
        emit changed();
        m_credentials.saveChanges([this, revision]() {
            if (m_draft.revision() != revision) return tr("The draft changed during Save. Try again.");
            return saveFiles(m_saveDestination);
        }, [this, next](const QString& error) {
            finishSave(error, m_saveDestination, next);
        });
    };
    emit confirmationRequested(tr("Save credential changes?"),
        tr("These changes affect every target using the same wallet names.\n\n%1").arg(m_credentials.pendingSummary()));
    return true;
}

QString TargetManagerController::saveFiles(QString& destination)
{
    using Kind = TargetFileStore::Kind;
    destination = m_entry.path;
    if (m_change == Change::Delete) {
        destination.clear();
        return m_store.remove(m_entry);
    }
    if (m_change == Change::Restore) return m_store.restorePreset(m_entry);
    if (m_change == Change::Toggle) {
        const bool disabling = m_entry.kind == Kind::Active;
        destination = m_store.activePath() + (disabling ? QStringLiteral("/disabled/") : QStringLiteral("/"))
            + QFileInfo(m_entry.path).fileName();
        if (m_entry.kind == Kind::Preset) return m_store.enablePreset(m_entry.path);
        if (m_editState == EditState::Dirty)
            return m_store.save(destination, m_draft.bytes(), {}, disabling,
                m_entry.revision.isEmpty() ? nullptr : &m_entry);
        const auto preset = m_store.linkedPresetPath(m_entry);
        if (!preset.isEmpty()) destination = preset;
        return m_store.setEnabled(m_entry, !disabling);
    }
    if (m_editState != EditState::Dirty)
        return TargetFileStore::revision(m_entry.path) == m_entry.revision ? QString() : tr("Target changed on disk.");
    if (!m_entry.editable() || !m_draft.editable()) return tr("This target is read-only.");
    return m_store.save(m_entry.path, m_draft.bytes(), m_entry.revision, m_entry.kind == Kind::Disabled);
}

void TargetManagerController::finishSave(const QString& errorText, const QString& destination, std::function<void()> next)
{
    m_saving = false;
    if (!errorText.isEmpty()) {
        emit changed();
        emit error(errorText);
        return;
    }
    refresh(destination);
    m_message = tr("Changes saved.");
    emit changed();
    if (next) next();
}

void TargetManagerController::request(const QString& action, const QString& argument)
{
    if (m_saving || m_pendingAction != PendingAction::None || m_exportPhase != ExportPhase::Idle)
        return;
    if (action == QLatin1StringView("select")) {
        if (argument == m_entry.path)
            return;
        guard([this, argument]() {
            for (const auto& entry : m_entries)
                if (entry.path == argument) {
                    if (entry.revision != TargetFileStore::revision(argument))
                        refresh(argument);
                    else
                        load(entry);
                    return;
                }
        });
    } else if (action == QLatin1StringView("close"))
        guard([this]() { emit closeReady(); });
    else if (action == QLatin1StringView("discard") && dirty() && !m_test.busy()) {
        m_pendingAction = PendingAction::Confirm;
        m_continuation = [this]() { refresh(m_entry.path); };
        emit confirmationRequested(tr("Discard changes?"), tr("Discard all unsaved target and credential changes?"));
    } else if (action == QLatin1StringView("reload"))
        guard([this]() { refresh(m_entry.path); });
    else if (action == QLatin1StringView("new"))
        guard([this]() { newTarget(); });
    else if (action == QLatin1StringView("import"))
        guard([this]() {
            if (hasEntry() && m_entry.revision.isEmpty())
                load({ });
            emit fileDialogRequested(QStringLiteral("import"), { });
        });
    else if (action == QLatin1StringView("folder"))
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_store.activePath()));
    else if (action == QLatin1StringView("presets"))
        guard([this]() {
            setSearch({ });
            setFilterKind(3);
            refresh();
        });
    else if (!actions().value(action).toBool())
        return;
    else if (action == QLatin1StringView("save"))
        save();
    else if (action == QLatin1StringView("customize"))
        customize();
    else if (action == QLatin1StringView("duplicate"))
        guard([this]() { duplicate(); });
    else if (action == QLatin1StringView("toggle")) {
        if (m_entry.kind == TargetFileStore::Kind::Template)
            guard([this]() { duplicate(); });
        else {
            m_change = m_change == Change::Toggle ? Change::None : Change::Toggle;
            emit changed();
        }
    }
    else if (action == QLatin1StringView("open"))
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_entry.path));
    else if (action == QLatin1StringView("export"))
        reviewExport();
    else if (action == QLatin1StringView("delete") || action == QLatin1StringView("restore"))
        guard([this, action]() {
            if (!actions().value(action).toBool()) return;
            m_pendingAction = PendingAction::Confirm;
            m_continuation = [this, action]() {
                m_change = action == QLatin1StringView("delete") ? Change::Delete : Change::Restore;
                m_draft.setEditable(false);
                emit changed();
            };
            emit confirmationRequested(
                action == QLatin1StringView("delete") ? tr("Delete target") : tr("Restore packaged preset"),
                action == QLatin1StringView("delete") ? tr("Delete this target entry on Save? Use Disable to retain a custom "
                                                           "target. Stored credentials are retained.")
                                                      : tr("Replace this custom definition with a link to the packaged "
                                                           "preset on Save? Its custom settings will be discarded."));
        });
}
void TargetManagerController::newTarget()
{
    const auto id = m_store.uniqueId(QStringLiteral("new_target"));
    TargetFileStore::Entry entry;
    entry.kind = TargetFileStore::Kind::Disabled;
    entry.path = m_store.activePath() + QStringLiteral("/disabled/") + id + QStringLiteral(".json");
    entry.object = { { QStringLiteral("schemaVersion"), 1 }, { QStringLiteral("id"), id },
        { QStringLiteral("displayName"), tr("New target") },
        { QStringLiteral("description"), tr("Custom upload target") },
        { QStringLiteral("icon"), QStringLiteral("document-send") },
        { QStringLiteral("request"),
            QJsonObject { { QStringLiteral("url"), QStringLiteral("https://example.invalid/upload") },
                { QStringLiteral("method"), QStringLiteral("POST") },
                { QStringLiteral("body"),
                    QJsonObject { { QStringLiteral("type"), QStringLiteral("multipart") },
                        { QStringLiteral("fileField"), QStringLiteral("file") },
                        { QStringLiteral("fields"), QJsonObject { } } } } } },
        { QStringLiteral("response"),
            QJsonObject {
                { QStringLiteral("url"), QJsonObject { { QStringLiteral("type"), QStringLiteral("text_url") } } } } } };
    entry.bytes = QJsonDocument(entry.object).toJson();
    load(entry);
    m_editState = EditState::Dirty;
    emit changed();
    emit showTab(0);
}
void TargetManagerController::duplicate()
{
    if (!m_draft.hasObject())
        return;
    auto object = m_draft.document();
    const auto id = m_store.uniqueId(object.value(QStringLiteral("id")).toString());
    object.insert(QStringLiteral("id"), id);
    object.insert(
        QStringLiteral("displayName"), object.value(QStringLiteral("displayName")).toString() + tr(" (copy)"));
    TargetFileStore::Entry entry;
    entry.kind = TargetFileStore::Kind::Disabled;
    entry.path = m_store.activePath() + QStringLiteral("/disabled/") + id + QStringLiteral(".json");
    entry.object = object;
    entry.bytes = QJsonDocument(object).toJson();
    load(entry);
    m_editState = EditState::Dirty;
    m_message = tr("Independent disabled draft. Credential references remain shared until changed.");
    emit changed();
}
void TargetManagerController::customize()
{
    if (!m_entry.editable()) {
        guard([this]() { duplicate(); });
        return;
    }
    if (!m_entry.linked)
        return;
    m_customizing = true;
    m_editState = EditState::Dirty;
    m_draft.setEditable(true);
    m_notice
        = tr("Save will replace this link with an independent custom copy. The packaged file will stay untouched.");
    emit changed();
}
void TargetManagerController::importFile(const QUrl& url)
{
    if (!url.isLocalFile() || m_saving || m_test.busy())
        return;
    const auto path = url.toLocalFile();
    TargetFileStore::Entry entry;
    entry.kind = TargetFileStore::Kind::Disabled;
    const auto errorText = TargetRegistry::readFile(path, entry.bytes);
    if (!errorText.isEmpty()) {
        emit error(errorText);
        return;
    }
    entry.object = QJsonDocument::fromJson(entry.bytes).object();
    const auto id
        = m_store.uniqueId(entry.object.value(QStringLiteral("id")).toString(QFileInfo(path).completeBaseName()));
    if (!entry.object.isEmpty()) {
        entry.object.insert(QStringLiteral("id"), id);
        entry.bytes = QJsonDocument(entry.object).toJson();
    }
    entry.path = m_store.activePath() + QStringLiteral("/disabled/") + id + QStringLiteral(".json");
    load(entry);
    m_editState = EditState::Dirty;
    m_notice = tr("Imported as a disabled draft. Review the JSON, credentials, and preprocessing commands before "
                  "enabling or testing it.");
    emit changed();
    emit showTab(5);
}
void TargetManagerController::reviewExport()
{
    if (!m_draft.hasObject()) {
        emit error(tr("Repair the JSON object before exporting."));
        return;
    }
    if (m_draft.hasFormErrors()) {
        emit error(m_draft.problems().join(QLatin1Char('\n')));
        return;
    }
    QStringList replaced;
    const auto object = TargetFileStore::portable(m_draft.document(), &replaced);
    m_exportPhase = ExportPhase::Reviewing;
    emit exportReviewRequested(
        ConfigJson::text(object), replaced);
}
void TargetManagerController::acceptExport(const QString& text)
{
    if (m_exportPhase != ExportPhase::Reviewing) return;
    const auto document = QJsonDocument::fromJson(text.toUtf8());
    if (!document.isObject()) {
        cancelExport();
        emit error(tr("The export must contain a JSON object."));
        return;
    }
    m_export = text.toUtf8();
    m_exportPhase = ExportPhase::ChoosingDestination;
    auto folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (!QFileInfo(folder).isDir())
        folder = QDir::homePath();
    const auto name = QFileInfo(document.object().value(QStringLiteral("id")).toString()).fileName();
    emit fileDialogRequested(QStringLiteral("export"),
        QUrl::fromLocalFile(QDir(folder).filePath(name + QStringLiteral(".json"))).toString());
}
void TargetManagerController::exportFile(const QUrl& url)
{
    if (m_exportPhase != ExportPhase::ChoosingDestination) return;
    const auto bytes = m_export;
    cancelExport();
    if (!url.isLocalFile() || bytes.isEmpty())
        return;
    const auto path = url.toLocalFile();
    const auto parent = QFileInfo(QFileInfo(path).absolutePath()).canonicalFilePath();
    const auto absolute = QDir(parent).filePath(QFileInfo(path).fileName());
    const auto active = QFileInfo(m_store.activePath()).canonicalFilePath();
    const auto bundled = QFileInfo(m_store.bundledPath()).canonicalFilePath();
    if (parent.isEmpty() || QFileInfo(path).isSymLink()
        || (!active.isEmpty() && absolute.startsWith(active + QLatin1Char('/')))
        || (!bundled.isEmpty() && absolute.startsWith(bundled + QLatin1Char('/')))) {
        emit error(tr("Export to a separate regular file. Use Save to update a configured target."));
        return;
    }
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit())
        emit error(tr("Could not write export."));
    else {
        m_message = tr("Target exported.");
        emit changed();
    }
}

void TargetManagerController::cancelExport()
{
    m_export.clear();
    m_exportPhase = ExportPhase::Idle;
}

QVariantList TargetManagerController::issues() const
{
    QVariantList result;
    using namespace Qt::StringLiterals;
    for (const auto& issue : diagnostics()) {
        QStringList path;
        if (issue.jsonPath.startsWith(QLatin1Char('/'))) {
            path = issue.jsonPath.mid(1).split(QLatin1Char('/'));
            for (auto& part : path) part = TargetUploaderUtils::decodeJsonPointerToken(part);
        }
        const auto section = path.value(0);
        int tab = 5;
        if (section == u"request") tab = 1;
        else if (section == u"response") tab = 3;
        else if (section == u"preUpload") tab = 4;
        else if (!section.isEmpty() && section != u"schemaVersion") tab = 0;
        result.append(QVariantMap { { u"message"_s, issue.message }, { u"pointer"_s, issue.jsonPath },
            { u"code"_s, issue.code }, { u"path"_s, path }, { u"tab"_s, tab },
            { u"cursor"_s, issue.cursor }, { u"actionable"_s, !path.isEmpty() || issue.code == u"file.invalid_json_object" } });
    }
    return result;
}

QVariantMap TargetManagerController::openPreferences()
{
    using namespace Qt::StringLiterals;
    QString error;
    const auto settings = AppPreferences::load(&m_preferencesSnapshot, &error);
    QStringList ids { QString() };
    QStringList labels { tr("None") };
    for (const auto& entry : m_entries) {
        if (entry.kind != TargetFileStore::Kind::Active || !entry.diagnostics.isEmpty()) continue;
        const auto id = entry.object.value(u"id").toString();
        if (ids.contains(id)) continue;
        ids << id;
        labels << tr("%1 (%2)").arg(TargetListModel::displayName(entry.object, entry.path), id);
    }
    if (!ids.contains(settings.preferredTarget)) {
        ids << settings.preferredTarget;
        labels << tr("%1 (unavailable)").arg(settings.preferredTarget);
    }
    QVariantList targets;
    QSet<QString> known;
    for (const auto& entry : m_entries) {
        const auto id = entry.object.value(u"id").toString();
        if (id.isEmpty() || known.contains(id) || entry.kind == TargetFileStore::Kind::Template) continue;
        known.insert(id);
        targets << QVariantMap { { u"id"_s, id }, { u"name"_s, TargetListModel::displayName(entry.object, entry.path) } };
    }
    for (const auto& id : settings.historyExcludedTargets)
        if (!known.contains(id))
            targets << QVariantMap { { u"id"_s, id }, { u"name"_s, tr("Unavailable") } };
    return { { u"historyTargets"_s, targets }, { u"values"_s, settings.toJson().toVariantMap() }, { u"defaults"_s, AppPreferences().toJson().toVariantMap() },
        { u"ids"_s, ids }, { u"labels"_s, labels }, { u"error"_s, error } };
}

void TargetManagerController::openHistory()
{
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), { QStringLiteral("--history") }))
        emit error(tr("Could not open upload history."));
}

void TargetManagerController::savePreferences(const QVariantMap& values, bool clearIcons, int confirmedCount)
{
    const auto object = QJsonObject::fromVariantMap(values);
    const auto settings = AppPreferences::fromJson(object);
    if (settings.toJson() != object) {
        emit preferencesFinished(tr("Check the preference values before saving."), 0);
        return;
    }
    auto* task = new QFutureWatcher<UploadHistory::Result>(this);
    connect(task, &QFutureWatcher<UploadHistory::Result>::finished, this, [this, task]() {
        task->deleteLater();
        const auto result = task->result();
        if (result.preferencesSaved) {
            AppPreferences::load(&m_preferencesSnapshot);
            m_message = tr("Preferences saved. Changes take effect on the next share.");
            emit changed();
        }
        emit preferencesFinished(result.error, result.previewCount);
    });
    task->setFuture(QtConcurrent::run([snapshot = m_preferencesSnapshot, settings, clearIcons, confirmedCount]() {
        const auto previous = AppPreferences::fromJson(QJsonDocument::fromJson(snapshot).object());
        UploadHistory::Result result;
        if (settings.historyMaxAgeDays != previous.historyMaxAgeDays
            || settings.historyMaxEntries != previous.historyMaxEntries)
            result = UploadHistory::saveRetention(settings, snapshot, confirmedCount);
        else {
            result.error = settings.save(snapshot);
            result.preferencesSaved = result.error.isEmpty();
        }
        if (result.preferencesSaved && clearIcons && !TargetIconProvider::clearCache())
            result.error = tr("Preferences saved, but some cached icons could not be removed.");
        return result;
    }));
}

QString TargetManagerController::linkPreview(const QVariantMap& values) const
{
    return AppPreferences::fromJson(QJsonObject::fromVariantMap(values)).clipboardText(
        { QStringLiteral("https://example.org/one"), QStringLiteral("https://example.org/two") });
}
