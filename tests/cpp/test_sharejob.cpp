#include "memorycredentials.h"
#include "uploadhistory.h"
#include "sharejob.h"

#include <KJob>
#include <QClipboard>
#include <QApplication>
#include <QTimer>
#include <QStandardPaths>
#include "targetpickerdialog.h"
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include "httpcaptureserver.h"
#include "testutils.h"

class ShareJobTest final : public QObject {
    Q_OBJECT

private slots:
    void globalPreferences();
    void invalidConfigurationStopsBeforeCredentials();
    void preferencesAffectBatch();
    void cancelledBatchHistory();
    void preferenceTimeout();
    void noLocalFilesFails();
    void preservesExactNamesAndRejectsPartialSelection();
    void redirectDoesNotPublishRequestCredentials();
    void limitsBatchDiagnostics();
    void rejectsOversizedResponses();
    void stagingCanBeCancelled();
    void uploadsMultipleFilesSequentiallyAndUpdatesClipboard();
    void uploadsExposeVariantUrlsAndResponseMetadata();
    void stagesInputFilesBeforeUpload();
    void preUploadTransformsUploadedBodyWithoutMutatingSource();
    void preUploadFailureStopsBeforeAnyUpload();
    void failedBatchPreservesCompletedLinks();
    void interruptedResponseFailsJob();
    void destroyingActiveUploadRemovesStagedFiles();
    void preprocessingKeepsEventLoopResponsive();
    void destroyingPreprocessingRemovesAllCopies();
    void pickerCancellationFinishesAfterStartReturns();
};

void ShareJobTest::globalPreferences()
{
    using namespace Qt::StringLiterals;
    const auto cleanup = qScopeGuard([] { QFile::remove(AppPreferences::filePath()); });
    QByteArray snapshot;
    auto p = AppPreferences::load(&snapshot);
    QVERIFY(snapshot.isEmpty());
    QCOMPARE(p.timeoutSeconds, 30);
    QVERIFY(p.copyLinks && p.copyPartial && p.stopOnFailure);
    QVERIFY(p.notifySuccess && p.notifyFailure && p.notifyPartial);
    QCOMPARE(p.initialIndex({}), -1);
    p.linkFormat = u"html"_s;
    QCOMPARE(p.clipboardText({ u"https://example.org/?x=1&y=2"_s }),
        u"<a href=\"https://example.org/?x=1&amp;y=2\">Link</a>"_s);
    p.linkFormat = u"bbcode"_s;
    QCOMPARE(p.clipboardText({ u"https://example.org/a[b]"_s }), u"[url]https://example.org/a%5Bb%5D[/url]"_s);
    p.rememberLast = true;
    p.preferredTarget = u"second"_s;
    p.timeoutSeconds = 45;
    p.notifySuccess = p.notifyFailure = p.notifyPartial = false;
    QCOMPARE(p.save(snapshot), QString());
    QVERIFY(!AppPreferences().save(snapshot).isEmpty());
    const auto loaded = AppPreferences::load(&snapshot);
    QCOMPARE(loaded.toJson(), p.toJson());
    const QStringList ids { u"first"_s, u"second"_s, u"last"_s };
    QCOMPARE(loaded.initialIndex(ids), 1);
    loaded.remember(u"last"_s);
    QCOMPARE(AppPreferences::load().initialIndex(ids), 2);
    QCOMPARE(loaded.initialIndex(ids.mid(0, 2)), 1);
    QCOMPARE(loaded.initialIndex({ u"first"_s }), 0);
    p.rememberLast = false;
    QCOMPARE(p.save(snapshot), QString());
    QCOMPARE(loaded.initialIndex(ids), 1);
    QCOMPARE(AppPreferences::fromJson({ { u"timeoutSeconds"_s, -1 } }).timeoutSeconds, 30);
    QFile file(AppPreferences::filePath());
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("{broken");
    file.close();
    QString error;
    const auto invalid = AppPreferences::load(&snapshot, &error);
    QVERIFY(!error.isEmpty());
    QVERIFY(!invalid.fetchFavicons && !invalid.fetchRemoteIcons);
    QVERIFY(!p.save(snapshot).isEmpty());
}

void ShareJobTest::invalidConfigurationStopsBeforeCredentials()
{
    using namespace Qt::StringLiterals;
    QTemporaryDir dir;
    const auto input = writeTempFile(dir, u"input.txt"_s, "body");
    auto config = rawTarget(QUrl(u"relative"_s));
    auto request = config.value(u"request").toObject();
    request.insert(u"headers"_s, QJsonObject{{u"Token"_s, u"${WALLET:never}"_s}});
    config.insert(u"request"_s, request);
    MemoryCredentials credentials;
    ShareJob job(QJsonDocument(config).toJson(), nullptr, &credentials);
    job.setAutoDelete(false);
    job.setData({{u"url"_s, QUrl::fromLocalFile(input).toString()}});
    QSignalSpy finished(&job, &KJob::result);
    job.start();
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(job.error());
    QCOMPARE(credentials.reads, 0);
    QVERIFY(job.errorText().contains(u"/request/url"));
}

