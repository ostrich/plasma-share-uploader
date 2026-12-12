#include "memorycredentials.h"
#include "jsonutils.h"
#include "targetmanagercontroller.h"
#include <QAbstractItemModelTester>
#include "credentialstore.h"
#include "sharejob.h"
#include "targetfilestore.h"
#include "targetuploader_utils.h"
#include "uploadtestrunner.h"
#include "httpcaptureserver.h"
#include "testutils.h"

#include <QApplication>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QTimer>
#include <QtTest>
#include <sys/stat.h>
#include <unistd.h>

// Deliberately deliver callbacks even after their context was retired.
class DeferredCredentials final : public CredentialStore {
public:
    QList<ReadCallback> reads;
    QList<WriteCallback> writes;
    void read(const QStringList&, QObject*, ReadCallback callback) override { reads.append(std::move(callback)); }
    void commit(const Values&, QObject*, SaveFile, WriteCallback callback) override { writes.append(std::move(callback)); }
};

namespace {
QJsonObject target(const QUrl& url = QUrl(QStringLiteral("https://example.invalid/upload")))
{
    auto object = rawTarget(url);
    object.insert(QStringLiteral("displayName"), QStringLiteral("Test host"));
    object.insert(QStringLiteral("description"), QStringLiteral("A custom upload service"));
    object.insert(QStringLiteral("icon"), QStringLiteral("document-send"));
    return object;
}
QByteArray readBytes(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return { };
    return file.readAll();
}
void writeBytes(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes), bytes.size());
}
}

class TargetManagerTest final : public QObject {
    Q_OBJECT
private slots:
    void presetLifecycleUsesFilesAndNeverWritesThroughLinks();
    void disabledDraftsConflictsAndExternalChanges();
    void exportPreservesReferencesAndRemovesRecognizedSecrets();
    void formsPreserveUnknownFieldsAndJsonTypes();
    void duplicateFormKeysCannotBeSilentlySaved();
    void emptyCommandArgumentsRemainRepairable();
    void walletReferencesAreValidatedAndExpandedOnce();
    void testRunnerUploadsWithCredentialsAndRedactsReplies();
    void purposeJobResolvesCredentialsBeforeUploading();
    void missingCredentialsAndCancellationDoNotUpload();
    void offlineParsingAndValidationPerformNoUpload();
    void managerSavesActualEditedTarget();
    void previewAndCancellationLeaveOriginalUntouched();
    void oversizedResponseStopsTheTest();
    void managerImportsExportsAndKeepsDraftsDisabled();
    void managerDiscardsEditsBeforeDuplicating();
    void credentialHelpersStoreReferencesAndHandleDraftChanges();
    void sharedDiagnostics();
    void invalidDefinitionsDoNotBlockValidTargets();
    void listResetExposesOldDataBeforeReplacement();
    void managerPresetAndDraftActions();
    void selectionAndSampleLifetime();
    void testFeedbackAndPointerSelection();
    void reviewRegressionCases();
    void credentialFieldsRespectPlacementAndCase();
    void credentialBindingLocations();
    void saveAndDiscardWalletChanges();
    void redactStructuredSecretsAndEncodedQueries();
    void targetFileBoundaries();
    void relativeLinksKeepDestination();
    void productionDiagnosticsAreRedacted();
    void runnerReplacementSurvivesSignals_data();
    void runnerReplacementSurvivesSignals();
    void runnerIgnoresRetiredCredentialCallbacks();
    void credentialResetRetiresOperations();
    void exportCancellationRetiresSnapshot();
    void resettingPreviewRemovesOwnedFiles_data();
    void resettingPreviewRemovesOwnedFiles();
};

void TargetManagerTest::presetLifecycleUsesFilesAndNeverWritesThroughLinks()
{
    QTemporaryDir root, presets;
    const auto source = presets.filePath(QStringLiteral("raw.json"));
    const auto bytes = QJsonDocument(target()).toJson();
    writeBytes(source, bytes);
    const auto active = root.filePath(QStringLiteral("targets"));
    TargetFileStore store(presets.path(), active);
    QVERIFY(!store.entries().isEmpty());
    const auto path = active + QStringLiteral("/raw.json");
    QVERIFY(QFileInfo(path).isSymLink());
    auto entry = TargetFileStore::read(path, TargetFileStore::Kind::Active);
    QCOMPARE(store.setEnabled(entry, false), QString { });
    QVERIFY(!QFileInfo(path).exists());
    store.entries();
    QVERIFY(!QFileInfo(path).exists()); // An existing empty directory stays empty.
    QCOMPARE(store.enablePreset(source), QString { });
    entry = TargetFileStore::read(path, TargetFileStore::Kind::Active);
    auto edited = entry.object;
    edited.insert(QStringLiteral("displayName"), QStringLiteral("Custom name"));
    QCOMPARE(store.save(path, QJsonDocument(edited).toJson(), entry.revision), QString { });
    QVERIFY(!QFileInfo(path).isSymLink());
    QCOMPARE(readBytes(source), bytes);
    entry = TargetFileStore::read(path, TargetFileStore::Kind::Active);
    QCOMPARE(store.setEnabled(entry, false), QString { });
    const auto disabled = active + QStringLiteral("/disabled/raw.json");
    QVERIFY(QFileInfo::exists(disabled));
    QCOMPARE(store.setEnabled(TargetFileStore::read(disabled, TargetFileStore::Kind::Disabled), true), QString { });
    QCOMPARE(store.restorePreset(TargetFileStore::read(path, TargetFileStore::Kind::Active)), QString { });
    QVERIFY(QFileInfo(path).isSymLink());
    QCOMPARE(readBytes(source), bytes);
}

void TargetManagerTest::disabledDraftsConflictsAndExternalChanges()
{
    QTemporaryDir root, presets, external;
    const auto active = root.filePath(QStringLiteral("targets"));
    QVERIFY(QDir().mkpath(active));
    TargetFileStore store(presets.path(), active);
    const auto path = active + QStringLiteral("/raw.json");
    const auto bytes = QJsonDocument(target()).toJson();
    QCOMPARE(store.save(path, bytes, { }), QString { });
    const auto entry = TargetFileStore::read(path, TargetFileStore::Kind::Active);
    writeBytes(path, bytes + QByteArray("\n"));
    QVERIFY(store.save(path, bytes, entry.revision).contains(QStringLiteral("changed outside")));
    QVERIFY(!store.save(active + QStringLiteral("/duplicate.json"), bytes, { }).isEmpty());
    const auto disabled = active + QStringLiteral("/disabled/draft.json");
    QCOMPARE(store.save(disabled, QByteArray("{bad JSON"), { }, true), QString { });
    QVERIFY(!store.setEnabled(TargetFileStore::read(disabled, TargetFileStore::Kind::Disabled), true).isEmpty());
    QVERIFY(!store.save(path, QByteArray("{bad JSON"), TargetFileStore::revision(path), true).isEmpty());
    const auto foreign = external.filePath(QStringLiteral("original.json"));
    writeBytes(foreign, bytes);
    const auto link = active + QStringLiteral("/foreign.json");
    QVERIFY(QFile::link(foreign, link));
    auto other = target();
    other.insert(QStringLiteral("id"), QStringLiteral("foreign"));
    QCOMPARE(store.save(link, QJsonDocument(other).toJson(), TargetFileStore::revision(link)), QString { });
    QCOMPARE(readBytes(foreign), bytes);
    QVERIFY(!QFileInfo(link).isSymLink());
    QVERIFY(!store.save(root.filePath(QStringLiteral("outside.json")), bytes, { }).isEmpty());
}

void TargetManagerTest::exportPreservesReferencesAndRemovesRecognizedSecrets()
{
    auto object = target(QUrl(QStringLiteral("https://example.test/upload?api_key=literal-url-secret")));
    auto request = object.value(QStringLiteral("request")).toObject();
    request.insert(QStringLiteral("headers"),
        QJsonObject { { QStringLiteral("Authorization"), QStringLiteral("Bearer literal-header-secret") },
            { QStringLiteral("X-Token"), QStringLiteral("${WALLET:work.api}") },
            { QStringLiteral("X-Name"), QStringLiteral("ordinary") } });
    object.insert(QStringLiteral("request"), request);
    object.insert(QStringLiteral("futureField"), QJsonArray { 1, true });
    QStringList redacted;
    const auto exported = TargetFileStore::portable(object, &redacted);
    const auto data = QJsonDocument(exported).toJson();
    QVERIFY(!data.contains("literal-url-secret"));
    QVERIFY(!data.contains("literal-header-secret"));
    QVERIFY(data.contains("${WALLET:work.api}"));
    QCOMPARE(exported.value(QStringLiteral("futureField")), object.value(QStringLiteral("futureField")));
    QVERIFY(TargetFileStore::validate(data).isEmpty());
    QCOMPARE(redacted.size(), 2);
    QVERIFY(QJsonDocument(object).toJson().contains("literal-header-secret"));
}

