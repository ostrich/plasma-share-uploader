#include "targetpickerdialog.h"
#include "sharejob.h"
#include "quicktestutils.h"
#include "testutils.h"
#include "httpcaptureserver.h"
#include <QApplication>
#include <QProcess>
#include <QQuickStyle>
#include <QSignalSpy>
#include <QtTest>

class PickerTest : public QObject {
    Q_OBJECT
private slots:
    void closingShareMenuKeepsWidgetHost()
    {
        QTemporaryDir files;
        const auto input = writeTempFile(files, QStringLiteral("input.txt"), QByteArray("body"));
        QWidget host;
        host.show();
        QVERIFY(QTest::qWaitForWindowExposed(&host));
        QQuickWindow menu;
        menu.setFlags(Qt::Popup);
        menu.setTransientParent(host.windowHandle());
        menu.show();
        menu.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&menu));
        menu.close();

        ShareJob job({ });
        job.setAutoDelete(false);
        job.setData({ { QStringLiteral("url"), QUrl::fromLocalFile(input).toString() } });
        job.start();
        QTRY_VERIFY(job.findChild<TargetPickerDialog*>());
        QCOMPARE(job.findChild<TargetPickerDialog*>()->window()->transientParent(), host.windowHandle());
    }
    void repeatedWindowsKeepHostSettingsAndCancelOnce()
    {
        const auto name = QCoreApplication::applicationName();
        const auto organization = QCoreApplication::organizationName();
        const auto paths = QCoreApplication::libraryPaths();
        QQuickWindow host;
        host.show();
        QVERIFY(QTest::qWaitForWindowExposed(&host));
        for (int i = 0; i < 8; ++i) {
            TargetPickerDialog picker({ }, { }, &host);
            QSignalSpy finished(&picker, &TargetPickerDialog::finished);
            QSignalSpy errors(&picker, &TargetPickerDialog::loadFailed);
            picker.open();
            QCOMPARE(errors.size(), 0);
            QVERIFY(picker.window());
            QPointer<QQuickWindow> window = picker.window();
            QCOMPARE(window->transientParent(), &host);
            QCOMPARE(window->modality(), Qt::WindowModal);
            QCOMPARE(window->type(), Qt::Dialog);
            QVERIFY(QTest::qWaitForWindowExposed(window));
            if (i % 2)
                QTest::keyClick(window, Qt::Key_Escape);
            else
                window->close();
            picker.reject();
            QCOMPARE(finished.size(), 1);
            QCOMPARE(finished.first().first().toBool(), false);
            QCOMPARE(QCoreApplication::applicationName(), name);
            QCOMPARE(QCoreApplication::organizationName(), organization);
            QCOMPARE(QCoreApplication::libraryPaths(), paths);
            const auto directory = qEnvironmentVariable("IMSHARE_SCREENSHOTS");
            if (i == 0 && !directory.isEmpty()) {
                window->show();
                QTest::qWait(30);
                QDir().mkpath(directory);
                QVERIFY(window->grabWindow().save(QDir(directory).filePath(QStringLiteral("picker-empty.png"))));
            }
        }
    }
    void deletingJobAndReloadingKeepWindowOwnership()
    {
        QTemporaryDir files;
        const auto input = writeTempFile(files, QStringLiteral("input.txt"), QByteArray("body"));
        QQuickWindow host;
        host.show();
        host.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&host));
        auto* job = new ShareJob({ });
        job->setAutoDelete(false);
        job->setData({ { QStringLiteral("url"), QUrl::fromLocalFile(input).toString() } });
        QSignalSpy finished(job, &KJob::result);
        job->start();
        QTRY_VERIFY(job->findChild<TargetPickerDialog*>());
        auto* picker = job->findChild<TargetPickerDialog*>();
        QPointer<QQuickWindow> oldWindow = picker->window();
        QCOMPARE(oldWindow->transientParent(), &host);
        picker->findChild<PickerController*>()->reload();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(oldWindow.isNull());
        QCOMPARE(finished.size(), 0);
        picker = job->findChild<TargetPickerDialog*>();
        QVERIFY(picker);
        QPointer<QQuickWindow> window = picker->window();
        QCOMPARE(window->transientParent(), &host);
        delete job;
        QVERIFY(window.isNull());
    }
    void preferredTargetRequiresConfirmation()
    {
        using namespace Qt::StringLiterals;
        TargetDefinition target;
        QVERIFY(TargetConfigParser::parse(rawTarget(QUrl(u"https://example.invalid/upload"_s)), &target.target));
        QList<TargetDefinition> targets;
        for (int i = 0; i < 12; ++i) {
            target.target.core.id = QString::number(i);
            targets.append(target);
        }
        AppPreferences settings;
        settings.preferredTarget = u"10"_s;
        settings.fetchFavicons = false;
        TargetPickerDialog picker(targets, {}, nullptr, nullptr, settings);
        QSignalSpy finished(&picker, &TargetPickerDialog::finished);
        picker.open();
        QVERIFY(picker.window());
        QVERIFY(QTest::qWaitForWindowExposed(picker.window()));
        QVERIFY(QTest::qWaitForWindowActive(picker.window()));
        QTRY_VERIFY(findQuickItem(picker.window(), u"pickerTarget10"_s));
        auto* current = findQuickItem(picker.window(), u"pickerTarget10"_s);
        QVERIFY(current->property("highlighted").toBool());
        QVERIFY(current->mapToScene(QPointF()).y() >= 0);
        QVERIFY(current->mapToScene(QPointF(0, current->height())).y() <= picker.window()->height());
        QCOMPARE(finished.size(), 0);
        QTest::keyClick(picker.window(), Qt::Key_Return);
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(picker.selectedTarget().id(), settings.preferredTarget);
    }
    void iconPreferences()
    {
        using namespace Qt::StringLiterals;
        HttpCaptureServer server;
        QVERIFY(server.start());
        server.enqueueResponse({ 200, "OK", "image/png", {}, tinyPng() });
        server.enqueueResponse({ 200, "OK", "image/png", {}, tinyPng() });
        TargetDefinition automatic;
        QVERIFY(TargetConfigParser::parse(rawTarget(server.url()), &automatic.target));
        auto explicitIcon = automatic;
        explicitIcon.target.core.id = u"explicit"_s;
        explicitIcon.target.core.icon = server.url(u"/custom.png"_s).toString();
        AppPreferences p;
        p.fetchFavicons = false;
        p.preferredTarget = explicitIcon.id();
        PickerController first({ automatic, explicitIcon }, {}, this, p);
        QCOMPARE(first.initialIndex(), 1);
        auto local = [](PickerController &picker, int index) {
            return QUrl(picker.data(picker.index(index), PickerController::IconRole).toString()).isLocalFile();
        };
        QTRY_VERIFY(local(first, 1));
        QCOMPARE(server.requests().size(), 1);
        QCOMPARE(server.requests().first().path, QByteArray("/custom.png"));
        QVERIFY(!local(first, 0));
        QVERIFY(TargetIconProvider::clearCache());
        p.fetchFavicons = true;
        p.fetchRemoteIcons = false;
        PickerController second({ automatic, explicitIcon }, {}, this, p);
        QTRY_VERIFY(local(second, 0));
        QVERIFY(!local(second, 1));
        QCOMPARE(server.requests().size(), 2);
        QCOMPARE(server.requests().last().path, QByteArray("/favicon.ico"));
        p.fetchFavicons = false;
        PickerController cached({ automatic, explicitIcon }, {}, this, p);
        QVERIFY(local(cached, 0));
        QVERIFY(TargetIconProvider::clearCache());
        PickerController offline({ automatic, explicitIcon }, {}, this, p);
        QVERIFY(!local(offline, 0));
        QVERIFY(!local(offline, 1));
        QTest::qWait(60);
        QCOMPARE(server.requests().size(), 2);
    }
    void automaticFaviconUsesOnlyOrigin()
    {
        HttpCaptureServer server;
        QVERIFY(server.start());
        server.enqueueResponse({ 200, "OK", "image/png", { }, tinyPng() });
        auto url = server.url(QStringLiteral("/private/upload"));
        url.setUserInfo(QStringLiteral("user:password"));
        url.setQuery(QStringLiteral("token=private"));
        url.setFragment(QStringLiteral("section"));
        TargetDefinition definition;
        QVERIFY(TargetConfigParser::parse(rawTarget(url), &definition.target));
        QTemporaryDir files;
        TargetIconProvider provider(nullptr, files.path(), files.path(), files.path());
        QStringList sources;
        auto record = [&](const QString& source) { sources.append(source); };
        provider.requestIcon(definition, this, record);
        QCOMPARE(sources, QStringList { QStringLiteral("image-x-generic") });
        definition.target.core.icon = QStringLiteral("document-send");
        provider.requestIcon(definition, this, record);
        QTRY_COMPARE(sources.size(), 4);
        QCOMPARE(server.requests().size(), 1);
        const auto& request = server.requests().first();
        QCOMPARE(request.method, QByteArray("GET"));
        QCOMPARE(request.path, QByteArray("/favicon.ico"));
        QVERIFY(!request.headers.contains("authorization"));
        QVERIFY(request.body.isEmpty());
        QCOMPARE(sources.at(2), sources.at(3));
        QVERIFY(QUrl(sources.last()).isLocalFile());
        const auto cached = sources.last();
        sources.clear();
        provider.requestIcon(definition, this, record);
        QCOMPARE(sources.last(), cached);
        QCOMPARE(server.requests().size(), 1);
    }
    void iconCacheAndCallbackLifetime()
    {
        HttpCaptureServer server;
        QVERIFY(server.start());
        server.enqueueResponse({ 200, "OK", "image/png", { }, tinyPng() });
        QTemporaryDir files;
        auto object = rawTarget(server.url());
        const auto local = writeTempFile(files, QStringLiteral("local.png"), tinyPng());
        object.insert(QStringLiteral("icon"), local);
        TargetDefinition definition;
        QVERIFY(TargetConfigParser::parse(object, &definition.target));
        TargetIconProvider provider(nullptr, files.filePath(QStringLiteral("system")),
            files.filePath(QStringLiteral("user")), files.filePath(QStringLiteral("cache")));
        QObject consumer;
        QStringList sources;
        provider.requestIcon(definition, &consumer, [&](const QString& source) { sources.append(source); });
        QCOMPARE(sources.size(), 1);
        QCOMPARE(QUrl(sources.first()).toLocalFile(), local);
        sources.clear();
        object.insert(QStringLiteral("icon"), server.url(QStringLiteral("/icon.png")).toString());
        QVERIFY(TargetConfigParser::parse(object, &definition.target));
        provider.requestIcon(definition, &consumer, [&](const QString& source) { sources.append(source); });
        QTRY_COMPARE(sources.size(), 2);
        QCOMPARE(server.requests().first().path, QByteArray("/icon.png"));
        QVERIFY(QUrl(sources.last()).isLocalFile());
        QCOMPARE(server.requests().size(), 1);
        sources.clear();
        provider.requestIcon(definition, &consumer, [&](const QString& source) { sources.append(source); });
        QVERIFY(QUrl(sources.last()).isLocalFile());
        QCOMPARE(server.requests().size(), 1);
        object.insert(QStringLiteral("icon"), server.url(QStringLiteral("/other.png")).toString());
        QVERIFY(TargetConfigParser::parse(object, &definition.target));
        server.enqueueResponse({ 200, "OK", "image/png", { }, tinyPng() });
        auto* temporary = new QObject;
        int calls = 0;
        provider.requestIcon(definition, temporary, [&](const QString&) { ++calls; });
        delete temporary;
        QTRY_COMPARE(server.requests().size(), 2);
        QTest::qWait(20);
        QCOMPARE(calls, 1); // Only the synchronous fallback before destruction.
    }
    void graphicsFailureIsReportedOnce()
    {
        TargetPickerDialog picker({ });
        QSignalSpy errors(&picker, &TargetPickerDialog::loadFailed);
        picker.open();
        QVERIFY(picker.window());
        picker.window()->sceneGraphError(QQuickWindow::ContextNotAvailable, QStringLiteral("Test context unavailable"));
        QCOMPARE(errors.size(), 1);
        QVERIFY(errors.first().first().toString().contains(QStringLiteral("Test context unavailable")));
        QVERIFY(!picker.window()->isVisible());
        picker.window()->sceneGraphError(QQuickWindow::ContextNotAvailable, QStringLiteral("Repeated failure"));
        QCOMPARE(errors.size(), 1);
    }
    void brokenQmlIsANormalJobError()
    {
        QProcess process;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("QT_QUICK_CONTROLS_STYLE"), QStringLiteral("MissingImshareTestStyle"));
        process.setProcessEnvironment(env);
        process.start(QCoreApplication::applicationFilePath(), { QStringLiteral("--broken-ui") });
        QVERIFY(process.waitForFinished(10000));
        QCOMPARE(process.exitStatus(), QProcess::NormalExit);
        QCOMPARE(process.exitCode(), 0);
    }
};
int main(int argc, char** argv)
{
    QTemporaryDir isolated;
    qputenv("XDG_CONFIG_HOME", isolated.filePath(QStringLiteral("config")).toUtf8());
    qputenv("XDG_CACHE_HOME", isolated.filePath(QStringLiteral("cache")).toUtf8());
    qputenv("XDG_STATE_HOME", isolated.filePath(QStringLiteral("state")).toUtf8());
    QDir().mkpath(isolated.filePath(QStringLiteral("config/plasma-share-uploader/targets")));
    QApplication app(argc, argv);
    if (app.arguments().contains(QStringLiteral("--broken-ui"))) {
        const auto path = writeTempFile(isolated, QStringLiteral("input.txt"), QByteArray("body"));
        ShareJob job({ });
        job.setAutoDelete(false);
        job.setData({ { QStringLiteral("url"), QUrl::fromLocalFile(path).toString() } });
        QObject::connect(&job, &KJob::result, &app, [&]() {
            app.exit(
                job.error() && job.errorText().contains(QStringLiteral("Could not load upload target picker")) ? 0 : 1);
        });
        QTimer::singleShot(5000, &app, [&]() { app.exit(2); });
        job.start();
        return app.exec();
    }
    PickerTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_picker.moc"
