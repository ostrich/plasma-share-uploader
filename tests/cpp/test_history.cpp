#include "historymodel.h"
#include <QElapsedTimer>
#include <QClipboard>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QTest>
#include <QtConcurrentRun>

using namespace Qt::StringLiterals;
using namespace UploadHistory;

class HistoryTest : public QObject {
    Q_OBJECT

    static Entry sample(int i)
    {
        return { QUuid::createUuid(), QDateTime::currentDateTimeUtc().addSecs(i),
            u"demo"_s, u"Demo"_s, u"file %1.png"_s.arg(i), u"https://example.org/%1"_s.arg(i),
            u"https://example.org/thumb"_s, u"https://example.org/secret"_s };
    }

private slots:
    void init()
    {
        QFile::remove(path());
        QFile::remove(AppPreferences::filePath());
        const auto entry = sample(0);
        QCOMPARE(append(entry), QString());
        QVERIFY(!QFile::exists(path()));
        AppPreferences settings;
        settings.historyEnabled = true;
        settings.historyExcludedTargets = { u"private"_s };
        settings.linkFormat = u"markdown"_s;
        settings.separator = u", "_s;
        QCOMPARE(settings.save({}), QString());
    }

    void roundTrip()
    {
        auto e = sample(1);
        e.targetId = u"private"_s;
        QCOMPARE(append(e), QString());
        QVERIFY(!QFile::exists(path()));
        e.targetId = u"demo"_s;
        e.filename = u"a\nb – 🙂"_s;
        QCOMPARE(append(e), QString());
        QVERIFY(!(QFile::permissions(path()) & (QFile::ReadGroup | QFile::ReadOther | QFile::WriteGroup | QFile::WriteOther)));
        const auto result = load();
        QCOMPARE(result.error, QString());
        QCOMPARE(result.entries.size(), 1);
        QCOMPARE(result.entries.first().serialize(), e.serialize());
        QVERIFY(!validLink(u"file:///etc/passwd"_s));
        QVERIFY(!validLink(u"javascript:example()"_s));
        QVERIFY(!validLink(u"https://"_s));
        QVERIFY(!AppPreferences::fromJson({{u"historyEnabled"_s,true},{u"historyExcludedTargets"_s,1}}).historyEnabled);
    }

    void recovery()
    {
        const auto first = sample(1);
        QCOMPARE(append(first), QString());
        QFile f(path());
        QVERIFY(f.open(QIODevice::Append));
        auto bytes = sample(2).serialize();
        bytes.insert(1, "\"future\":true,");
        f.write(bytes + "{truncated");
        f.close();
        QCOMPARE(append(sample(3)), QString());
        const auto result = load({first.id});
        QCOMPARE(result.error, QString());
        QCOMPARE(result.malformed, 1);
        QCOMPARE(result.entries.size(), 2);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.readAll().startsWith(bytes + "{truncated\n"));
    }

    void unsafeFile()
    {
        const auto other = path() + u".other"_s;
        QFile file(other);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("untouched");
        file.close();
        QVERIFY(QFile::link(other, path()));
        QVERIFY(!append(sample(1)).isEmpty());
        QVERIFY(!load().error.isEmpty());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("untouched"));
    }

    void retention()
    {
        QByteArray snapshot;
        auto settings = AppPreferences::load(&snapshot);
        for (int i : { 1, -172800, 3, 2 }) QCOMPARE(append(sample(i)), QString());
        settings.historyMaxAgeDays = 1;
        settings.historyMaxEntries = 2;
        QCOMPARE(saveRetention(settings, snapshot).previewCount, 2);
        QCOMPARE(load().entries.size(), 4);
        QCOMPARE(append(sample(4)), QString());
        QCOMPARE(saveRetention(settings, snapshot, 2).previewCount, 3);
        QVERIFY(saveRetention(settings, snapshot, 3).preferencesSaved);
        QCOMPARE(load().entries.size(), 2);
        QCOMPARE(append(sample(5)), QString());
        const auto result = load();
        QCOMPARE(result.entries.size(), 2);
        QCOMPARE(result.entries.first().filename, sample(4).filename);
        settings = AppPreferences::load(&snapshot);
        settings.historyEnabled = false;
        QCOMPARE(settings.save(snapshot), QString());
        QCOMPARE(append(sample(6)), QString());
        QCOMPARE(load().entries.size(), 2);
    }

    void concurrentWriters()
    {
        QList<QFuture<QString>> tasks;
        for (int i = 0; i < 4; ++i)
            tasks << QtConcurrent::run([i] { return append(sample(i)); });
        for (auto& task : tasks) QCOMPARE(task.result(), QString());
        QCOMPARE(load().entries.size(), 4);
    }

    void selection()
    {
        for (int i = 0; i < 4; ++i) QCOMPARE(append(sample(i)), QString());
        HistoryModel model;
        model.refresh();
        QTRY_VERIFY(!model.busy());
        model.filter(u"secret"_s, {});
        QCOMPARE(model.view()->rowCount(), 0);
        model.filter(u"DEMO"_s, u"demo"_s);
        model.select(0, false, false);
        QCOMPARE(model.detail().value(u"filename"_s).toString(), sample(3).filename);
        model.copy(u"deletion"_s);
        QCOMPARE(QGuiApplication::clipboard()->text(), sample(3).deletionUrl);
        model.select(2, false, true);
        QCOMPARE(model.selected(), 3);
        model.order(0, false);
        model.copy(u"links"_s);
        QCOMPARE(QGuiApplication::clipboard()->text(),
            AppPreferences::load().clipboardText({sample(1).url, sample(2).url, sample(3).url}));
        model.removeSelected(false);
        QCOMPARE(model.pending(), 3);
        QCOMPARE(load().entries.size(), 4);
        model.discard();
        model.filter(u"file 1"_s, {});
        model.selectAll();
        QCOMPARE(model.selected(), 1);
        model.removeSelected(true);
        QCOMPARE(model.pending(), 4);
        QCOMPARE(append(sample(5)), QString());
        model.save();
        QTRY_VERIFY(!model.busy());
        QCOMPARE(model.pending(), 0);
        QCOMPARE(load().entries.size(), 1);
        QCOMPARE(load().entries.first().filename, sample(5).filename);
    }

    void largeHistory()
    {
        QFile f(path());
        QVERIFY(f.open(QIODevice::WriteOnly));
        for (int i = 0; i < 100000; ++i) QVERIFY(f.write(sample(i).serialize()) > 0);
        f.close();
        HistoryModel model;
        QElapsedTimer timer;
        timer.start();
        model.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!model.busy(), 30000);
        QCOMPARE(model.view()->rowCount(), 100000);
        const auto loaded = timer.restart();
        model.filter(u"file 9876"_s, {});
        QCOMPARE(model.view()->rowCount(), 11);
        qInfo() << "100k load (ms)" << loaded << "filter (ms)" << timer.elapsed();
    }
};

int main(int argc, char** argv)
{
    QTemporaryDir temp;
    if (!temp.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME", temp.filePath(u"config"_s).toUtf8());
    qputenv("XDG_STATE_HOME", temp.filePath(u"state"_s).toUtf8());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    HistoryTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_history.moc"