void ShareJobTest::preferencesAffectBatch()
{
    using namespace Qt::StringLiterals;
    const auto cleanup = qScopeGuard([] { QFile::remove(AppPreferences::filePath()); });
    QTemporaryDir dir;
    QJsonArray inputs;
    for (int i = 0; i < 3; ++i)
        inputs.append(QUrl::fromLocalFile(writeTempFile(dir, QString::number(i), QByteArray::number(i))).toString());
    for (int mode = 0; mode < 4; ++mode) {
        HttpCaptureServer server;
        QVERIFY(server.start());
        server.enqueueResponse({ 200, "OK", "text/plain", {}, "https://files.example/a" });
        server.enqueueResponse({ 500, "Error", "text/plain", {}, "error" });
        server.enqueueResponse({ 200, "OK", "text/plain", {}, "https://files.example/c" });
        ShareJob job(QJsonDocument(rawTarget(server.url())).toJson());
        job.setAutoDelete(false);
        job.setData({ { u"urls"_s, inputs } });
        QByteArray snapshot;
        auto p = AppPreferences::load(&snapshot);
        QFile::remove(UploadHistory::path());
        p.historyEnabled = mode != 0;
        p.historyExcludedTargets.clear();
        if (mode == 1) p.historyExcludedTargets << rawTarget(server.url()).value(u"id").toString();
        p.copyLinks = mode != 1;
        p.copyPartial = mode != 2;
        p.stopOnFailure = mode == 3;
        p.notifyPartial = false;
        p.separator = u", "_s;
        p.linkFormat = u"markdown"_s;
        QCOMPARE(p.save(snapshot), QString());
        QGuiApplication::clipboard()->setText(u"unchanged"_s);
        QSignalSpy finished(&job, &KJob::result);
        job.start();
        QTRY_COMPARE(finished.count(), 1);
        QVERIFY(job.error());
        QCOMPARE(server.requests().size(), mode == 3 ? 2 : 3);
        const auto result = job.output().value(u"urls"_s).toArray();
        QCOMPARE(result.first().toString(), u"https://files.example/a"_s);
        QCOMPARE(result.size(), mode == 3 ? 1 : 2);
        const auto history = UploadHistory::load();
        QCOMPARE(history.error, QString());
        QCOMPARE(history.entries.size(), mode < 2 ? 0 : result.size());
        if (mode >= 2) {
            QCOMPARE(history.entries.first().filename, u"0"_s);
            QCOMPARE(history.entries.last().url, result.last().toString());
        }
        if (mode != 3) QCOMPARE(result.last().toString(), u"https://files.example/c"_s);
        QCOMPARE(job.errorText().contains(u"copied to clipboard"_s), mode == 0 || mode == 3);
        QCOMPARE(QGuiApplication::clipboard()->text(),
            mode == 0 ? u"[Link](<https://files.example/a>), [Link](<https://files.example/c>)"_s
            : mode == 3 ? u"[Link](<https://files.example/a>)"_s : u"unchanged"_s);
    }
}

void ShareJobTest::cancelledBatchHistory()
{
    using namespace Qt::StringLiterals;
    const auto cleanup = qScopeGuard([] {
        QFile::remove(AppPreferences::filePath());
        QFile::remove(UploadHistory::path());
    });
    QFile::remove(UploadHistory::path());
    AppPreferences settings;
    settings.historyEnabled = true;
    QCOMPARE(settings.save({}), QString());
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({ 200, "OK", "text/plain", {}, "https://example.org/one" });
    server.enqueueResponse({ 200, "OK", "text/plain", {}, "https://example.org/two" });
    QTemporaryDir dir;
    QJsonArray inputs;
    for (const auto& name : { u"one.txt"_s, u"two.txt"_s })
        inputs.append(QUrl::fromLocalFile(writeTempFile(dir, name, "body")).toString());
    ShareJob job(QJsonDocument(rawTarget(server.url())).toJson());
    job.setAutoDelete(false);
    job.setData({ { u"urls"_s, inputs } });
    connect(&server, &HttpCaptureServer::requestCaptured, &job, [&] {
        if (server.requests().size() == 2) QVERIFY(job.kill(KJob::EmitResult));
    });
    QSignalSpy finished(&job, &KJob::result);
    job.start();
    QTRY_COMPARE(finished.count(), 1);
    QCOMPARE(job.error(), int(KJob::KilledJobError));
    const auto entries = UploadHistory::load().entries;
    QCOMPARE(entries.size(), 1);
    QCOMPARE(entries.first().filename, u"one.txt"_s);
}

void ShareJobTest::preferenceTimeout()
{
    const auto cleanup = qScopeGuard([] { QFile::remove(AppPreferences::filePath()); });
    QTcpServer stalled;
    QVERIFY(stalled.listen(QHostAddress::LocalHost, 0));
    AppPreferences p;
    p.timeoutSeconds = 1;
    p.notifyFailure = false;
    QCOMPARE(p.save({}), QString());
    QTemporaryDir dir;
    const auto path = writeTempFile(dir, QStringLiteral("test.txt"), "body");
    ShareJob job(QJsonDocument(rawTarget(QUrl(QStringLiteral("http://127.0.0.1:%1/upload").arg(stalled.serverPort())))).toJson());
    job.setAutoDelete(false);
    job.setData({ { QStringLiteral("url"), QUrl::fromLocalFile(path).toString() } });
    QSignalSpy finished(&job, &KJob::result);
    job.start();
    QTRY_VERIFY(stalled.hasPendingConnections());
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000);
    QVERIFY(job.error());
}

