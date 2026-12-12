#include "targetmanagercontroller.h"
#include "jsonutils.h"
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

TargetManagerController::TargetManagerController(
    QString bundled, QString active, QObject* parent, CredentialStore* store)
    : QObject(parent)
    , m_store(std::move(bundled), std::move(active))
    , m_draft(this)
    , m_targets(this)
    , m_credentialStore(store ? store : new CredentialStore(this))
    , m_credentials(&m_draft, m_credentialStore, this)
    , m_test(&m_draft, m_credentialStore, this)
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
    if (hasEntry() && selectedIndex() < 0)
        return m_entry.revision.isEmpty() ? tr("Unsaved disabled draft")
                                         : tr("Outside current filter · %1").arg(TargetListModel::kindName(m_entry));
    return hasEntry() ? TargetListModel::kindName(m_entry) : tr("Choose Add Target to get started.");
}
QStringList TargetManagerController::diagnostics() const
{
    auto problems = hasEntry() ? m_draft.problems() : QStringList { };
    if (!dirty())
        problems += m_entry.problems;
    if (m_diskChanged)
        problems.prepend(tr("This file changed on disk. Reload before saving; unsaved changes will not overwrite it."));
    problems.removeDuplicates();
    return problems;
}
QString TargetManagerController::diagnosticText() const
{
    auto details = diagnostics();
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
    if (!errors.isEmpty())
        return errors.size() == 1 ? tr("Needs attention: 1 issue")
                                  : tr("Needs attention: %1 issues").arg(errors.size());
    return m_notice.isEmpty() ? tr("Configuration valid. Check upload compatibility in Test.") : m_notice;
}
QVariantMap TargetManagerController::actions() const
{
    using Kind = TargetFileStore::Kind;
    const bool selected = hasEntry() && !m_test.busy();
    const bool canToggle = hasEntry() && !m_entry.revision.isEmpty()
        && m_entry.presetStatus == TargetFileStore::Entry::PresetStatus::Available;
    const bool isTemplate = m_entry.kind == Kind::Template;
    const bool canCustomize = hasEntry() && (m_entry.kind == Kind::Preset || (m_entry.linked && !m_customizing));
    return { { QStringLiteral("showToggle"), canToggle },
        { QStringLiteral("showCustomize"), canCustomize },
        { QStringLiteral("showDuplicate"), hasEntry() && m_entry.editable() },
        { QStringLiteral("save"), selected && !m_diskChanged && dirty() && m_entry.editable() },
        { QStringLiteral("saveText"), m_entry.kind == Kind::Disabled ? tr("Save disabled draft") : tr("Save") },
        { QStringLiteral("toggle"), selected && canToggle },
        { QStringLiteral("toggleText"),
            m_entry.kind == Kind::Active ? tr("Disable") : isTemplate ? tr("Set up copy") : tr("Enable") },
        { QStringLiteral("customize"), selected && canCustomize },
        { QStringLiteral("customizeText"), m_entry.editable() ? tr("Customize") : tr("Set up copy") },
        { QStringLiteral("duplicate"), selected }, { QStringLiteral("export"), selected },
        { QStringLiteral("delete"), selected && m_entry.editable() && !m_entry.revision.isEmpty() },
        { QStringLiteral("restore"),
            selected && m_entry.kind == Kind::Active && !m_entry.linked
                && QFileInfo::exists(m_store.bundledPath() + QLatin1Char('/') + QFileInfo(m_entry.path).fileName()) },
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
    m_entries = m_store.entries(&problems);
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
            if (entry.kind == TargetFileStore::Kind::Active && !entry.problems.isEmpty())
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
        if (!save())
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
    if (m_test.busy()) {
        emit error(tr("Cancel the running test before saving."));
        return false;
    }
    if (!hasEntry() || !m_entry.editable() || !m_draft.editable())
        return false;
    const auto problems = m_draft.problems();
    if ((m_entry.kind == TargetFileStore::Kind::Active && !problems.isEmpty()) || m_draft.hasFormErrors()) {
        emit error(problems.join(QLatin1Char('\n')));
        return false;
    }
    const auto result = m_store.save(
        m_entry.path, m_draft.bytes(), m_entry.revision, m_entry.kind == TargetFileStore::Kind::Disabled);
    if (!result.isEmpty()) {
        emit error(result);
        return false;
    }
    const auto path = m_entry.path;
    m_editState = EditState::Clean;
    refresh(path);
    m_message = tr("Target saved.");
    emit changed();
    return true;
}
void TargetManagerController::request(const QString& action, const QString& argument)
{
    if (m_pendingAction != PendingAction::None || m_exportPhase != ExportPhase::Idle)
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
    else if (action == QLatin1StringView("reload"))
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
    else if (action == QLatin1StringView("toggle"))
        guard([this]() { toggle(); });
    else if (action == QLatin1StringView("open"))
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_entry.path));
    else if (action == QLatin1StringView("export"))
        reviewExport();
    else if (action == QLatin1StringView("delete") || action == QLatin1StringView("restore"))
        guard([this, action]() {
            const auto entry = m_entry;
            m_pendingAction = PendingAction::Confirm;
            m_continuation = [this, entry, action]() {
                const auto result
                    = action == QLatin1StringView("delete") ? m_store.remove(entry) : m_store.restorePreset(entry);
                if (!result.isEmpty())
                    emit error(result);
                else
                    refresh(action == QLatin1StringView("restore") ? entry.path : QString { });
            };
            emit confirmationRequested(
                action == QLatin1StringView("delete") ? tr("Delete target") : tr("Restore packaged preset"),
                action == QLatin1StringView("delete") ? tr("Delete this target entry? Use Disable to retain a custom "
                                                           "target. Stored credentials are retained.")
                                                      : tr("Replace this custom definition with a link to the packaged "
                                                           "preset? Its custom settings will be discarded."));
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
void TargetManagerController::toggle()
{
    QString result;
    const auto link = QFileInfo(m_entry.path).symLinkTarget();
    if (m_entry.kind == TargetFileStore::Kind::Preset)
        result = m_store.enablePreset(m_entry.path);
    else if (m_entry.kind == TargetFileStore::Kind::Template) {
        duplicate();
        return;
    } else
        result = m_store.setEnabled(m_entry, m_entry.kind != TargetFileStore::Kind::Active);
    if (!result.isEmpty())
        emit error(result);
    else {
        const bool disabling = m_entry.kind == TargetFileStore::Kind::Active;
        const auto name = TargetListModel::displayName(m_entry.object, m_entry.path);
        const auto file = QFileInfo(m_entry.path).fileName();
        auto destination = m_store.activePath() + (disabling ? QStringLiteral("/disabled/") : QStringLiteral("/")) + file;
        if (disabling && m_entry.linked && QFileInfo(link).absolutePath() == m_store.bundledPath())
            destination = link;
        refresh(destination);
        m_message = disabling ? tr("Disabled %1.").arg(name) : tr("Enabled %1.").arg(name);
        emit changed();
    }
}
void TargetManagerController::importFile(const QUrl& url)
{
    if (!url.isLocalFile() || m_test.busy())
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
    for (const auto &message : diagnostics()) {
        QStringList path;
        if (message.startsWith(QLatin1Char('/')))
            path = message.section(QStringLiteral(": "), 0, 0).mid(1).split(QLatin1Char('/'));
        int tab = 5;
        if (!path.isEmpty()) {
            const auto section = path.first();
            if (section == QLatin1StringView("request")) tab = 1;
            else if (section == QLatin1StringView("response")) tab = 3;
            else if (section == QLatin1StringView("preUpload")) tab = 4;
            else if (section != QLatin1StringView("schemaVersion")) tab = 0;
        }
        result.append(QVariantMap{{QStringLiteral("message"), message},
                                  {QStringLiteral("path"), path}, {QStringLiteral("tab"), tab}});
    }
    return result;
}
void TargetManagerController::activateIssue(int index)
{
    const auto list = issues();
    if (index < 0 || index >= list.size()) return;
    const auto issue = list.at(index).toMap();
    emit focusIssue(issue.value(QStringLiteral("tab")).toInt(), issue.value(QStringLiteral("path")).toStringList());
}