void TargetManagerTest::formsPreserveUnknownFieldsAndJsonTypes()
{

    const QDir examples(testSourceDir() + QStringLiteral("/../targets/examples"));
    for (const auto& path : examples.entryList({ QStringLiteral("*.json") }, QDir::Files)) {
        auto object = QJsonDocument::fromJson(readBytes(examples.filePath(path))).object();
        object.insert(QStringLiteral("future"),
            QJsonArray { true, 42, QJsonObject { { QStringLiteral("nested"), QStringLiteral("value") } } });
        TargetDraft draft;
        const auto bytes = QJsonDocument(object).toJson();
        draft.load(bytes);
        QCOMPARE(draft.bytes(), bytes);
        draft.setValue({ QStringLiteral("displayName") }, QStringLiteral("Edited name"));
        object.insert(QStringLiteral("displayName"), QStringLiteral("Edited name"));
        QCOMPARE(draft.document(), object);
    }
    TargetDraft draft;
    draft.load(QJsonDocument(target()).toJson());
    draft.setBodyType(QStringLiteral("json"));
    draft.setJsonBody(QStringLiteral("[false, 1, null, {\"message\":\"hello\"}]"));
    QCOMPARE(ConfigJson::get(
                 draft.document(), { QStringLiteral("request"), QStringLiteral("body"), QStringLiteral("value") })
                 .toArray()
                 .size(),
        4);
    QVERIFY(draft.problems().isEmpty());
    draft.setJsonBody(QStringLiteral("[bad"));
    QVERIFY(!draft.problems().isEmpty());
    QCOMPARE(draft.jsonBody(), QStringLiteral("[bad"));
    draft.setRawText(QStringLiteral("{broken"));
    QVERIFY(draft.hasObject());
    QCOMPARE(draft.jsonBody(), QStringLiteral("[bad"));
    draft.setJsonBody(QStringLiteral("[]"));
    draft.setRawText(QStringLiteral("{broken"));
    QVERIFY(!draft.hasObject());
    draft.setRawText(ConfigJson::text(target()));
    QVERIFY(draft.hasObject());
    QVERIFY(draft.problems().isEmpty());
    const QStringList extractorPath { QStringLiteral("response"), QStringLiteral("url") };
    draft.setExtractorType(extractorPath, QStringLiteral("json_pointer"));
    const auto pointer = ConfigJson::get(draft.document(), extractorPath + QStringList { QStringLiteral("pointer") });
    QVERIFY(pointer.isString());
    QCOMPARE(pointer.toString(), QString());
    QVERIFY(draft.problems().isEmpty());
    draft.setBodyType(QStringLiteral("multipart"));
    draft.setField({ QStringLiteral("request"), QStringLiteral("body"), QStringLiteral("fields") },
        QJsonObject { { QStringLiteral("token"), QStringLiteral("kept") } });
    draft.setBodyType(QStringLiteral("json"));
    draft.setJsonBody(QStringLiteral("null"));
    draft.setBodyType(QStringLiteral("multipart"));
    QCOMPARE(
        ConfigJson::get(draft.document(),
            { QStringLiteral("request"), QStringLiteral("body"), QStringLiteral("fields"), QStringLiteral("token") })
            .toString(),
        QStringLiteral("kept"));
    draft.setBodyType(QStringLiteral("json"));
    QVERIFY(ConfigJson::get(
        draft.document(), { QStringLiteral("request"), QStringLiteral("body"), QStringLiteral("value") })
            .isNull());
    QVERIFY(draft.problems().isEmpty());
}

void TargetManagerTest::duplicateFormKeysCannotBeSilentlySaved()
{

    QTemporaryDir active, presets;
    auto object = target();
    auto request = object.value(QStringLiteral("request")).toObject();
    request.insert(QStringLiteral("headers"), QJsonObject { { QStringLiteral("X-Test"), QStringLiteral("one") } });
    object.insert(QStringLiteral("request"), request);
    writeBytes(active.filePath(QStringLiteral("raw.json")), QJsonDocument(object).toJson());
    TargetManagerController manager(presets.path(), active.path());
    JsonRowsModel rows;
    rows.setMap(true);
    rows.setPath({ QStringLiteral("request"), QStringLiteral("headers") });
    rows.setDraft(manager.draft());
    QAbstractItemModelTester tester(&rows, QAbstractItemModelTester::FailureReportingMode::QtTest);
    rows.append();
    rows.edit(1, 0, QStringLiteral("X-Test"));
    rows.edit(1, 1, QStringLiteral("two"));
    QVERIFY(manager.draft()->problems().join(QLatin1Char('\n')).contains(QStringLiteral("Duplicate")));
    QVERIFY(!manager.save());
    QCOMPARE(ConfigJson::get(manager.draft()->document(), rows.path()), request.value(QStringLiteral("headers")));
    manager.draft()->setValue({ QStringLiteral("description") }, QStringLiteral("Other edit"));
    QCOMPARE(rows.count(), 2);
    rows.edit(1, 0, QStringLiteral("X-Other"));
    QVERIFY(manager.save());
    QCOMPARE(ConfigJson::get(manager.draft()->document(), rows.path())
                 .toObject()
                 .value(QStringLiteral("X-Other"))
                 .toString(),
        QStringLiteral("two"));
}

void TargetManagerTest::emptyCommandArgumentsRemainRepairable()
{

    TargetDraft draft;
    auto object = target();
    object.insert(QStringLiteral("preUpload"),
        QJsonArray { QJsonObject { { QStringLiteral("mime"), QJsonArray { QStringLiteral("*/*") } },
            { QStringLiteral("fileHandling"), QStringLiteral("inplace_copy") },
            { QStringLiteral("commands"),
                QJsonArray { QJsonObject { { QStringLiteral("argv"), QJsonArray { QStringLiteral("${FILE}") } },
                    { QStringLiteral("future"), true } } } } } });
    draft.load(QJsonDocument(object).toJson());
    JsonRowsModel rows;
    rows.setPath({ QStringLiteral("preUpload"), QStringLiteral("0"), QStringLiteral("commands"), QStringLiteral("0"),
        QStringLiteral("argv") });
    rows.setDraft(&draft);
    QAbstractItemModelTester tester(&rows, QAbstractItemModelTester::FailureReportingMode::QtTest);
    rows.remove(0);
    QCOMPARE(rows.count(), 0);
    QVERIFY(ConfigJson::get(draft.document(), rows.path()).toArray().isEmpty());
    auto parent = rows.path();
    parent.removeLast();
    parent.append(QStringLiteral("future"));
    QVERIFY(ConfigJson::get(draft.document(), parent).toBool());
    rows.append(QStringLiteral("program"));
    rows.append(QStringLiteral("${FILE}"));
    rows.move(1, -1);
    QCOMPARE(rows.data(rows.index(0), JsonRowsModel::TextRole).toString(), QStringLiteral("${FILE}"));
}

void TargetManagerTest::walletReferencesAreValidatedAndExpandedOnce()
{
    qputenv("IMSHARE_SHOULD_STAY_LITERAL", "expanded");
    const QString secret = QStringLiteral("${ENV:IMSHARE_SHOULD_STAY_LITERAL}/${FILENAME}/${WALLET:other}");
    QCOMPARE(TargetUploaderUtils::substituteRequestValue(QStringLiteral("Bearer ${WALLET:demo}"),
                 QFileInfo(QStringLiteral("image.png")), { { QStringLiteral("demo"), secret } }),
        QStringLiteral("Bearer ") + secret);
    auto object = target();
    auto request = object.value(QStringLiteral("request")).toObject();
    request.insert(QStringLiteral("headers"),
        QJsonObject { { QStringLiteral("Authorization"), QStringLiteral("${WALLET:bad name}") } });
    object.insert(QStringLiteral("request"), request);
    QVERIFY(!TargetFileStore::validate(QJsonDocument(object).toJson()).isEmpty());
    request.insert(QStringLiteral("headers"),
        QJsonObject { { QStringLiteral("Authorization"), QStringLiteral("${WALLET:demo}") } });
    object.insert(QStringLiteral("request"), request);
    QVERIFY(TargetFileStore::validate(QJsonDocument(object).toJson()).isEmpty());
}

void TargetManagerTest::testRunnerUploadsWithCredentialsAndRedactsReplies()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({ 200, "OK", "application/json", { { "Set-Cookie", "private-cookie" } },
        R"({"url":"https://files.example/image.png","echo":"private-token"})" });
    auto object = target(server.url());
    auto request = object.value(QStringLiteral("request")).toObject();
    request.insert(QStringLiteral("headers"),
        QJsonObject { { QStringLiteral("Authorization"), QStringLiteral("Bearer ${WALLET:demo}") } });
    object.insert(QStringLiteral("request"), request);
    object.insert(QStringLiteral("response"),
        QJsonObject { { QStringLiteral("url"),
            QJsonObject { { QStringLiteral("type"), QStringLiteral("json_pointer") },
                { QStringLiteral("pointer"), QStringLiteral("/url") } } } });
    MemoryCredentials credentials;
    credentials.values.insert(QStringLiteral("demo"), QStringLiteral("private-token"));
    UploadTestRunner runner(nullptr, &credentials);
    QSignalSpy done(&runner, &UploadTestRunner::completed);
    runner.start(object, { }, false);
    QTRY_COMPARE(done.size(), 1);
    const auto result = qvariant_cast<UploadResult>(done.first().first());
    QVERIFY2(result.ok, qPrintable(result.errorMessage));
    QCOMPARE(server.requests().first().headers.value("authorization"), QByteArray("Bearer private-token"));
    QVERIFY(!QJsonDocument(result.toJson()).toJson().contains("private-token"));
    QVERIFY(!QJsonDocument(result.toJson()).toJson().contains("private-cookie"));
    QCOMPARE(result.url, QStringLiteral("https://files.example/image.png"));
    TargetUploader uploader(object);
    const auto offline = uploader.parseResponse(result.responseInfo);
    QCOMPARE(offline.url, result.url);
    QCOMPARE(offline.ok, result.ok);
}

void TargetManagerTest::purposeJobResolvesCredentialsBeforeUploading()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({ 200, "OK", "text/plain", { }, "https://files.example/shared" });
    auto object = target(server.url());
    auto request = object.value(QStringLiteral("request")).toObject();
    request.insert(QStringLiteral("headers"),
        QJsonObject { { QStringLiteral("Authorization"), QStringLiteral("Bearer ${WALLET:demo}") } });
    object.insert(QStringLiteral("request"), request);
    MemoryCredentials credentials;
    credentials.values.insert(QStringLiteral("demo"), QStringLiteral("job-secret"));
    QTemporaryDir dir;
    const auto file = writeTempFile(dir, QStringLiteral("sample.txt"), QByteArray("sample"));
    ShareJob job(QJsonDocument(object).toJson(), nullptr, &credentials);
    job.setAutoDelete(false);
    job.setData(QJsonObject { { QStringLiteral("urls"), QJsonArray { QUrl::fromLocalFile(file).toString() } } });
    QSignalSpy done(&job, &KJob::result);
    job.start();
    QTRY_COMPARE(done.size(), 1);
    QCOMPARE(job.error(), 0);
    QCOMPARE(credentials.reads, 1);
    QCOMPARE(server.requests().first().headers.value("authorization"), QByteArray("Bearer job-secret"));
}