void ShareJobTest::preservesExactNamesAndRejectsPartialSelection()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    QTemporaryDir dir;
    writeTempFile(dir, QStringLiteral("sample"), "wrong");
    const auto path = writeTempFile(dir, QStringLiteral("sample "), "right");
    for (bool mixed : {true, false}) {
        QJsonArray urls { QUrl::fromLocalFile(path).toString() };
        if (mixed) urls.append(QStringLiteral("https://example.invalid/remote"));
        else server.enqueueResponse({200, "OK", "text/plain", {}, "https://files.example/shared"});
        ShareJob job(QJsonDocument(rawTarget(server.url())).toJson());
        job.setAutoDelete(false);
        job.setData({{QStringLiteral("urls"), urls}, {QStringLiteral("url"), path}});
        QSignalSpy done(&job, &KJob::result);
        job.start();
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(job.error() != 0, mixed);
        QCOMPARE(server.requests().size(), mixed ? 0 : 1);
    }
    QCOMPARE(server.requests().first().body, QByteArray("right"));
}

void ShareJobTest::redirectDoesNotPublishRequestCredentials()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({200, "OK", "text/plain", {}, {}});
    QTemporaryDir dir;
    const auto path = writeTempFile(dir, QStringLiteral("input"), "body");
    auto config = rawTarget(server.url(QStringLiteral("/upload")));
    auto request = config.value(QStringLiteral("request")).toObject();
    request.insert(QStringLiteral("query"), QJsonObject{{QStringLiteral("token"), QStringLiteral("private-value")}});
    config.insert(QStringLiteral("request"), request);
    config.insert(QStringLiteral("response"), QJsonObject{{QStringLiteral("url"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("redirect_url")}}}});
    QApplication::clipboard()->setText(QStringLiteral("unchanged"));
    ShareJob job(QJsonDocument(config).toJson());
    job.setAutoDelete(false);
    job.setData({{QStringLiteral("url"), path}});
    QSignalSpy done(&job, &KJob::result);
    job.start();
    QTRY_COMPARE(done.size(), 1);
    QCOMPARE(server.requests().size(), 1);
    QVERIFY(job.error());
    QVERIFY(!QJsonDocument(job.output()).toJson().contains("private-value"));
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("unchanged"));
}

void ShareJobTest::limitsBatchDiagnostics()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    QTemporaryDir dir;
    const auto path = writeTempFile(dir, QStringLiteral("input"), "body");
    auto config = rawTarget(server.url());
    config.insert(QStringLiteral("response"), QJsonObject{{QStringLiteral("url"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("header")}, {QStringLiteral("name"), QStringLiteral("X-Link")}}}});
    QJsonArray files;
    for (int i = 0; i < 5; ++i) {
        files.append(path);
        server.enqueueResponse({200, "OK", "text/plain", {{"X-Link", "https://files.example/" + QByteArray::number(i)}},
            QByteArray(900 * 1024, 'x')});
    }
    ShareJob job(QJsonDocument(config).toJson());
    job.setAutoDelete(false);
    job.setData({{QStringLiteral("urls"), files}});
    QSignalSpy done(&job, &KJob::result);
    job.start();
    QTRY_COMPARE(done.size(), 1);
    QCOMPARE(job.error(), 0);
    QCOMPARE(job.output().value(QStringLiteral("urls")).toArray().size(), 5);
    const auto results = job.output().value(QStringLiteral("results")).toArray();
    const auto last = results.last().toObject().value(QStringLiteral("response")).toObject();
    QCOMPARE(last.value(QStringLiteral("statusCode")).toInt(), 200);
    QVERIFY(last.value(QStringLiteral("metadataOmitted")).toBool());
    QVERIFY(!last.contains(QStringLiteral("responseText")));
    QVERIFY(results.first().toObject().value(QStringLiteral("response")).toObject().contains(QStringLiteral("responseText")));
}

void ShareJobTest::noLocalFilesFails()
{
    const QJsonObject config { { QStringLiteral("schemaVersion"), 1 }, { QStringLiteral("id"), QStringLiteral("raw") },
        { QStringLiteral("displayName"), QStringLiteral("Raw Target") },
        { QStringLiteral("request"),
            QJsonObject { { QStringLiteral("url"), QStringLiteral("https://example.test/upload") },
                { QStringLiteral("method"), QStringLiteral("POST") },
                { QStringLiteral("body"), QJsonObject { { QStringLiteral("type"), QStringLiteral("raw") } } } } },
        { QStringLiteral("response"),
            QJsonObject {
                { QStringLiteral("url"), QJsonObject { { QStringLiteral("type"), QStringLiteral("text_url") } } } } } };

    ShareJob job(QJsonDocument(config).toJson(QJsonDocument::Compact));
    job.setAutoDelete(false);
    job.setData(QJsonObject { { QStringLiteral("url"), QStringLiteral("https://example.test/remote") } });

    QSignalSpy resultSpy(&job, &KJob::result);
    job.start();
    QCOMPARE(resultSpy.count(), 0);

    QTRY_COMPARE(resultSpy.count(), 1);
    QCOMPARE(job.error(), 1);
    QCOMPARE(job.errorText(), QStringLiteral("No local files found to upload."));
    job.start();
    QTest::qWait(10);
    QCOMPARE(resultSpy.count(), 1);
}

