#pragma once
#include "credentialcontroller.h"
#include "targetlistmodel.h"
#include "testcontroller.h"
#include <QFileSystemWatcher>
#include <functional>

class TargetManagerController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created by the configuration application")
    Q_PROPERTY(TargetDraft* draft READ draft CONSTANT)
    Q_PROPERTY(TargetListModel* targets READ targets CONSTANT)
    Q_PROPERTY(CredentialController* credentials READ credentials CONSTANT)
    Q_PROPERTY(TestController* test READ test CONSTANT)
    Q_PROPERTY(int selectedIndex READ selectedIndex NOTIFY selectedIndexChanged)
    Q_PROPERTY(QString diagnosticNotice READ diagnosticNotice NOTIFY changed)
    Q_PROPERTY(QString selectedPath READ selectedPath NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool saving READ saving NOTIFY changed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    Q_PROPERTY(bool hasEntry READ hasEntry NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantList issues READ issues NOTIFY changed)
    Q_PROPERTY(QString diagnosticText READ diagnosticText NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantMap actions READ actions NOTIFY changed)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY filterChanged)
    Q_PROPERTY(int filterKind READ filterKind WRITE setFilterKind NOTIFY filterChanged)
public:
    explicit TargetManagerController(
        QString bundled = { }, QString active = { }, QObject* parent = nullptr, CredentialStore* store = nullptr);
    TargetDraft* draft() { return &m_draft; }
    TargetListModel* targets() { return &m_targets; }
    CredentialController* credentials() { return &m_credentials; }
    TestController* test() { return &m_test; }
    int selectedIndex() const { return m_targets.indexOfPath(m_entry.path); }
    QString diagnosticNotice() const { return m_notice; }
    QString selectedPath() const { return m_entry.path; }
    QString title() const;
    QString state() const;
    bool saving() const { return m_saving; }
    bool dirty() const { return m_editState == EditState::Dirty || m_change != Change::None || m_credentials.dirty(); }
    bool hasEntry() const { return !m_entry.path.isEmpty(); }
    QString status() const;
    QString diagnosticText() const;
    QVariantList issues() const;
    Q_INVOKABLE void activateIssue(int index);
    QString message() const { return m_message; }
    QVariantMap actions() const;
    QString search() const { return m_search; }
    void setSearch(const QString& text);
    int filterKind() const { return m_filter; }
    void setFilterKind(int kind);
    Q_INVOKABLE void request(const QString& action, const QString& argument = { });
    Q_INVOKABLE void resolveDraft(const QString& choice);
    Q_INVOKABLE void confirm(bool accepted);
    Q_INVOKABLE bool save();
    Q_INVOKABLE QVariantMap openPreferences();
    Q_INVOKABLE void savePreferences(const QVariantMap& values, bool clearIcons, int confirmedCount);
    Q_INVOKABLE void openHistory();
    Q_INVOKABLE QString linkPreview(const QVariantMap& values) const;
    Q_INVOKABLE void importFile(const QUrl& url);
    Q_INVOKABLE void cancelExport();
    Q_INVOKABLE void acceptExport(const QString& text);
    Q_INVOKABLE void exportFile(const QUrl& url);
signals:
    void selectedIndexChanged();
    void changed();
    void filterChanged();
    void error(const QString& text);
    void discardRequested();
    void confirmationRequested(const QString& title, const QString& text);
    void fileDialogRequested(const QString& kind, const QString& name);
    void exportReviewRequested(const QString& text, const QStringList& replaced);
    void showTab(int index);
    void focusIssue(int tab, const QStringList &path);
    void closeReady();
    void preferencesFinished(const QString& error, int previewCount);

private:
    void guard(std::function<void()> next);
    void refresh(const QString& select = { });
    void load(const TargetFileStore::Entry& entry);
    void newTarget();
    void duplicate();
    bool saveThen(std::function<void()> next);
    QString saveFiles(QString& destination);
    void finishSave(const QString& error, const QString& destination, std::function<void()> next);
    void customize();
    void reviewExport();
    QStringList diagnostics() const;
    TargetFileStore m_store;
    TargetDraft m_draft;
    TargetListModel m_targets;
    CredentialController m_credentials;
    TestController m_test;
    QFileSystemWatcher m_watcher;
    QList<TargetFileStore::Entry> m_entries;
    TargetFileStore::Entry m_entry;
    QString m_search, m_notice, m_message;
    enum class ExportPhase { Idle, Reviewing, ChoosingDestination };
    ExportPhase m_exportPhase = ExportPhase::Idle;
    QByteArray m_export;
    QByteArray m_preferencesSnapshot;
    int m_filter = 0;
    // Editing and modal action resolution are independent state machines.
    enum class Change { None, Toggle, Delete, Restore };
    Change m_change = Change::None;
    bool m_saving = false;
    QString m_saveDestination;
    enum class EditState { Loading, Clean, Dirty };
    enum class PendingAction { None, ResolveDraft, Confirm };
    EditState m_editState = EditState::Clean;
    PendingAction m_pendingAction = PendingAction::None;
    bool m_customizing = false, m_diskChanged = false;
    // Populated exactly while awaiting the matching dialog response.
    std::function<void()> m_continuation;
};