void TargetManagerTest::missingCredentialsAndCancellationDoNotUpload()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    auto object = target(server.url());
    auto request = object.value(QStringLiteral("request")).toObject();
    request.insert(QStringLiteral("headers"),
        QJsonObject { { QStringLiteral("Authorization"), QStringLiteral("${WALLET:missing}") } });
    object.insert(QStringLiteral("request"), request);
    MemoryCredentials credentials;
    UploadTestRunner runner(nullptr, &credentials);
    QSignalSpy messages(&runner, &UploadTestRunner::message);
    runner.start(object, { }, false);
    QTRY_VERIFY(!runner.busy());
    QVERIFY(server.requests().isEmpty());
    QVERIFY(messages.last().first().toString().contains(QStringLiteral("Missing credential")));
    runner.start(object, { }, false);
    runner.cancel();
    QTest::qWait(10);
    QVERIFY(!runner.busy());
    QVERIFY(server.requests().isEmpty());
    // Cancellation may occur synchronously while start announces its busy state.
    const int reads = credentials.reads;
    const auto connection = connect(&runner, &UploadTestRunner::busyChanged, &runner,
        [&runner](bool busy) { if (busy) runner.cancel(); });
    runner.start(object, { }, false);
    QVERIFY(!runner.busy());
    QCOMPARE(credentials.reads, reads);
    disconnect(connection);
    runner.start(target(server.url()), { }, true);
    QTRY_VERIFY(!runner.busy());
    QVERIFY(server.requests().isEmpty());

}

void TargetManagerTest::offlineParsingAndValidationPerformNoUpload()
{

    HttpCaptureServer server;
    QVERIFY(server.start());
    auto object = target(server.url());
    object.insert(QStringLiteral("response"),
        QJsonObject { { QStringLiteral("url"),
            QJsonObject { { QStringLiteral("type"), QStringLiteral("json_pointer") },
                { QStringLiteral("pointer"), QStringLiteral("/files/0/url") } } } });
    TargetDraft draft;
    draft.load(QJsonDocument(object).toJson());
    MemoryCredentials credentials;
    TestController panel(&draft, &credentials);
    panel.reset();
    panel.validate();
    panel.setResponseBody(QStringLiteral("{\"files\":[{\"url\":\"https://files.example/offline\"}]}"));
    panel.parseResponse();
    QVERIFY(panel.diagnostics().contains(QStringLiteral("https://files.example/offline")));
    QVERIFY(server.requests().isEmpty());
    QCOMPARE(credentials.reads, 0);
    panel.setResponseBody(QStringLiteral("{\"a/b~c\":\"https://files.example/escaped\"}"));
    const auto selected = panel.tree()->index(0, 1, panel.tree()->index(0, 0));
    panel.usePointer(selected, QStringLiteral("thumbnail"));
    QCOMPARE(ConfigJson::get(draft.document(),
                 { QStringLiteral("response"), QStringLiteral("thumbnail"), QStringLiteral("pointer") })
                 .toString(),
        QStringLiteral("/a~1b~0c"));
    panel.setResponseBody(QStringLiteral("\"https://files.example/root\""));
    panel.usePointer(panel.tree()->index(0, 0), { });
    QCOMPARE(ConfigJson::get(
                 draft.document(), { QStringLiteral("response"), QStringLiteral("url"), QStringLiteral("pointer") })
                 .toString(),
        QString { });
    // Empty JSON Pointer selects a scalar root and is valid in schema version 1.
    QVERIFY(draft.problems().isEmpty());
    panel.parseResponse();
    QVERIFY(panel.diagnostics().contains(QStringLiteral("https://files.example/root")));
}

void TargetManagerTest::managerSavesActualEditedTarget()
{

    QTemporaryDir active, presets;
    const auto file = active.filePath(QStringLiteral("raw.json"));
    writeBytes(file, QJsonDocument(target()).toJson());
    TargetManagerController manager(presets.path(), active.path());
    manager.draft()->setValue({ QStringLiteral("displayName") }, QStringLiteral("My upload service"));
    QVERIFY(manager.dirty());
    QVERIFY(manager.save());
    QVERIFY(!manager.dirty());
    QCOMPARE(QJsonDocument::fromJson(readBytes(file)).object().value(QStringLiteral("displayName")).toString(),
        QStringLiteral("My upload service"));
    manager.draft()->setValue({ QStringLiteral("displayName") }, QStringLiteral("Do not overwrite"));
    writeBytes(file, readBytes(file) + QByteArray("\n"));
    QTRY_VERIFY(manager.diagnosticText().contains(QStringLiteral("changed on disk")));
    QVERIFY(!manager.save());
    QVERIFY(manager.dirty());
}

void TargetManagerTest::previewAndCancellationLeaveOriginalUntouched()
{
    QVERIFY(!pythonExecutable().isEmpty());
    HttpCaptureServer server;
    QVERIFY(server.start());
    QTemporaryDir files;
    const auto original = writeTempFile(files, QStringLiteral("sample.txt"), QByteArray("original"));
    auto object = target(server.url());
    auto rule = QJsonObject { { QStringLiteral("mime"), QJsonArray { QStringLiteral("*/*") } },
        { QStringLiteral("fileHandling"), QStringLiteral("inplace_copy") },
        { QStringLiteral("commands"),
            QJsonArray { commandObject({ pythonExecutable(), fixtureScriptPath(QStringLiteral("append_text.py")),
                QStringLiteral("${FILE}"), QStringLiteral("-prepared") }) } } };
    object.insert(QStringLiteral("preUpload"), QJsonArray { rule });
    MemoryCredentials credentials;
    UploadTestRunner runner(nullptr, &credentials);
    QSignalSpy previews(&runner, &UploadTestRunner::previewReady);
    QSignalSpy messages(&runner, &UploadTestRunner::message);
    runner.start(object, original, true);
    QTRY_COMPARE(previews.size(), 1);
    const auto prepared = previews.first().first().toString();
    QCOMPARE(readBytes(prepared), QByteArray("original-prepared"));
    QCOMPARE(readBytes(original), QByteArray("original"));
    QCOMPARE(credentials.reads, 0);
    QVERIFY(server.requests().isEmpty());
    // Observe an actual running command before cancelling it.
    const auto started = files.filePath(QStringLiteral("started"));
    rule.insert(QStringLiteral("commands"),
        QJsonArray { commandObject({ pythonExecutable(), QStringLiteral("-c"),
            QStringLiteral("import pathlib,sys,time; pathlib.Path(sys.argv[2]).write_text('started'); time.sleep(10); "
                           "pathlib.Path(sys.argv[1]).write_text('wrong')"),
            QStringLiteral("${FILE}"), started }) });
    object.insert(QStringLiteral("preUpload"), QJsonArray { rule });
    runner.start(object, original, false);
    QTRY_VERIFY(QFileInfo::exists(started));
    QVERIFY(runner.busy());
    runner.cancel();
    QVERIFY(!runner.busy());
    QVERIFY(!QFileInfo::exists(prepared));
    QCOMPARE(previews.size(), 1);
    QVERIFY(server.requests().isEmpty());
    QCOMPARE(readBytes(original), QByteArray("original"));
    rule.insert(QStringLiteral("commands"),
        QJsonArray { commandObject({ QStringLiteral("imshare-nonexistent-command"), QStringLiteral("${FILE}") }) });
    object.insert(QStringLiteral("preUpload"), QJsonArray { rule });
    runner.start(object, original, true);
    QTRY_VERIFY(!runner.busy());
    QVERIFY(messages.last().first().toString().contains(QStringLiteral("imshare-nonexistent-command")));
    QCOMPARE(previews.size(), 1);
}