void ShareJobTest::uploadsMultipleFilesSequentiallyAndUpdatesClipboard()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({ 200, "OK", "text/plain", { }, "https://files.example/one" });
    server.enqueueResponse({ 200, "OK", "text/plain", { }, "https://files.example/two" });

    QTemporaryDir dir;
    const QString first = writeTempFile(dir, QStringLiteral("one.txt"), "body-one");
    const QString second = writeTempFile(dir, QStringLiteral("two.txt"), "body-two");
    QGuiApplication::clipboard()->clear();
    const QString uploadUrl = QStringLiteral("http://127.0.0.1:%1/upload/${FILENAME}").arg(server.serverPort());

    const QJsonObject config { { QStringLiteral("schemaVersion"), 1 }, { QStringLiteral("id"), QStringLiteral("raw") },
        { QStringLiteral("displayName"), QStringLiteral("Raw Target") },
        { QStringLiteral("request"),
            QJsonObject { { QStringLiteral("url"), uploadUrl }, { QStringLiteral("method"), QStringLiteral("PUT") },
                { QStringLiteral("body"), QJsonObject { { QStringLiteral("type"), QStringLiteral("raw") } } } } },
        { QStringLiteral("response"),
            QJsonObject {
                { QStringLiteral("url"), QJsonObject { { QStringLiteral("type"), QStringLiteral("text_url") } } } } } };

    ShareJob job(QJsonDocument(config).toJson(QJsonDocument::Compact));
    job.setAutoDelete(false);
    job.setData(QJsonObject { { QStringLiteral("urls"),
        QJsonArray { QUrl::fromLocalFile(first).toString(), QUrl::fromLocalFile(second).toString() } } });

    QSignalSpy resultSpy(&job, &KJob::result);
    job.start();
    QCOMPARE(resultSpy.count(), 0);

    QTRY_COMPARE(resultSpy.count(), 1);
    QCOMPARE(job.error(), 0);
    const QJsonObject output = job.output();
    QCOMPARE(output.value(QStringLiteral("url")).toString(), QStringLiteral("https://files.example/one"));
    const QJsonArray urls = output.value(QStringLiteral("urls")).toArray();
    QCOMPARE(urls.size(), 2);
    QCOMPARE(urls.at(0).toString(), QStringLiteral("https://files.example/one"));
    QCOMPARE(urls.at(1).toString(), QStringLiteral("https://files.example/two"));
    QCOMPARE(
        QGuiApplication::clipboard()->text(), QStringLiteral("https://files.example/one\nhttps://files.example/two"));

    QCOMPARE(server.requests().size(), 2);
    QCOMPARE(server.requests().at(0).path, QByteArray("/upload/one.txt"));
    QCOMPARE(server.requests().at(0).body, QByteArray("body-one"));
    QCOMPARE(server.requests().at(1).path, QByteArray("/upload/two.txt"));
    QCOMPARE(server.requests().at(1).body, QByteArray("body-two"));
}

