#include "historymodel.h"
#include <QClipboard>
#include <QDesktopServices>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QLocale>
#include <QUrl>
#include <QtConcurrentRun>

using namespace Qt::StringLiterals;

namespace {
QByteArray revision()
{
    QByteArray key;
    for (const auto& path : {UploadHistory::path(), AppPreferences::filePath()}) {
        const QFileInfo info(path);
        key += QByteArray::number(info.lastModified().toMSecsSinceEpoch()) + '/' + QByteArray::number(info.size()) + ';';
    }
    return key;
}
}

HistoryModel::Filter::Filter(HistoryModel* source) : history(source)
{
    setDynamicSortFilter(false);
    setSourceModel(source);
    sort(0, Qt::DescendingOrder);
}

bool HistoryModel::Filter::filterAcceptsRow(int row, const QModelIndex&) const
{
    const auto& e = history->m_entries.at(row);
    return !history->m_removed.contains(e.id) && (target.isEmpty() || e.targetId == target)
        && (query.isEmpty() || e.filename.contains(query, Qt::CaseInsensitive)
            || e.targetId.contains(query, Qt::CaseInsensitive) || e.targetName.contains(query, Qt::CaseInsensitive)
            || e.url.contains(query, Qt::CaseInsensitive));
}

bool HistoryModel::Filter::lessThan(const QModelIndex& a, const QModelIndex& b) const
{
    const auto& x = history->m_entries.at(a.row());
    const auto& y = history->m_entries.at(b.row());
    if (column != 2) {
        const auto cmp = column == 0 ? x.filename.compare(y.filename, Qt::CaseInsensitive)
                                     : x.targetName.compare(y.targetName, Qt::CaseInsensitive);
        if (cmp) return cmp < 0;
    }
    return x.timestamp == y.timestamp ? a.row() < b.row() : x.timestamp < y.timestamp;
}

HistoryModel::HistoryModel(QObject* parent) : QAbstractListModel(parent), m_proxy(this) {}

int HistoryModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : total();
}

QHash<int, QByteArray> HistoryModel::roleNames() const
{
    return {{Filename, "filename"}, {Service, "service"}, {Uploaded, "uploaded"}, {Marked, "marked"}};
}

QVariant HistoryModel::data(const QModelIndex& index, int role) const
{
    if (index.row() < 0 || index.row() >= total()) return {};
    const auto& e = m_entries.at(index.row());
    switch (role) {
    case Filename: return e.filename;
    case Service: return e.targetName;
    case Uploaded: return QLocale().toString(e.timestamp.toLocalTime(), QLocale::ShortFormat);
    case Marked: return m_selected.contains(e.id);
    default: return {};
    }
}

const UploadHistory::Entry* HistoryModel::single() const
{
    if (selected() != 1) return nullptr;
    const auto row = m_rows.value(*m_selected.cbegin(), -1);
    return row < 0 ? nullptr : &m_entries.at(row);
}

QVariantMap HistoryModel::detail() const
{
    const auto* e = single();
    if (!e) return {};
    return { {u"id"_s, e->id.toString()}, {u"filename"_s, e->filename}, {u"service"_s, e->targetName},
        {u"targetId"_s, e->targetId}, {u"date"_s, QLocale().toString(e->timestamp.toLocalTime(), QLocale::LongFormat)},
        {u"url"_s, e->url}, {u"thumbnail"_s, e->thumbnailUrl}, {u"hasDeletion"_s, !e->deletionUrl.isEmpty()} };
}

void HistoryModel::refresh() { reload(false); }
void HistoryModel::checkForUpdates()
{
    if (!busy() && revision() != m_revision) refresh();
}
void HistoryModel::save()
{
    if (pending()) reload(true);
}

