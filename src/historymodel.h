#pragma once
#include "uploadhistory.h"
#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <QtQmlIntegration/qqmlintegration.h>

class HistoryModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QAbstractItemModel* view READ view CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(int pending READ pending NOTIFY changed)
    Q_PROPERTY(int selected READ selected NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)
    Q_PROPERTY(QVariantMap detail READ detail NOTIFY changed)
    Q_PROPERTY(QString targetFilter READ targetFilter NOTIFY changed)
    Q_PROPERTY(QStringList targets READ targets NOTIFY changed)
    Q_PROPERTY(bool recording READ recording NOTIFY changed)
public:
    explicit HistoryModel(QObject* parent = nullptr);
    QAbstractItemModel* view() { return &m_proxy; }
    bool busy() const { return m_busy; }
    QString message() const { return m_message; }
    int pending() const { return int(m_removed.size()); }
    int selected() const { return int(m_selected.size()); }
    int total() const { return int(m_entries.size()); }
    bool recording() const { return m_recording; }
    QString targetFilter() const { return m_proxy.target; }
    QStringList targets() const { return m_targets; }
    QVariantMap detail() const;
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void checkForUpdates();
    Q_INVOKABLE void save();
    Q_INVOKABLE void discard();
    Q_INVOKABLE void filter(const QString& text, const QString& target);
    Q_INVOKABLE void order(int column, bool descending);
    Q_INVOKABLE void select(int row, bool toggle, bool range);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void removeSelected(bool all);
    Q_INVOKABLE void copy(const QString& kind);
    Q_INVOKABLE void open(const QString& kind, const QString& id);
signals:
    void changed();
    void saved();

private:
    enum Role { Filename = Qt::UserRole + 1, Service, Uploaded, Marked };
    class Filter final : public QSortFilterProxyModel {
    public:
        explicit Filter(HistoryModel* source);
        void update()
        {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
            beginFilterChange();
            endFilterChange(Direction::Rows);
#else
            invalidateFilter();
#endif
        }
        bool filterAcceptsRow(int row, const QModelIndex&) const override;
        bool lessThan(const QModelIndex& a, const QModelIndex& b) const override;
        HistoryModel* history;
        QString query, target;
        int column = 2;
    };
    void reload(bool saving);
    void updateFilter();
    void selectionChanged();
    const UploadHistory::Entry* single() const;
    QList<UploadHistory::Entry> m_entries;
    QHash<QUuid, int> m_rows;
    QSet<QUuid> m_removed, m_selected;
    QUuid m_anchor;
    QStringList m_targets;
    QString m_message;
    bool m_busy = false, m_recording = false;
    QByteArray m_revision;
    Filter m_proxy;
};