void ShareJobTest::uploadsExposeVariantUrlsAndResponseMetadata()
{
    const auto cleanup = qScopeGuard([] {
        QFile::remove(AppPreferences::filePath());
        QFile::remove(UploadHistory::path());
    });
    QFile::remove(UploadHistory::path());
    AppPreferences settings;
    settings.historyEnabled = true;
    QCOMPARE(settings.save({}), QString());
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({ 200, "OK", "application/json", { { "X-Delete", "https://files.example/delete/1" } },
        R"({"data":{"url":"https://files.example/main","thumb":"https://files.example/thumb"}})" });

    QTemporaryDir dir;
    const QString filePath = writeTempFile(dir, QStringLiteral("one.txt"), "body-one");
    const QJsonObject config { { QStringLiteral("schemaVersion"), 1 }, { QStringLiteral("id"), QStringLiteral("raw") },
        { QStringLiteral("displayName"), QStringLiteral("Raw Target") },
        { QStringLiteral("request"),
            QJsonObject { { QStringLiteral("url"), server.url(QStringLiteral("/upload")).toString() },
                { QStringLiteral("method"), QStringLiteral("PUT") },
                { QStringLiteral("body"), QJsonObject { { QStringLiteral("type"), QStringLiteral("raw") } } } } },
        { QStringLiteral("response"),
            QJsonObject { { QStringLiteral("url"),
                              QJsonObject { { QStringLiteral("type"), QStringLiteral("json_pointer") },
                                  { QStringLiteral("pointer"), QStringLiteral("/data/url") } } },
                { QStringLiteral("thumbnail"),
                    QJsonObject { { QStringLiteral("type"), QStringLiteral("json_pointer") },
                        { QStringLiteral("pointer"), QStringLiteral("/data/thumb") } } },
                { QStringLiteral("deletion"),
                    QJsonObject { { QStringLiteral("type"), QStringLiteral("header") },
                        { QStringLiteral("name"), QStringLiteral("X-Delete") } } } } } };

    ShareJob job(QJsonDocument(config).toJson(QJsonDocument::Compact));
    job.setAutoDelete(false);
    job.setData(QJsonObject { { QStringLiteral("url"), QUrl::fromLocalFile(filePath).toString() } });

    QSignalSpy resultSpy(&job, &KJob::result);
    job.start();
    QCOMPARE(resultSpy.count(), 0);

    QTRY_COMPARE(resultSpy.count(), 1);
    QCOMPARE(job.error(), 0);
    const QJsonObject output = job.output();
    QCOMPARE(output.value(QStringLiteral("url")).toString(), QStringLiteral("https://files.example/main"));
    const auto history = UploadHistory::load();
    QCOMPARE(history.entries.size(), 1);
    QCOMPARE(history.entries.first().targetName, QStringLiteral("Raw Target"));
    QCOMPARE(history.entries.first().deletionUrl, output.value(QStringLiteral("deletionUrl")).toString());
    QCOMPARE(history.entries.first().thumbnailUrl, output.value(QStringLiteral("thumbnailUrl")).toString());
    QVERIFY(!history.entries.first().serialize().contains("X-Delete"));
    QCOMPARE(output.value(QStringLiteral("thumbnailUrl")).toString(), QStringLiteral("https://files.example/thumb"));
    QCOMPARE(output.value(QStringLiteral("deletionUrl")).toString(), QStringLiteral("https://files.example/delete/1"));
    const QJsonArray results = output.value(QStringLiteral("results")).toArray();
    QCOMPARE(results.size(), 1);
    const QJsonObject result = results.first().toObject();
    QCOMPARE(result.value(QStringLiteral("url")).toString(), QStringLiteral("https://files.example/main"));
    QCOMPARE(result.value(QStringLiteral("thumbnailUrl")).toString(), QStringLiteral("https://files.example/thumb"));
    QCOMPARE(result.value(QStringLiteral("deletionUrl")).toString(), QStringLiteral("https://files.example/delete/1"));
    const QJsonObject response = result.value(QStringLiteral("response")).toObject();
    QCOMPARE(response.value(QStringLiteral("statusCode")).toInt(), 200);
    QCOMPARE(
        response.value(QStringLiteral("responseUrl")).toString(), server.url(QStringLiteral("/upload")).toString());
    QCOMPARE(response.value(QStringLiteral("headers")).toObject().value(QStringLiteral("x-delete")).toString(),
        QStringLiteral("https://files.example/delete/1"));
}

void ShareJobTest::stagesInputFilesBeforeUpload()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({ 200, "OK", "text/plain", { }, "https://files.example/staged" });

    QTemporaryDir dir;
    const QString filePath = writeTempFile(dir, QStringLiteral("sample.png"), tinyPng());
    const QString uploadUrl = QStringLiteral("http://127.0.0.1:%1/upload/${FILENAME}").arg(server.serverPort());
    const QJsonObject config { { QStringLiteral("schemaVersion"), 1 }, { QStringLiteral("id"), QStringLiteral("raw") },
        { QStringLiteral("displayName"), QStringLiteral("Raw Target") },
        { QStringLiteral("request"),
            QJsonObject { { QStringLiteral("url"), uploadUrl }, { QStringLiteral("method"), QStringLiteral("PUT") },
                { QStringLiteral("body"), QJsonObject { { QStringLiteral("type"), QStringLiteral("raw") } } } } },
        { QStringLiteral("response"),
            QJsonObject {
                { QStringLiteral("url"), QJsonObject { { QStringLiteral("type"), QStringLiteral("text_url") } } } } } };

    ShareJob job(QJsonDocument(config).toJson(QJsonDocument::Compact));
    job.setAutoDelete(false);
    job.setData(QJsonObject { { QStringLiteral("url"), QUrl::fromLocalFile(filePath).toString() } });

    QSignalSpy resultSpy(&job, &KJob::result);
    job.start();

    QVERIFY(QFile::remove(filePath));

    QTRY_COMPARE(resultSpy.count(), 1);
    QCOMPARE(job.error(), 0);
    QCOMPARE(server.requests().size(), 1);
    QCOMPARE(server.requests().first().path, QByteArray("/upload/sample.png"));
    QCOMPARE(server.requests().first().body, tinyPng());
}

void ShareJobTest::preUploadTransformsUploadedBodyWithoutMutatingSource()
{
    QVERIFY2(!pythonExecutable().isEmpty(), "python3 is required for sharejob preupload tests");

    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({ 200, "OK", "text/plain", { }, "https://files.example/processed" });

    QTemporaryDir dir;
    const QString filePath = writeTempFile(dir, QStringLiteral("sample.txt"), "payload");
    const QJsonObject config { { QStringLiteral("schemaVersion"), 1 }, { QStringLiteral("id"), QStringLiteral("raw") },
        { QStringLiteral("displayName"), QStringLiteral("Raw Target") },
        { QStringLiteral("request"),
            QJsonObject { { QStringLiteral("url"), server.url(QStringLiteral("/upload")).toString() },
                { QStringLiteral("method"), QStringLiteral("PUT") },
                { QStringLiteral("body"), QJsonObject { { QStringLiteral("type"), QStringLiteral("raw") } } } } },
        { QStringLiteral("preUpload"),
            QJsonArray { QJsonObject { { QStringLiteral("mime"), QJsonArray { QStringLiteral("*/*") } },
                { QStringLiteral("fileHandling"), QStringLiteral("inplace_copy") },
                { QStringLiteral("commands"),
                    QJsonArray {
                        commandObject({ pythonExecutable(), fixtureScriptPath(QStringLiteral("append_text.py")),
                            QStringLiteral("${FILE}"), QStringLiteral("-extra") }) } } } } },
        { QStringLiteral("response"),
            QJsonObject {
                { QStringLiteral("url"), QJsonObject { { QStringLiteral("type"), QStringLiteral("text_url") } } } } } };

    ShareJob job(QJsonDocument(config).toJson(QJsonDocument::Compact));
    job.setAutoDelete(false);
    job.setData(QJsonObject { { QStringLiteral("url"), QUrl::fromLocalFile(filePath).toString() } });

    QSignalSpy resultSpy(&job, &KJob::result);
    job.start();
    QCOMPARE(resultSpy.count(), 0);

    QTRY_COMPARE(resultSpy.count(), 1);
    QCOMPARE(job.error(), 0);
    QCOMPARE(server.requests().size(), 1);
    QCOMPARE(server.requests().first().body, QByteArray("payload-extra"));
    QFile original(filePath);
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), QByteArray("payload"));
}