void TargetManagerTest::oversizedResponseStopsTheTest()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({ 200, "OK", "text/plain", { }, QByteArray(2 * 1024 * 1024, 'x') });
    MemoryCredentials credentials;
    UploadTestRunner runner(nullptr, &credentials);
    QSignalSpy done(&runner, &UploadTestRunner::completed);
    runner.start(target(server.url()), { }, false);
    QTRY_COMPARE(done.size(), 1);
    const auto result = qvariant_cast<UploadResult>(done.first().first());
    QVERIFY(!result.ok);
    QVERIFY(result.errorMessage.contains(QStringLiteral("1 MiB")));
    QVERIFY(result.responseInfo.responseText.size() <= 1024 * 1024);
    QVERIFY(!runner.busy());
}

void TargetManagerTest::managerImportsExportsAndKeepsDraftsDisabled()
{

    QTemporaryDir active, presets, transfer;
    auto object = target();
    object.insert(QStringLiteral("future"), QJsonArray { true, 12 });
    const auto source = transfer.filePath(QStringLiteral("import.json"));
    writeBytes(source, QJsonDocument(object).toJson());
    TargetManagerController manager(presets.path(), active.path());
    manager.importFile(QUrl::fromLocalFile(source));
    QVERIFY(QDir(active.path()).entryList({ QStringLiteral("*.json") }, QDir::Files).isEmpty());
    QVERIFY(manager.save());
    const auto saved = active.filePath(QStringLiteral("disabled/raw.json"));
    QCOMPARE(QJsonDocument::fromJson(readBytes(saved)).object(), object);
    QSignalSpy review(&manager, &TargetManagerController::exportReviewRequested);
    manager.request(QStringLiteral("export"));
    QCOMPARE(review.size(), 1);
    manager.acceptExport(review.first().first().toString());
    const auto exported = transfer.filePath(QStringLiteral("export.json"));
    manager.exportFile(QUrl::fromLocalFile(exported));
    QCOMPARE(QJsonDocument::fromJson(readBytes(exported)).object(), object);
    manager.request(QStringLiteral("toggle"));
    QVERIFY(manager.dirty());
    QVERIFY(manager.save());
    QVERIFY(QFileInfo::exists(active.filePath(QStringLiteral("raw.json"))));
    QVERIFY(!QFileInfo::exists(saved));
}

void TargetManagerTest::managerDiscardsEditsBeforeDuplicating()
{

    QTemporaryDir active, presets;
    writeBytes(active.filePath(QStringLiteral("raw.json")), QJsonDocument(target()).toJson());
    TargetManagerController manager(presets.path(), active.path());
    QSignalSpy ask(&manager, &TargetManagerController::discardRequested);
    manager.draft()->setValue({ QStringLiteral("displayName") }, QStringLiteral("Discard me"));
    manager.request(QStringLiteral("duplicate"));
    QCOMPARE(ask.size(), 1);
    manager.confirm(true); // A confirmation reply cannot consume a draft-resolution action.
    manager.request(QStringLiteral("new"));
    QCOMPARE(ask.size(), 1);
    manager.resolveDraft(QStringLiteral("cancel"));
    QCOMPARE(manager.draft()->stringValue({ QStringLiteral("displayName") }), QStringLiteral("Discard me"));
    manager.request(QStringLiteral("duplicate"));
    manager.resolveDraft(QStringLiteral("discard"));
    QCOMPARE(manager.draft()->stringValue({ QStringLiteral("displayName") }), QStringLiteral("Test host (copy)"));
    QVERIFY(manager.save());
    QVERIFY(QFileInfo::exists(active.filePath(QStringLiteral("disabled/raw_2.json"))));
    manager.draft()->setValue({ QStringLiteral("description") }, QStringLiteral("Saved before closing"));
    QSignalSpy closed(&manager, &TargetManagerController::closeReady);
    manager.request(QStringLiteral("close"));
    manager.resolveDraft(QStringLiteral("save"));
    QCOMPARE(closed.size(), 1);
    QVERIFY(!manager.dirty());
    QSignalSpy confirmation(&manager, &TargetManagerController::confirmationRequested);
    manager.request(QStringLiteral("delete"));
    QCOMPARE(confirmation.size(), 1);
    manager.resolveDraft(QStringLiteral("discard"));
    manager.request(QStringLiteral("new"));
    QCOMPARE(manager.draft()->stringValue({ QStringLiteral("displayName") }), QStringLiteral("Test host (copy)"));
    manager.confirm(false);
    QVERIFY(QFileInfo::exists(active.filePath(QStringLiteral("disabled/raw_2.json"))));
}

void TargetManagerTest::credentialHelpersStoreReferencesAndHandleDraftChanges()
{

    MemoryCredentials credentials;
    TargetDraft draft;
    draft.load(QJsonDocument(target()).toJson());
    CredentialController panel(&draft, &credentials);
    panel.addBinding(1, 0, QStringLiteral("Authorization"), QStringLiteral("demo"), QStringLiteral("secret-one"), { }, true);
    QTRY_VERIFY(!panel.busy());
    QVERIFY(credentials.values.isEmpty());
    QVERIFY(panel.dirty());
    panel.saveChanges([] { return QString(); }, [](QString error) { QVERIFY(error.isEmpty()); });
    QTRY_VERIFY(!panel.busy());
    QCOMPARE(credentials.values.value(QStringLiteral("demo")), QStringLiteral("secret-one"));
    QCOMPARE(ConfigJson::get(draft.document(),
                 { QStringLiteral("request"), QStringLiteral("headers"), QStringLiteral("Authorization") })
                 .toString(),
        QStringLiteral("Bearer ${WALLET:demo}"));
    QVERIFY(!draft.bytes().contains("secret-one"));
    credentials.values.insert(QStringLiteral("other"), QStringLiteral("secret-two"));
    panel.useBinding(0, QStringLiteral("other"), {}, {}, false);
    draft.setValue({ QStringLiteral("description") }, QStringLiteral("Changed while waiting"));
    QTRY_VERIFY(!panel.busy());
    QVERIFY(!draft.bytes().contains("WALLET:other"));
    QVERIFY(panel.message().contains(QStringLiteral("draft changed")));
    panel.useBinding(0, QStringLiteral("other"), { }, { }, false);
    draft.load(QJsonDocument(target()).toJson());
    panel.reset();
    QTRY_VERIFY(!panel.busy());
    QVERIFY(panel.message().isEmpty());
    QVERIFY(!draft.bytes().contains("WALLET:other"));
    draft.setBodyType(QStringLiteral("json"));
    panel.addBinding(0, 4, QStringLiteral("token"), QStringLiteral("demo"), { }, { }, false);
    QTRY_VERIFY(!panel.busy());
    QCOMPARE(
        ConfigJson::get(draft.document(),
            { QStringLiteral("request"), QStringLiteral("body"), QStringLiteral("value"), QStringLiteral("token") })
            .toString(),
        QStringLiteral("${WALLET:demo}"));
}

void TargetManagerTest::sharedDiagnostics()
{
    using namespace Qt::StringLiterals;
    QTemporaryDir active, presets;
    const auto bad = active.filePath(u"a.json"_s);
    const auto good = active.filePath(u"b.json"_s);
    writeBytes(bad, QJsonDocument(target(QUrl(u"relative/path"_s))).toJson());
    writeBytes(good, QJsonDocument(target()).toJson());
    const auto runtime = TargetRegistry(presets.path(), active.path()).loadTargets();
    QCOMPARE(runtime.targets.size(), 1);
    QCOMPARE(runtime.diagnostics.size(), 1);
    QCOMPARE(runtime.diagnostics.first().filePath, bad);
    QCOMPARE(runtime.diagnostics.first().code, u"request.url.invalid"_s);
    TargetFileStore store(presets.path(), active.path());
    const auto entries = store.entries();
    QCOMPARE(entries.first().problems(), TargetDiagnostic::messages(runtime.diagnostics));
    QVERIFY(entries.last().diagnostics.isEmpty());
    QCOMPARE(store.save(good, readBytes(good), entries.last().revision), QString());

    TargetDraft draft;
    draft.load(readBytes(bad));
    QCOMPARE(draft.problems(), entries.first().problems());
    draft.setValue({u"id"_s}, QString());
    draft.setValue({u"response"_s}, false);
    QCOMPARE(draft.diagnostics().size(), 3);
    QCOMPARE(draft.diagnostics().last().jsonPath, u"/response"_s);
    draft.load(readBytes(good));
    draft.setValue({u"response"_s, u"url"_s}, QJsonObject{{u"type"_s, u"regex"_s}, {u"pattern"_s, false}});
    QCOMPARE(draft.diagnostics().size(), 1);
    QCOMPARE(draft.diagnostics().first().jsonPath, u"/response/url/pattern"_s);
    draft.load(readBytes(good));
    draft.setValue({u"accept"_s, u"extensions"_s}, QStringList(500, u"a/b"_s));
    QCOMPARE(draft.diagnostics().size(), 201);
    QCOMPARE(draft.diagnostics().last().code, u"format.truncated"_s);
    QVERIFY(!draft.parsed().valid);
    draft.removeField({u"accept"_s});
    QVERIFY(draft.parsed().valid);
}

