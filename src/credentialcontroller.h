#pragma once
#include "credentialstore.h"
#include "targetdraft.h"
#include <QPointer>

class DraftWallet final : public CredentialStore {
public:
    explicit DraftWallet(CredentialStore* backend) : store(backend) {}
    void read(const QStringList& keys, QObject* context, ReadCallback callback) override;
    CredentialStore* const store;
    Values changes;
};

class CredentialController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by the target manager")
    Q_PROPERTY(bool inputPending READ inputPending WRITE setInputPending NOTIFY changed)
    Q_PROPERTY(QString pendingSummary READ pendingSummary NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantList bindings READ bindings NOTIFY bindingsChanged)
    Q_PROPERTY(QString suggestedKey READ suggestedKey NOTIFY changed)
public:
    CredentialController(TargetDraft* draft, CredentialStore* store, QObject* parent = nullptr);
    bool inputPending() const { return m_inputPending; }
    void setInputPending(bool pending);
    bool dirty() const { return m_inputPending || !m_wallet.changes.isEmpty(); }
    QString pendingSummary() const;
    CredentialStore* draftWallet() { return &m_wallet; }
    void saveChanges(CredentialStore::SaveFile saveFile, CredentialStore::WriteCallback done);
    Q_INVOKABLE void undoChanges();
    bool busy() const { return m_operation != Operation::Idle; }
    QString message() const { return m_message; }
    QVariantList bindings() const;
    Q_INVOKABLE void setBearer(int index, bool enabled);
    Q_INVOKABLE void useBinding(int index, const QString& key, const QString& secret, const QString& username, bool saveSecret);
    Q_INVOKABLE void addBinding(int mode, int location, const QString& field, const QString& key,
        const QString& secret, const QString& username, bool saveSecret);
    Q_INVOKABLE void unlink(int index);
    QString suggestedKey() const;
    void reset();
    Q_INVOKABLE void check();
    Q_INVOKABLE void remove(const QString& key);
signals:
    void changed();
    void bindingsChanged();
    void resetRequested();
    void clearSecret();
    void prepareSave();
    void linkFinished(bool success);

private:
    struct Binding {
        QStringList path;
        QString key;
        int mode;
        int location;
        bool canUnlink;
        bool operator==(const Binding&) const = default;
        bool authorization() const;
    };
    QList<Binding> m_bindings;
    void refreshBindings();
    bool writable();
    void apply(const QStringList& path, const QString& reference, int mode, const QString& key,
        const QString& secret, const QString& username, bool saveSecret);
    TargetDraft* m_draft;
    DraftWallet m_wallet;
    QString m_message;
    bool m_inputPending = false;
    enum class Operation { Idle, Checking, Binding, Saving };
    Operation m_operation = Operation::Idle;
    QPointer<QObject> m_context;
    quint64 begin(Operation operation);
    bool current(quint64 generation) const { return generation == m_generation; }
    bool finish(quint64 generation);
    quint64 m_generation = 0;
};