void ShareJobTest::preUploadFailureStopsBeforeAnyUpload()
{
    QVERIFY2(!pythonExecutable().isEmpty(), "python3 is required for sharejob preupload tests");

    HttpCaptureServer server;
    QVERIFY(server.start());

    QTemporaryDir dir;
    const QString filePath = writeTempFile(dir, QStringLiteral("sample.txt"), "payload");
    const QJsonObject config { { QStringLiteral("schemaVersion"), 1 }, { QStringLiteral("id"), QStringLiteral("raw") },
        { QStringLiteral("displayName"), QStringLiteral("Raw Target") },
        { QStringLiteral("request"),
            QJsonObject { { QStringLiteral("url"), server.url(QStringLiteral("/upload")).toString() },
                { QStringLiteral("method"), QStringLiteral("PUT") },
                { QStringLiteral("body"), QJsonObject { { QStringLiteral("type"), QStringLiteral("raw") } } } } },
        { QStringLiteral("preUpload"),
            QJsonArray { QJsonObject { { QStringLiteral("mime"), QJsonArray { QStringLiteral("*/*") } },
                { QStringLiteral("fileHandling"), QStringLiteral("inplace_copy") },
                { QStringLiteral("commands"),
                    QJsonArray { commandObject({ pythonExecutable(), fixtureScriptPath(QStringLiteral("fail.py")),
                        QStringLiteral("${FILE}"), QStringLiteral("explode") }) } } } } },
        { QStringLiteral("response"),
            QJsonObject {
                { QStringLiteral("url"), QJsonObject { { QStringLiteral("type"), QStringLiteral("text_url") } } } } } };

    ShareJob job(QJsonDocument(config).toJson(QJsonDocument::Compact));
    job.setAutoDelete(false);
    job.setData(QJsonObject { { QStringLiteral("url"), QUrl::fromLocalFile(filePath).toString() } });

    QSignalSpy resultSpy(&job, &KJob::result);
    job.start();
    QCOMPARE(resultSpy.count(), 0);

    QTRY_COMPARE(resultSpy.count(), 1);
    QCOMPARE(job.error(), 1);
    QCOMPARE(job.errorText(), QStringLiteral("explode"));
    QCOMPARE(server.requests().size(), 0);
}