void TargetManagerTest::invalidDefinitionsDoNotBlockValidTargets()
{
    QTemporaryDir active, presets;
    TargetFileStore store(presets.path(), active.path());
    const auto goodPath = active.filePath(QStringLiteral("a-valid.json"));
    const auto otherPath = active.filePath(QStringLiteral("b-invalid.json"));
    const auto bytes = QJsonDocument(target()).toJson();
    writeBytes(goodPath, bytes);
    auto invalid = target();
    auto request = invalid.value(QStringLiteral("request")).toObject();
    request.insert(QStringLiteral("method"), QStringLiteral("GET"));
    invalid.insert(QStringLiteral("request"), request);
    writeBytes(otherPath, QJsonDocument(invalid).toJson());
    auto entries = store.entries();
    QCOMPARE(entries.size(), 2);
    QVERIFY(entries.first().diagnostics.isEmpty());
    QVERIFY(!entries.last().diagnostics.isEmpty());
    QCOMPARE(store.save(goodPath, bytes, entries.first().revision), QString { });
    writeBytes(otherPath, bytes); // A valid duplicate is ignored by the runtime.
    entries = store.entries();
    QVERIFY(entries.first().diagnostics.isEmpty());
    QVERIFY(entries.last().problems().join(QLatin1Char('\n')).contains(QStringLiteral("already defined")));
    QVERIFY(!store.save(otherPath, bytes, entries.last().revision).isEmpty());
    const auto runtime = TargetRegistry(presets.path(), active.path()).loadTargets();
    QCOMPARE(runtime.targets.size(), 1);
    QCOMPARE(runtime.diagnostics.size(), 1);
    QCOMPARE(runtime.diagnostics.first().filePath, otherPath);
}

void TargetManagerTest::listResetExposesOldDataBeforeReplacement()
{
    TargetListModel model;
    TargetFileStore::Entry entry;
    entry.path = QStringLiteral("old.json");
    entry.object = target();
    model.setEntries({ entry });
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    int observed = 0;
    connect(&model, &QAbstractItemModel::modelAboutToBeReset, this, [&]() {
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.pathAt(0), QStringLiteral("old.json"));
        ++observed;
    });
    model.setEntries({ });
    QCOMPARE(observed, 1);
    QCOMPARE(model.rowCount(), 0);
}

void TargetManagerTest::managerPresetAndDraftActions()
{
    QTemporaryDir root, presets;
    const auto source = presets.filePath(QStringLiteral("raw.json"));
    const auto original = QJsonDocument(target()).toJson();
    writeBytes(source, original);
    TargetManagerController manager(presets.path(), root.filePath(QStringLiteral("targets")));
    const auto active = manager.selectedPath();
    QVERIFY(QFileInfo(active).isSymLink());
    QVERIFY(!manager.draft()->editable());
    manager.request(QStringLiteral("customize"));
    manager.draft()->setValue({ QStringLiteral("displayName") }, QStringLiteral("Custom"));
    QVERIFY(manager.save());
    QVERIFY(!QFileInfo(active).isSymLink());
    QCOMPARE(readBytes(source), original);
    manager.request(QStringLiteral("restore"));
    manager.confirm(true);
    QVERIFY(!QFileInfo(active).isSymLink());
    QVERIFY(manager.save());
    QVERIFY(QFileInfo(active).isSymLink());
    QSignalSpy confirmation(&manager, &TargetManagerController::confirmationRequested);
    manager.request(QStringLiteral("delete"));
    QCOMPARE(confirmation.size(), 0);
    QVERIFY(!manager.dirty());
    manager.request(QStringLiteral("toggle"));
    QVERIFY(QFileInfo(active).isSymLink());
    QVERIFY(manager.save());
    QVERIFY(!QFileInfo(active).isSymLink());
    QCOMPARE(manager.selectedPath(), source);
    QCOMPARE(readBytes(source), original);
    manager.request(QStringLiteral("new"));
    QVERIFY(manager.dirty());
    QVERIFY(manager.selectedPath().contains(QStringLiteral("/disabled/")));
    QVERIFY(manager.save());
    const auto saved = manager.selectedPath();
    QVERIFY(QFileInfo(saved).isFile());
    QSignalSpy fileDialog(&manager, &TargetManagerController::fileDialogRequested);
    manager.request(QStringLiteral("export"));
    manager.acceptExport(ConfigJson::text(manager.draft()->document()));
    QCOMPARE(fileDialog.size(), 1);
    const QUrl destination(fileDialog.first().at(1).toString());
    QVERIFY(destination.isLocalFile());
    QVERIFY(QFileInfo(destination.toLocalFile()).absolutePath() != QLatin1StringView("/"));
    manager.cancelExport();
    manager.draft()->setRawText(QStringLiteral("{broken"));
    QVERIFY(manager.save()); // Disabled malformed drafts stay repairable.
    manager.request(QStringLiteral("toggle"));
    QVERIFY(manager.dirty());
    QVERIFY(!manager.save());
    QCOMPARE(manager.selectedPath(), saved);
    QVERIFY(QFileInfo(saved).exists());
}

void TargetManagerTest::runnerReplacementSurvivesSignals_data()
{
    QTest::addColumn<QString>("stage");
    for (const auto& stage : { "busy", "credentials", "preparing", "prepared", "preview", "completed" })
        QTest::newRow(stage) << QString::fromLatin1(stage);
}

void TargetManagerTest::runnerReplacementSurvivesSignals()
{
    QFETCH(QString, stage);
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({ 200, "OK", "text/plain", {}, QByteArray("https://example.test/result") });
    MemoryCredentials credentials;
    UploadTestRunner runner(nullptr, &credentials);
    QSignalSpy previews(&runner, &UploadTestRunner::previewReady);
    QSignalSpy completed(&runner, &UploadTestRunner::completed);
    bool replaced = false;
    auto replace = [&]() {
        if (replaced) return;
        replaced = true;
        runner.cancel();
        runner.start(target(server.url()), {}, true);
    };
    connect(&runner, &UploadTestRunner::busyChanged, &runner, [&](bool busy) {
        if (busy && stage == QLatin1StringView("busy")) replace();
    });
    connect(&runner, &UploadTestRunner::message, &runner, [&](const QString& text) {
        if ((stage == QLatin1StringView("credentials") && text.startsWith(QLatin1StringView("Resolving")))
            || (stage == QLatin1StringView("preparing") && text.startsWith(QLatin1StringView("Preparing")))
            || (stage == QLatin1StringView("prepared") && text.startsWith(QLatin1StringView("Prepared")))) replace();
    });
    connect(&runner, &UploadTestRunner::previewReady, &runner, [&](const QString&) {
        if (stage == QLatin1StringView("preview")) replace();
    });
    connect(&runner, &UploadTestRunner::completed, &runner, [&](const UploadResult&) {
        if (stage == QLatin1StringView("completed")) replace();
    });
    runner.start(target(server.url()), {}, stage == QLatin1StringView("preview"));
    QTRY_VERIFY(replaced);
    QTRY_VERIFY(!runner.busy());
    QCOMPARE(previews.size(), stage == QLatin1StringView("preview") ? 2 : 1);
    QCOMPARE(completed.size(), stage == QLatin1StringView("completed") ? 1 : 0);
    QCOMPARE(server.requests().size(), stage == QLatin1StringView("completed") ? 1 : 0);
    QVERIFY(QFileInfo::exists(runner.previewPath()));
}

void TargetManagerTest::runnerIgnoresRetiredCredentialCallbacks()
{
    DeferredCredentials credentials;
    UploadTestRunner runner(nullptr, &credentials);
    QSignalSpy previews(&runner, &UploadTestRunner::previewReady);
    runner.start(target(), {}, false);
    QCOMPARE(credentials.reads.size(), 1);
    runner.cancel();
    runner.start(target(), {}, false);
    QCOMPARE(credentials.reads.size(), 2);
    credentials.reads.at(0)({}, QStringLiteral("obsolete failure"));
    QVERIFY(runner.busy());
    credentials.reads.at(1)({}, QStringLiteral("current failure"));
    QVERIFY(!runner.busy());
    QCOMPARE(previews.size(), 0);
}

void TargetManagerTest::credentialResetRetiresOperations()
{
    DeferredCredentials credentials;
    TargetDraft draft;
    draft.load(QJsonDocument(target()).toJson());
    CredentialController panel(&draft, &credentials);
    panel.check();
    QVERIFY(panel.busy());
    panel.reset();
    QVERIFY(!panel.busy());
    panel.check();
    credentials.reads.at(0)({}, QStringLiteral("obsolete"));
    QVERIFY(panel.busy());
    QVERIFY(panel.message().isEmpty());
    credentials.reads.at(1)({}, {});
    QVERIFY(!panel.busy());
    panel.addBinding(1, 0, {}, QStringLiteral("demo"), QStringLiteral("secret"), {}, true);
    panel.saveChanges([] { return QString(); }, [](QString) { QFAIL("Obsolete callback"); });
    panel.reset();
    draft.load(QJsonDocument(target()).toJson());
    panel.remove(QStringLiteral("demo"));
    panel.saveChanges([] { return QString(); }, [](QString error) { QVERIFY(error.isEmpty()); });
    credentials.writes.at(0)({});
    QVERIFY(panel.busy());
    QVERIFY(!draft.bytes().contains("WALLET:demo"));
    credentials.writes.at(1)({});
    QVERIFY(!panel.busy());
    QVERIFY(!panel.dirty());
}