void HistoryModel::reload(bool saving)
{
    if (busy()) return;
    m_busy = true;
    m_revision = revision();
    emit changed();
    auto* watcher = new QFutureWatcher<UploadHistory::Result>(this);
    connect(watcher, &QFutureWatcher<UploadHistory::Result>::finished, this, [this, watcher, saving]() {
        watcher->deleteLater();
        auto result = watcher->future().takeResult();
        m_busy = false;
        m_recording = AppPreferences::load().historyEnabled;
        m_message = result.error;
        if (!result.error.isEmpty()) {
            emit changed();
            return;
        }
        if (result.malformed)
            m_message = tr("Skipped %1 unreadable history lines. They remain in the file.").arg(result.malformed);
        beginResetModel();
        m_entries = std::move(result.entries);
        m_rows.clear();
        QSet<QString> targets;
        for (int i = 0; i < total(); ++i) {
            const auto& e = m_entries.at(i);
            m_rows.insert(e.id, i);
            targets.insert(e.targetId);
        }
        if (saving) m_removed.clear();
        else m_removed.removeIf([this](const QUuid& id) { return !m_rows.contains(id); });
        if (!targets.contains(m_proxy.target)) m_proxy.target.clear();
        m_targets = targets.values();
        m_targets.sort();
        endResetModel();
        updateFilter();
        if (saving) emit saved();
    });
    watcher->setFuture(QtConcurrent::run(UploadHistory::load, saving ? m_removed : QSet<QUuid>()));
}

void HistoryModel::filter(const QString& text, const QString& target)
{
    m_proxy.query = text.trimmed();
    m_proxy.target = target;
    updateFilter();
}

void HistoryModel::updateFilter()
{
    m_proxy.update();
    m_selected.removeIf([this](const QUuid& id) {
        const auto row = m_rows.value(id, -1);
        return row < 0 || !m_proxy.mapFromSource(index(row)).isValid();
    });
    selectionChanged();
}

void HistoryModel::order(int column, bool descending)
{
    m_proxy.column = column;
    m_proxy.invalidate();
    m_proxy.sort(0, descending ? Qt::DescendingOrder : Qt::AscendingOrder);
}

void HistoryModel::selectionChanged()
{
    if (total()) emit dataChanged(index(0), index(total() - 1), {Marked});
    emit changed();
}

void HistoryModel::select(int row, bool toggle, bool range)
{
    if (row < 0 || row >= m_proxy.rowCount()) return;
    const auto id = m_entries.at(m_proxy.mapToSource(m_proxy.index(row, 0)).row()).id;
    const int anchor = m_proxy.mapFromSource(index(m_rows.value(m_anchor, -1))).row();
    if (!toggle) m_selected.clear();
    if (range && anchor >= 0) {
        for (int i = qMin(anchor, row); i <= qMax(anchor, row); ++i)
            m_selected.insert(m_entries.at(m_proxy.mapToSource(m_proxy.index(i, 0)).row()).id);
    } else {
        m_anchor = id;
        if (m_selected.contains(id)) m_selected.remove(id);
        else m_selected.insert(id);
    }
    selectionChanged();
}

void HistoryModel::selectAll()
{
    m_selected.clear();
    for (int row = 0; row < m_proxy.rowCount(); ++row)
        m_selected.insert(m_entries.at(m_proxy.mapToSource(m_proxy.index(row, 0)).row()).id);
    selectionChanged();
}

void HistoryModel::removeSelected(bool all)
{
    if (busy()) return;
    if (all) {
        for (const auto& e : std::as_const(m_entries)) m_removed.insert(e.id);
    } else m_removed.unite(m_selected);
    m_selected.clear();
    updateFilter();
}

void HistoryModel::discard()
{
    if (busy()) return;
    m_removed.clear();
    updateFilter();
}

void HistoryModel::copy(const QString& kind)
{
    QString text;
    if (kind == u"links") {
        QStringList urls;
        for (int row = 0; row < m_proxy.rowCount(); ++row) {
            const auto& e = m_entries.at(m_proxy.mapToSource(m_proxy.index(row, 0)).row());
            if (m_selected.contains(e.id)) urls << e.url;
        }
        text = AppPreferences::load().clipboardText(urls);
    } else if (const auto* e = single()) {
        if (kind == u"url") text = e->url;
        if (kind == u"thumbnail") text = e->thumbnailUrl;
        if (kind == u"deletion") text = e->deletionUrl;
    }
    if (!text.isEmpty()) QGuiApplication::clipboard()->setText(text);
}

void HistoryModel::open(const QString& kind, const QString& id)
{
    const auto* e = single();
    if (!e || e->id.toString() != id) return;
    const auto url = kind == u"deletion" ? e->deletionUrl : kind == u"thumbnail" ? e->thumbnailUrl : e->url;
    if (!UploadHistory::validLink(url) || !QDesktopServices::openUrl(QUrl(url, QUrl::StrictMode))) {
        m_message = tr("Could not open this link.");
        emit changed();
    }
}