void ShareJobTest::failedBatchPreservesCompletedLinks()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({ 200, "OK", "text/plain",
        { { "X-Delete", "https://files.example/delete" }, { "X-Thumb", "https://files.example/thumb" } },
        "https://files.example/one" });
    server.enqueueResponse({ 500, "Error", "text/plain", { }, "upload failed" });
    QTemporaryDir dir;
    const QString first = writeTempFile(dir, QStringLiteral("one.txt"), "one");
    const QString second = writeTempFile(dir, QStringLiteral("two.txt"), "two");
    auto config = rawTarget(server.url());
    auto response = config.value(QStringLiteral("response")).toObject();
    response.insert(QStringLiteral("deletion"),
        QJsonObject { { QStringLiteral("type"), QStringLiteral("header") },
            { QStringLiteral("name"), QStringLiteral("X-Delete") } });
    response.insert(QStringLiteral("thumbnail"),
        QJsonObject { { QStringLiteral("type"), QStringLiteral("header") },
            { QStringLiteral("name"), QStringLiteral("X-Thumb") } });
    config.insert(QStringLiteral("response"), response);
    ShareJob job(QJsonDocument(config).toJson());
    job.setAutoDelete(false);
    job.setData(QJsonObject { { QStringLiteral("urls"),
        QJsonArray { QUrl::fromLocalFile(first).toString(), QUrl::fromLocalFile(second).toString() } } });
    QGuiApplication::clipboard()->setText(QStringLiteral("sentinel"));
    QSignalSpy finished(&job, &KJob::result);
    job.start();
    QTRY_COMPARE(finished.count(), 1);
    QCOMPARE(job.error(), 1);
    QVERIFY(job.errorText().contains(QStringLiteral("Uploaded 1 of 2")));
    QCOMPARE(job.output().value(QStringLiteral("urls")).toArray(),
        QJsonArray { QStringLiteral("https://files.example/one") });
    QCOMPARE(
        job.output().value(QStringLiteral("deletionUrl")).toString(), QStringLiteral("https://files.example/delete"));
    QCOMPARE(
        job.output().value(QStringLiteral("thumbnailUrl")).toString(), QStringLiteral("https://files.example/thumb"));
    QCOMPARE(job.output().value(QStringLiteral("results")).toArray().size(), 1);
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("https://files.example/one"));
    QCOMPARE(server.requests().size(), 2);
}

void ShareJobTest::interruptedResponseFailsJob()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({ 200, "OK", "text/plain", { }, "https://files.example/incomplete", 1000 });
    QTemporaryDir dir;
    const QString file = writeTempFile(dir, QStringLiteral("input.txt"), "body");
    ShareJob job(QJsonDocument(rawTarget(server.url())).toJson());
    job.setAutoDelete(false);
    job.setData(QJsonObject { { QStringLiteral("url"), QUrl::fromLocalFile(file).toString() } });
    QSignalSpy finished(&job, &KJob::result);
    job.start();
    QTRY_COMPARE(finished.count(), 1);
    QCOMPARE(job.error(), 1);
    QVERIFY(job.output().value(QStringLiteral("urls")).toArray().isEmpty());
}

static QStringList uploadTempDirectories()
{
    return QDir(QDir::tempPath())
        .entryList({ QStringLiteral("plasma-share-*") }, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
}

void ShareJobTest::destroyingActiveUploadRemovesStagedFiles()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    QTemporaryDir dir;
    const QString file = writeTempFile(dir, QStringLiteral("input.txt"), "body");
    const auto before = uploadTempDirectories();
    auto job = std::make_unique<ShareJob>(QJsonDocument(rawTarget(server.url())).toJson());
    job->setData(QJsonObject { { QStringLiteral("url"), QUrl::fromLocalFile(file).toString() } });
    connect(&server, &HttpCaptureServer::requestCaptured, this, [&]() { job.reset(); });
    job->start();
    QCOMPARE(uploadTempDirectories().size(), before.size() + 1);
    QTRY_VERIFY(!job);
    QCOMPARE(uploadTempDirectories(), before);
}

static QJsonArray slowPreprocessing(const QString& marker, const QString& seconds)
{
    return QJsonArray { QJsonObject { { QStringLiteral("mime"), QJsonArray { QStringLiteral("*/*") } },
        { QStringLiteral("fileHandling"), QStringLiteral("inplace_copy") },
        { QStringLiteral("commands"),
            QJsonArray { commandObject({ pythonExecutable(), QStringLiteral("-c"),
                QStringLiteral("import pathlib,sys,time; pathlib.Path(sys.argv[2]).write_text(sys.argv[1]); "
                               "time.sleep(float(sys.argv[3])); pathlib.Path(sys.argv[2]+'.done').touch()"),
                QStringLiteral("${FILE}"), marker, seconds }) } } } };
}

void ShareJobTest::preprocessingKeepsEventLoopResponsive()
{
    QVERIFY(!pythonExecutable().isEmpty());
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({ 200, "OK", "text/plain", { }, "https://files.example/one" });
    QTemporaryDir dir;
    const QString file = writeTempFile(dir, QStringLiteral("input.txt"), "body");
    const QString marker = dir.filePath(QStringLiteral("processing"));
    auto config = rawTarget(server.url());
    config.insert(QStringLiteral("preUpload"), slowPreprocessing(marker, QStringLiteral("0.3")));
    ShareJob job(QJsonDocument(config).toJson());
    job.setAutoDelete(false);
    job.setData(QJsonObject { { QStringLiteral("url"), QUrl::fromLocalFile(file).toString() } });
    QSignalSpy finished(&job, &KJob::result);
    bool tickDuringProcessing = false;
    QTimer timer;
    connect(&timer, &QTimer::timeout, this, [&]() {
        if (QFileInfo::exists(marker) && !QFileInfo::exists(marker + QStringLiteral(".done"))) {
            tickDuringProcessing = true;
        }
    });
    timer.start(10);
    job.start();
    QTRY_COMPARE(finished.count(), 1);
    QCOMPARE(job.error(), 0);
    QVERIFY(tickDuringProcessing);
}