void TargetManagerTest::exportCancellationRetiresSnapshot()
{
    QTemporaryDir active, presets, transfer;
    writeBytes(active.filePath(QStringLiteral("raw.json")), QJsonDocument(target()).toJson());
    TargetManagerController manager(presets.path(), active.path());
    QSignalSpy review(&manager, &TargetManagerController::exportReviewRequested);
    const auto destination = QUrl::fromLocalFile(transfer.filePath(QStringLiteral("out.json")));
    manager.request(QStringLiteral("export"));
    manager.cancelExport();
    manager.acceptExport(review.last().first().toString());
    manager.exportFile(destination);
    QVERIFY(!QFileInfo::exists(destination.toLocalFile()));
    manager.request(QStringLiteral("export"));
    manager.acceptExport(review.last().first().toString());
    manager.request(QStringLiteral("new")); // Selection stays fixed while the chooser owns the snapshot.
    QVERIFY(!manager.dirty());
    manager.cancelExport();
    manager.exportFile(destination);
    QVERIFY(!QFileInfo::exists(destination.toLocalFile()));
    manager.request(QStringLiteral("export"));
    manager.acceptExport(review.last().first().toString());
    manager.exportFile(QUrl::fromLocalFile(active.filePath(QStringLiteral("blocked.json"))));
    manager.exportFile(destination); // A failed write attempt cannot replay the old snapshot.
    QVERIFY(!QFileInfo::exists(destination.toLocalFile()));
    manager.request(QStringLiteral("export"));
    manager.acceptExport(review.last().first().toString());
    manager.exportFile(destination);
    QVERIFY(QFileInfo::exists(destination.toLocalFile()));
}

void TargetManagerTest::resettingPreviewRemovesOwnedFiles_data()
{
    QTest::addColumn<bool>("preprocess");
    QTest::newRow("staged") << false;
    QTest::newRow("processed") << true;
}

void TargetManagerTest::resettingPreviewRemovesOwnedFiles()
{
    QFETCH(bool, preprocess);
    QTemporaryDir files;
    const auto source = writeTempFile(files, QStringLiteral("sample.txt"), QByteArray("original"));
    auto object = target();
    if (preprocess) {
        object.insert(QStringLiteral("preUpload"), QJsonArray { QJsonObject {
            { QStringLiteral("mime"), QJsonArray { QStringLiteral("*/*") } },
            { QStringLiteral("fileHandling"), QStringLiteral("inplace_copy") },
            { QStringLiteral("commands"), QJsonArray { commandObject({ pythonExecutable(),
                fixtureScriptPath(QStringLiteral("append_text.py")), QStringLiteral("${FILE}"), QStringLiteral("prepared") }) } }
        } });
    }
    TargetDraft draft;
    draft.load(QJsonDocument(object).toJson());
    MemoryCredentials credentials;
    TestController controller(&draft, &credentials);
    controller.setFile(source);
    controller.start(true);
    QTRY_VERIFY(!controller.busy());
    const auto first = controller.preview();
    QVERIFY(QFileInfo::exists(first));
    controller.start(true);
    QVERIFY(!QFileInfo::exists(first));
    QTRY_VERIFY(!controller.busy());
    const auto second = controller.preview();
    QVERIFY(QFileInfo::exists(second));
    controller.reset();
    QVERIFY(controller.preview().isEmpty());
    QVERIFY(!QFileInfo::exists(second));
}

void TargetManagerTest::saveAndDiscardWalletChanges()
{
    using namespace Qt::StringLiterals;
    QTemporaryDir active, presets;
    const auto path = active.filePath(u"raw.json"_s);
    const auto original = QJsonDocument(target()).toJson();
    writeBytes(path, original);
    MemoryCredentials wallet;
    wallet.values.insert(u"a"_s, u"previous"_s);
    const auto initial = wallet.values;
    TargetManagerController manager(presets.path(), active.path(), nullptr, &wallet);
    QSignalSpy errors(&manager, &TargetManagerController::error);
    QSignalSpy closed(&manager, &TargetManagerController::closeReady);
    auto* panel = manager.credentials();
    auto stage = [&]() {
        panel->addBinding(1, 0, {}, u"a"_s, u"updated"_s, {}, true);
        panel->addBinding(0, 0, u"X-Other"_s, u"b"_s, u"second"_s, {}, true);
        QVERIFY(manager.actions().value(u"save"_s).toBool());
        QCOMPARE(wallet.values, initial);
        QCOMPARE(readBytes(path), original);
    };
    stage();
    manager.request(u"reload"_s);
    manager.resolveDraft(u"discard"_s);
    QVERIFY(!manager.dirty());
    stage();
    manager.request(u"save"_s);
    manager.confirm(false);
    QVERIFY(manager.dirty());
    QCOMPARE(wallet.values, initial);
    wallet.failKey = u"b"_s;
    manager.request(u"close"_s);
    manager.resolveDraft(u"save"_s);
    manager.confirm(true);
    QVERIFY(manager.saving());
    manager.request(u"reload"_s);
    QTRY_VERIFY(!manager.saving());
    QCOMPARE(errors.size(), 1);
    QCOMPARE(closed.size(), 0);
    QCOMPARE(wallet.values, initial);
    QCOMPARE(readBytes(path), original);
    QVERIFY(manager.dirty());

    wallet.failKey.clear();
    manager.request(u"toggle"_s);
    const auto disabled = active.filePath(u"disabled/raw.json"_s);
    QVERIFY(QDir().mkpath(active.filePath(u"disabled"_s)));
    writeBytes(disabled, "occupied");
    manager.request(u"save"_s);
    manager.confirm(true);
    QTRY_VERIFY(!manager.saving());
    QCOMPARE(errors.size(), 2);
    QCOMPARE(wallet.values, initial);
    QCOMPARE(readBytes(path), original);
    QCOMPARE(readBytes(disabled), QByteArray("occupied"));
    QVERIFY(QFile::remove(disabled));
    manager.request(u"close"_s);
    manager.resolveDraft(u"save"_s);
    manager.confirm(true);
    QCOMPARE(closed.size(), 0);
    QTRY_COMPARE(closed.size(), 1);
    QVERIFY(!QFileInfo::exists(path));
    QVERIFY(readBytes(disabled).contains("Bearer ${WALLET:a}"));
    QVERIFY(!readBytes(disabled).contains("updated"));
    QCOMPARE(wallet.values.value(u"a"_s), u"updated"_s);
    QCOMPARE(wallet.values.value(u"b"_s), u"second"_s);
    QVERIFY(!manager.dirty());

    const auto bytes = readBytes(disabled);
    panel->remove(u"a"_s);
    QVERIFY(manager.dirty());
    QVERIFY(wallet.values.contains(u"a"_s));
    manager.request(u"discard"_s);
    manager.confirm(true);
    QVERIFY(!manager.dirty());
    QVERIFY(wallet.values.contains(u"a"_s));
    panel->remove(u"a"_s);
    manager.request(u"save"_s);
    manager.confirm(true);
    QTRY_VERIFY(!manager.saving());
    QVERIFY(!wallet.values.contains(u"a"_s));
    QCOMPARE(readBytes(disabled), bytes);
    panel->useBinding(0, u"a"_s, u"replacement"_s, {}, true);
    manager.request(u"save"_s);
    manager.confirm(true);
    writeBytes(disabled, bytes + '\n');
    QTRY_VERIFY(!manager.saving());
    QCOMPARE(errors.size(), 3);
    QVERIFY(!wallet.values.contains(u"a"_s));
    QVERIFY(manager.dirty());
}

void TargetManagerTest::credentialBindingLocations()
{
    TargetDraft draft;
    MemoryCredentials credentials;
    CredentialController panel(&draft, &credentials);
    using namespace Qt::StringLiterals;
    struct Case {
        int location;
        QString body;
        QStringList path;
        QString expression;
    };
    const QList<Case> cases {
        { 0, {}, { u"headers"_s, u"X-Key"_s }, u"${WALLET:old}"_s },
        { 0, {}, { u"headers"_s, u"AUTHORIZATION"_s }, u"bEaReR  ${WALLET:old}"_s },
        { 1, {}, { u"query"_s, u"api.key"_s }, u"${WALLET:old}"_s },
        { 2, u"multipart"_s, { u"body"_s, u"fields"_s, u"token"_s }, u"${WALLET:old}"_s },
        { 3, u"form_urlencoded"_s, { u"body"_s, u"fields"_s, u"token"_s }, u"${WALLET:old}"_s },
        { 4, u"json"_s, { u"body"_s, u"value"_s, u"0"_s, u"a/b~c"_s }, u"Token ${WALLET:old}"_s },
        { 5, {}, { u"url"_s }, u"https://example.invalid/?id=${WALLET:old}"_s },
    };
    for (const auto& test : cases) {
        draft.load(QJsonDocument(target()).toJson());
        if (!test.body.isEmpty()) draft.setBodyType(test.body);
        if (test.location == 4) draft.setJsonBody(u"[{}]"_s);
        const auto path = QStringList { u"request"_s } + test.path;
        draft.setField(path, test.expression);
        QCOMPARE(panel.bindings().size(), 1);
        QCOMPARE(panel.bindings().first().toMap().value(u"location"_s).toInt(), test.location);
        const auto before = draft.bytes();
        panel.useBinding(0, u"old"_s, u"dummy"_s, {}, true);
        QTRY_VERIFY(!panel.busy());
        QCOMPARE(draft.bytes(), before);
        credentials.values.insert(u"new"_s, u"replacement"_s);
        panel.useBinding(0, u"new"_s, {}, {}, false);
        QTRY_VERIFY(!panel.busy());
        QCOMPARE(draft.stringValue(path), QString(test.expression).replace(u"WALLET:old"_s, u"WALLET:new"_s));
        panel.unlink(0);
        QCOMPARE(panel.bindings().isEmpty(), test.location < 4);
    }

    draft.load(QJsonDocument(target()).toJson());
    const QStringList auth { u"request"_s, u"headers"_s, u"Authorization"_s };
    draft.setField(auth, u"Basic ${WALLET:account}"_s);
    panel.useBinding(0, u"account"_s, u"dummy"_s, u"user"_s, true);
    QTRY_VERIFY(!panel.busy());
    panel.saveChanges([] { return QString(); }, [](QString error) { QVERIFY(error.isEmpty()); });
    QTRY_VERIFY(!panel.busy());
    QCOMPARE(credentials.values.value(u"account"_s), QString::fromLatin1(QByteArray("user:dummy").toBase64()));
    QCOMPARE(draft.stringValue(auth), u"Basic ${WALLET:account}"_s);

    draft.setField(auth, u"Token ${WALLET:a} ${WALLET:b} ${WALLET:a}"_s);
    QCOMPARE(panel.bindings().size(), 2);
    panel.useBinding(0, u"new"_s, {}, {}, false);
    QTRY_VERIFY(!panel.busy());
    panel.unlink(0);
    QCOMPARE(draft.stringValue(auth), u"Token ${WALLET:new} ${WALLET:b} ${WALLET:new}"_s);
}