void ShareJobTest::destroyingPreprocessingRemovesAllCopies()
{
    QVERIFY(!pythonExecutable().isEmpty());
    HttpCaptureServer server;
    QVERIFY(server.start());
    QTemporaryDir dir;
    const QString file = writeTempFile(dir, QStringLiteral("input.txt"), "body");
    const QString marker = dir.filePath(QStringLiteral("processing"));
    auto config = rawTarget(server.url());
    config.insert(QStringLiteral("preUpload"), slowPreprocessing(marker, QStringLiteral("10")));
    const auto before = uploadTempDirectories();
    auto job = std::make_unique<ShareJob>(QJsonDocument(config).toJson());
    job->setData(QJsonObject { { QStringLiteral("url"), QUrl::fromLocalFile(file).toString() } });
    job->start();
    QTRY_VERIFY(QFileInfo::exists(marker));
    QCOMPARE(uploadTempDirectories().size(), before.size() + 2);
    job.reset();
    QCOMPARE(uploadTempDirectories(), before);
    QVERIFY(QFileInfo::exists(file));
    QVERIFY(server.requests().isEmpty());
}

void ShareJobTest::pickerCancellationFinishesAfterStartReturns()
{
    QTemporaryDir dir;
    const QString file = writeTempFile(dir, QStringLiteral("input.txt"), "body");
    const QString icon = writeTempFile(dir, QStringLiteral("icon.png"), tinyPng());
    const QString configRoot = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/plasma-share-uploader");
    QVERIFY(QDir().mkpath(configRoot + QStringLiteral("/targets")));
    auto config = rawTarget(QUrl(QStringLiteral("http://127.0.0.1:1/upload")));
    config.insert(QStringLiteral("icon"), icon);
    QFile target(configRoot + QStringLiteral("/targets/raw.json"));
    QVERIFY(target.open(QIODevice::WriteOnly));
    target.write(QJsonDocument(config).toJson());
    target.close();
    ShareJob job(QByteArray { });
    job.setAutoDelete(false);
    job.setData(QJsonObject { { QStringLiteral("url"), QUrl::fromLocalFile(file).toString() } });
    QSignalSpy finished(&job, &KJob::result);
    job.start();
    QCOMPARE(finished.count(), 0);
    QTRY_VERIFY(job.findChild<TargetPickerDialog*>());
    auto* picker = job.findChild<TargetPickerDialog*>();
    picker->reject();
    QTRY_COMPARE(finished.count(), 1);
    QCOMPARE(job.error(), 0);
    QCOMPARE(job.errorText(), QStringLiteral("Upload cancelled."));
}

void ShareJobTest::rejectsOversizedResponses()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({200, "OK", "text/plain", {}, QByteArray(2 * 1024 * 1024, 'x')});
    QTemporaryDir dir;
    const auto file = writeTempFile(dir, QStringLiteral("sample.txt"), "data");
    ShareJob job(QJsonDocument(rawTarget(server.url())).toJson());
    job.setAutoDelete(false);
    job.setData(QJsonObject{{QStringLiteral("url"), QUrl::fromLocalFile(file).toString()}});
    QSignalSpy done(&job, &KJob::result);
    job.start();
    QTRY_COMPARE(done.size(), 1);
    QVERIFY(job.error() != 0);
    QVERIFY(job.errorText().contains(QStringLiteral("1 MiB")));
}
void ShareJobTest::stagingCanBeCancelled()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    QTemporaryDir dir;
    QFile source(dir.filePath(QStringLiteral("large.bin")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    QVERIFY(source.resize(128 * 1024 * 1024));
    source.close();
    const auto before = uploadTempDirectories();
    ShareJob job(QJsonDocument(rawTarget(server.url())).toJson());
    job.setAutoDelete(false);
    job.setData(QJsonObject{{QStringLiteral("url"), QUrl::fromLocalFile(source.fileName()).toString()}});
    job.start();
    QVERIFY(QFile::remove(source.fileName()));
    bool heartbeat = false;
    QTimer::singleShot(0, &job, [&]() { heartbeat = true; QVERIFY(job.kill(KJob::EmitResult)); });
    QTRY_VERIFY(heartbeat);
    QTRY_COMPARE(uploadTempDirectories(), before);
    QVERIFY(server.requests().isEmpty());
}

int main(int argc, char** argv)
{
    QTemporaryDir isolated;
    qputenv("XDG_CONFIG_HOME", isolated.filePath(QStringLiteral("config")).toUtf8());
    qputenv("XDG_CACHE_HOME", isolated.filePath(QStringLiteral("cache")).toUtf8());
    qputenv("XDG_STATE_HOME", isolated.filePath(QStringLiteral("state")).toUtf8());
    const QString tempRoot = isolated.filePath(QStringLiteral("tmp"));
    QDir().mkpath(tempRoot);
    qputenv("TMPDIR", tempRoot.toUtf8());
    QApplication app(argc, argv);
    ShareJobTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_sharejob.moc"