void TargetManagerTest::credentialFieldsRespectPlacementAndCase()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({200, "OK", "text/plain", {}, "https://files.example/result"});
    TargetDraft draft;
    draft.load(QJsonDocument(target(server.url())).toJson());
    MemoryCredentials credentials;
    CredentialController panel(&draft, &credentials);
    const QStringList headers {QStringLiteral("request"), QStringLiteral("headers")};
    draft.setField(headers, QJsonObject{{QStringLiteral("authorization"), QStringLiteral("old")}});
    panel.addBinding(1, 0, {}, QStringLiteral("demo"), QStringLiteral("blocked"), {}, true);
    QVERIFY(!panel.busy());
    QVERIFY(credentials.values.isEmpty());
    QCOMPARE(draft.stringValue(headers + QStringList { QStringLiteral("authorization") }), QStringLiteral("old"));
    draft.setField(headers, QJsonObject{{QStringLiteral("authorization"), QStringLiteral("Bearer ${WALLET:demo}")}});
    const auto original = draft.bytes();
    panel.useBinding(0, QStringLiteral("demo"), QStringLiteral("fresh"), {}, true);
    QTRY_VERIFY(!panel.busy());
    QCOMPARE(draft.bytes(), original);
    panel.saveChanges([] { return QString(); }, [](QString error) { QVERIFY(error.isEmpty()); });
    QTRY_VERIFY(!panel.busy());
    const auto updated = ConfigJson::get(draft.document(), headers).toObject();
    QCOMPARE(updated.size(), 1);
    QCOMPARE(updated.value(QStringLiteral("authorization")).toString(), QStringLiteral("Bearer ${WALLET:demo}"));
    UploadTestRunner runner(nullptr, &credentials);
    runner.start(draft.document(), {}, false);
    QTRY_VERIFY(!runner.busy());
    QCOMPARE(server.requests().size(), 1);
    QCOMPARE(server.requests().first().headers.value("authorization"), QByteArray("Bearer fresh"));
    panel.unlink(0);
    QVERIFY(ConfigJson::get(draft.document(), headers).toObject().isEmpty());
    draft.setField(headers, QJsonObject{{QStringLiteral("Authorization"), QStringLiteral("a")},
        {QStringLiteral("authorization"), QStringLiteral("b")}});
    QVERIFY(!draft.problems().isEmpty());
    draft.removeField(headers);
    draft.setBodyType(QStringLiteral("json"));
    for (const auto& text : {QStringLiteral("null"), QStringLiteral("\"abc\""), QStringLiteral("[1,2]")}) {
        draft.setJsonBody(text);
        QVERIFY(draft.problems().isEmpty());
        const auto before = draft.bytes();
        panel.addBinding(0, 4, QStringLiteral("0"), QStringLiteral("demo"), {}, {}, false);
        panel.addBinding(0, 2, QStringLiteral("token"), QStringLiteral("demo"), {}, {}, false);
        QVERIFY(!panel.busy());
        QCOMPARE(draft.bytes(), before);
    }
}

void TargetManagerTest::redactStructuredSecretsAndEncodedQueries()
{
    HttpCaptureServer server;
    QVERIFY(server.start());
    server.enqueueResponse({200, "phrase-secret", "text/plain", {},
        "https://example.test/result"});
    TargetDraft draft;
    draft.load(QJsonDocument(target(server.url())).toJson());
    draft.setBodyType(QStringLiteral("json"));
    draft.setJsonBody(QStringLiteral(R"({"password":123456,"tokens":["phrase-secret",{"nested":"nested-secret"}]})"));
    draft.setField({QStringLiteral("request"), QStringLiteral("query"), QStringLiteral("token")},
        QStringLiteral("${WALLET:test}"));
    QVERIFY(draft.problems().isEmpty());
    QStringList replaced;
    const auto exported = QJsonDocument(TargetFileStore::portable(draft.document(), &replaced)).toJson();
    QCOMPARE(replaced.size(), 2);
    ParsedTargetConfig parsed;
    QVERIFY(TargetConfigParser::parse(draft.document(), &parsed));
    const auto secrets = CredentialStore::secretValues(parsed.request, {});
    for (const auto& value : {QStringLiteral("123456"), QStringLiteral("phrase-secret"), QStringLiteral("nested-secret")}) {
        QVERIFY(!exported.contains(value.toUtf8()));
        QVERIFY(secrets.contains(value));
    }
    QCOMPARE(CredentialStore::redact(QStringLiteral("eee"), {QStringLiteral("e")}), QStringLiteral("[redacted]"));
    MemoryCredentials credentials;
    credentials.values.insert(QStringLiteral("test"), QStringLiteral("alpha beta/xyz"));
    TestController controller(&draft, &credentials);
    controller.start(false);
    QTRY_VERIFY(!controller.busy());
    QCOMPARE(controller.status(), 200);
    QCOMPARE(server.requests().size(), 1);
    QVERIFY(server.requests().first().path.contains("alpha%20beta%2Fxyz"));
    QVERIFY(!controller.diagnostics().contains(QStringLiteral("phrase-secret")));
    QVERIFY(!controller.diagnostics().contains(QStringLiteral("nested-secret")));
    QVERIFY(!controller.diagnostics().contains(QStringLiteral("123456")));
    QVERIFY(!controller.diagnostics().contains(QStringLiteral("alpha")));
    server.close();
    controller.start(false);
    QTRY_VERIFY(!controller.busy());
    QCOMPARE(controller.status(), 0);
    QVERIFY(!controller.diagnostics().contains(QStringLiteral("alpha")));
}

void TargetManagerTest::targetFileBoundaries()
{
    QTemporaryDir active, presets;
    const auto pipe = active.filePath(QStringLiteral("pipe.json"));
    QCOMPARE(::mkfifo(QFile::encodeName(pipe).constData(), 0600), 0);
    const auto large = active.filePath(QStringLiteral("large.json"));
    writeBytes(large, QByteArray(TargetRegistry::maxTargetBytes + 1, 'x'));
    TargetFileStore store(presets.path(), active.path());
    const auto entries = store.entries();
    QCOMPARE(entries.size(), 2);
    TargetManagerController manager(presets.path(), active.path());
    QSignalSpy errors(&manager, &TargetManagerController::error);
    for (const auto& entry : entries) {
        QVERIFY(!entry.diagnostics.isEmpty());
        QVERIFY(entry.bytes.isEmpty());
        QCOMPARE(TargetFileStore::revision(entry.path), entry.revision);
        manager.importFile(QUrl::fromLocalFile(entry.path));
        QVERIFY(!store.save(entry.path, QJsonDocument(target()).toJson(), entry.revision).isEmpty());
    }
    QCOMPARE(errors.size(), 2);
}

void TargetManagerTest::relativeLinksKeepDestination()
{
    QTemporaryDir root, presets;
    const auto active = root.filePath(QStringLiteral("targets"));
    QVERIFY(QDir().mkpath(active));
    const auto source = root.filePath(QStringLiteral("custom.json"));
    writeBytes(source, QJsonDocument(target()).toJson());
    const auto link = active + QStringLiteral("/custom.json");
    QCOMPARE(::symlink("../custom.json", QFile::encodeName(link).constData()), 0);
    TargetFileStore store(presets.path(), active);
    const auto disabled = active + QStringLiteral("/disabled/custom.json");
    QVERIFY(store.setEnabled(store.read(link, TargetFileStore::Kind::Active), false).isEmpty());
    QVERIFY(QFileInfo(disabled).isSymLink());
    QCOMPARE(QFileInfo(disabled).canonicalFilePath(), source);
    QVERIFY(store.setEnabled(store.read(disabled, TargetFileStore::Kind::Disabled), true).isEmpty());
    QCOMPARE(QFileInfo(link).canonicalFilePath(), source);
    TargetManagerController manager(presets.path(), active);
    manager.request(QStringLiteral("delete"));
    manager.confirm(false);
    QVERIFY(!manager.dirty());
    manager.request(QStringLiteral("delete"));
    manager.confirm(true);
    QVERIFY(manager.dirty());
    QVERIFY(QFileInfo(link).isSymLink());
    QVERIFY(manager.save());
    QVERIFY(!QFileInfo(link).isSymLink());
    QVERIFY(QFileInfo::exists(source));
}

void TargetManagerTest::selectionAndSampleLifetime()
{
    QTemporaryDir active, presets;
    const auto first = active.filePath(QStringLiteral("first.json"));
    const auto second = active.filePath(QStringLiteral("second.json"));
    auto config = target();
    writeBytes(first, QJsonDocument(config).toJson());
    config.insert(QStringLiteral("id"), QStringLiteral("another_service"));
    config.insert(QStringLiteral("displayName"), QString());
    writeBytes(second, QJsonDocument(config).toJson());
    TargetManagerController manager(presets.path(), active.path());
    manager.setSearch(QStringLiteral("another_service"));
    QCOMPARE(manager.targets()->rowCount(), 1);
    QCOMPARE(manager.targets()->data(manager.targets()->index(0), TargetListModel::NameRole).toString(),
        QStringLiteral("another_service"));
    manager.request(QStringLiteral("select"), second);
    QCOMPARE(manager.title(), QStringLiteral("another_service"));
    auto* test = manager.test();
    test->start(true);
    QTRY_VERIFY(!test->busy());
    QVERIFY(!test->preview().isEmpty());
    test->setFile(first);
    QVERIFY(test->preview().isEmpty());
    test->start(true);
    QTRY_VERIFY(!test->busy());
    QVERIFY(!test->preview().isEmpty());
    manager.draft()->setValue({ QStringLiteral("description") }, QStringLiteral("new"));
    QVERIFY(test->preview().isEmpty());
    QVERIFY(manager.save());
    QCOMPARE(test->file(), first);
    manager.request(QStringLiteral("toggle"));
    QVERIFY(manager.dirty());
    QVERIFY(manager.save());
    QCOMPARE(manager.selectedPath(), active.filePath(QStringLiteral("disabled/second.json")));
    QCOMPARE(manager.selectedIndex(), 0);
    manager.request(QStringLiteral("toggle"));
    QVERIFY(manager.dirty());
    QVERIFY(manager.save());
    QCOMPARE(manager.selectedPath(), second);
    manager.setSearch({ });
    manager.request(QStringLiteral("select"), first);
    test->setFile(second);
    config.insert(QStringLiteral("displayName"), QStringLiteral("Changed externally"));
    writeBytes(second, QJsonDocument(config).toJson());
    manager.request(QStringLiteral("select"), second);
    QCOMPARE(manager.title(), QStringLiteral("Changed externally"));
    QVERIFY(test->file().isEmpty());
    manager.draft()->setValue({ QStringLiteral("displayName") }, QStringLiteral("Unsaved"));
    writeBytes(second, QJsonDocument(config).toJson() + '\n');
    QTRY_VERIFY(test->conflict());
    QVERIFY(manager.dirty());
    QCOMPARE(manager.title(), QStringLiteral("Unsaved *"));
    QVERIFY(!manager.actions().value(QStringLiteral("save")).toBool());
}

void TargetManagerTest::testFeedbackAndPointerSelection()
{
    TargetDraft draft;
    draft.load(QJsonDocument(target()).toJson());
    MemoryCredentials credentials;
    TestController panel(&draft, &credentials);
    const QStringList url { QStringLiteral("request"), QStringLiteral("url") };
    draft.setValue(url, QStringLiteral("this is not a URL"));
    panel.validate();
    QVERIFY(panel.summary().contains(QStringLiteral("/request/url")));
    draft.setValue(url, QStringLiteral("https://example.org/${ENV:PATH}"));
    panel.validate();
    QVERIFY(panel.summary().contains(QStringLiteral("placeholders")));
    draft.setValue(url, QStringLiteral("https://user:secret@example.org/path?token=hidden"));
    QCOMPARE(panel.destination(), QStringLiteral("https://example.org"));
    panel.setResponseBody(QStringLiteral(R"({"foo":"value"})"));
    auto* tree = panel.tree();
    const auto root = tree->index(0, 0);
    QVERIFY(!panel.canUsePointer(root));
    QVERIFY(panel.canUsePointer(tree->index(0, 0, root)));
    panel.setResponseBody(QStringLiteral(R"("string")"));
    QVERIFY(panel.canUsePointer(tree->index(0, 0)));
}

void TargetManagerTest::reviewRegressionCases()
{
    for (const auto &secret : { QStringLiteral("${ENV:USER}:literal-password"),
                              QStringLiteral("${WALLET:broken"), QStringLiteral("Bearer ${WALLET:key} suffix") }) {
        auto object = target();
        auto request = object.value(QStringLiteral("request")).toObject();
        request.insert(QStringLiteral("headers"), QJsonObject{{QStringLiteral("Authorization"), secret}});
        object.insert(QStringLiteral("request"), request);
        QStringList replaced;
        const auto exported = TargetFileStore::portable(object, &replaced);
        QVERIFY(!QJsonDocument(exported).toJson().contains(secret.toUtf8()));
        QVERIFY(!replaced.isEmpty());
    }
    TargetDraft draft;
    draft.load(QJsonDocument(target()).toJson());
    QVERIFY(draft.problems().isEmpty());
    draft.setBodyType(QStringLiteral("multipart"));
    JsonRowsModel fields;
    fields.setMap(true);
    fields.setPath({QStringLiteral("request"), QStringLiteral("body"), QStringLiteral("fields")});
    fields.setDraft(&draft);
    fields.append(QStringLiteral("value"));
    QVERIFY(draft.hasFormErrors());
    draft.setBodyType(QStringLiteral("raw"));
    QVERIFY(!draft.hasFormErrors());
    QVERIFY(draft.problems().isEmpty());
    draft.setRawText(QStringLiteral("{broken"));
    QVERIFY(!draft.problems().isEmpty());
    draft.load(QJsonDocument(target()).toJson());
    QVERIFY(draft.problems().isEmpty());

    QTemporaryDir active, presets, transfer;
    const auto bytes = QJsonDocument(target()).toJson();
    const auto original = active.filePath(QStringLiteral("raw.json"));
    writeBytes(original, bytes);
    QVERIFY(QFile::link(active.path(), transfer.filePath(QStringLiteral("alias"))));
    TargetManagerController manager(presets.path(), active.path());
    QSignalSpy errors(&manager, &TargetManagerController::error);
    manager.request(QStringLiteral("export"));
    manager.acceptExport(QStringLiteral("{\"id\":\"overwrite\"}"));
    manager.exportFile(QUrl::fromLocalFile(transfer.filePath(QStringLiteral("alias/raw.json"))));
    QCOMPARE(errors.size(), 1);
    QCOMPARE(readBytes(original), bytes);
}

void TargetManagerTest::productionDiagnosticsAreRedacted()
{
    const auto previous = qgetenv("IMSHARE_REDACTION_TEST");
    qputenv("IMSHARE_REDACTION_TEST", "environment-secret");
    const auto restore = qScopeGuard([previous]() {
        if (previous.isNull()) qunsetenv("IMSHARE_REDACTION_TEST");
        else qputenv("IMSHARE_REDACTION_TEST", previous);
    });
    HttpCaptureServer server;
    QVERIFY(server.start());
    auto object = target(server.url());
    auto request = object.value(QStringLiteral("request")).toObject();
    request.insert(QStringLiteral("headers"), QJsonObject{{QStringLiteral("Authorization"), QStringLiteral("Bearer ${WALLET:demo}")}, {QStringLiteral("X-Token"), QStringLiteral("${ENV:IMSHARE_REDACTION_TEST}")}});
    object.insert(QStringLiteral("request"), request);
    auto response = object.value(QStringLiteral("response")).toObject();
    response.insert(QStringLiteral("error"), QJsonObject{{QStringLiteral("type"), QStringLiteral("text_url")}});
    object.insert(QStringLiteral("response"), response);
    MemoryCredentials credentials;
    credentials.values.insert(QStringLiteral("demo"), QStringLiteral("private-token"));
    QTemporaryDir files;
    const auto file = writeTempFile(files, QStringLiteral("test.txt"), QByteArray("data"));
    for (bool success : {false, true}) {
        server.enqueueResponse({success ? 200 : 400, "OK", "text/plain", {{"X-Echo", "private-token environment-secret"}, {"Set-Cookie", "cookie-secret"}},
            success ? QByteArray("https://example.test/share") : QByteArray("invalid private-token environment-secret")});
        ShareJob job(QJsonDocument(object).toJson(), nullptr, &credentials);
        job.setAutoDelete(false);
        job.setData(QJsonObject{{QStringLiteral("url"), QUrl::fromLocalFile(file).toString()}});
        QSignalSpy done(&job, &KJob::result);
        job.start();
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(!job.errorText().contains(QStringLiteral("private-token")));
        QVERIFY(!job.errorText().contains(QStringLiteral("environment-secret")));
        QVERIFY(!QJsonDocument(job.output()).toJson().contains("environment-secret"));
        QVERIFY(!QJsonDocument(job.output()).toJson().contains("private-token"));
        QVERIFY(!QJsonDocument(job.output()).toJson().contains("cookie-secret"));
        QCOMPARE(job.error() == 0, success);
    }
}

QTEST_MAIN(TargetManagerTest)
#include "test_targetmanager.moc"
