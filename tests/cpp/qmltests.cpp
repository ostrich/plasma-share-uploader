#include "uploadhistory.h"
#include "memorycredentials.h"
#include "uifixture.h"
#include "quicktestutils.h"
#include "targetmanagercontroller.h"
#include "httpcaptureserver.h"
#include "testutils.h"
#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QStandardPaths>
#include <QFile>
#include <QInputMethodEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickTextDocument>
#include <QQuickWindow>
#include <QTextBlock>
#include <QTextLayout>
#include <QQuickStyle>
#include <QTemporaryDir>
#include <QtQuickTest/quicktest.h>
#include <QtQml/QQmlExtensionPlugin>

QQuickItem* UiFixture::findItem(QQuickWindow* window, const QString& name) { return findQuickItem(window, name); }
QStringList UiFixture::syntaxColors(QQuickItem* editor) const
{
    QStringList colors;
    auto* document = editor->property("textDocument").value<QQuickTextDocument*>();
    if (!document || !document->textDocument()) return colors;
    for (auto block = document->textDocument()->begin(); block.isValid(); block = block.next()) {
        const auto formats = block.layout()->formats();
        for (const auto& range : formats) {
            const auto brush = range.format.foreground();
            if (brush.style() != Qt::NoBrush && !colors.contains(brush.color().name()))
                colors.append(brush.color().name());
        }
    }
    return colors;
}
QUrl UiFixture::transferFile() const { return QUrl::fromLocalFile(m_files->filePath(QStringLiteral("export.json"))); }
QString UiFixture::exported() const
{
    QFile file(transferFile().toLocalFile());
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString { };
}
int UiFixture::historySize() const
{
    const auto result = UploadHistory::load();
    return result.error.isEmpty() ? int(result.entries.size()) : -1;
}

bool UiFixture::seedHistory()
{
    using namespace Qt::StringLiterals;
    if (!QDir().mkpath(QFileInfo(UploadHistory::path()).absolutePath())) return false;
    QFile file(UploadHistory::path());
    if (!file.open(QIODevice::WriteOnly)) return false;
    for (int i = 0; i < 15; ++i) {
        UploadHistory::Entry entry { QUuid::createUuid(), QDateTime::currentDateTimeUtc().addSecs(-i * 3600),
            i % 2 ? u"photos"_s : u"files"_s, i % 2 ? u"Photo Service"_s : u"File Service"_s,
            i ? u"photo-%1.jpg"_s.arg(i) : u"Summer trip – panorama.png"_s,
            u"https://example.invalid/uploads/%1"_s.arg(i), u"https://example.invalid/thumb/%1"_s.arg(i),
            u"https://example.invalid/private/%1"_s.arg(i) };
        if (file.write(entry.serialize()) < 0) return false;
    }
    return file.flush();
}

void UiFixture::reset()
{
    m_manager.reset();
    QFile::remove(UploadHistory::path());
    QFile::remove(AppPreferences::filePath());
    m_files = std::make_unique<QTemporaryDir>();
    const auto active = m_files->filePath(QStringLiteral("active"));
    QDir().mkpath(active);
    auto target = rawTarget(QUrl(QStringLiteral("https://example.invalid/upload")));
    target.insert(QStringLiteral("displayName"), QStringLiteral("Catbox"));
    target.insert(QStringLiteral("description"), QStringLiteral("A custom upload service"));
    target.insert(QStringLiteral("future"), QJsonArray { true, 42 });
    write(QStringLiteral("a-valid.json"), QJsonDocument(target).toJson());
    target.insert(QStringLiteral("id"), QStringLiteral("broken"));
    target.insert(QStringLiteral("displayName"), QStringLiteral("Broken fields"));
    target.insert(QStringLiteral("accept"),
        QJsonObject { { QStringLiteral("extensions"), QJsonArray { QStringLiteral("invalid/extension") } } });
    write(QStringLiteral("b-fields.json"), QJsonDocument(target).toJson());
    target.insert(QStringLiteral("displayName"),
        QStringLiteral("A very long name ").repeated(30) + QStringLiteral("\n<br>second line"));
    write(QStringLiteral("c-long.json"), QJsonDocument(target).toJson());
    write(QStringLiteral("d-json.json"), QByteArray("{broken"));
    const auto presets = m_files->filePath(QStringLiteral("presets"));
    QDir().mkpath(presets + QStringLiteral("/examples"));
    const QString sample = QStringLiteral(IMSHARE_TEST_SOURCE_DIR "/../targets/catbox.json");
    QFile::copy(sample, presets + QStringLiteral("/catbox.json"));
    QFile::copy(sample, presets + QStringLiteral("/examples/template.json"));
    auto* wallet = new MemoryCredentials;
    m_manager = std::make_unique<TargetManagerController>(presets, active, nullptr, wallet);
    wallet->setParent(m_manager.get());
    emit changed();
}

QString UiFixture::path(const QString& name) const { return m_files->filePath(QStringLiteral("active/") + name); }

QString UiFixture::saved(const QString& name) const
{
    QFile file(path(name));
    if (!file.open(QIODevice::ReadOnly))
        return { };
    return QString::fromUtf8(file.readAll());
}

void UiFixture::externalChange()
{
    write(QStringLiteral("a-valid.json"), saved(QStringLiteral("a-valid.json")).toUtf8() + QByteArray("\n"));
}

void UiFixture::pressKey(QQuickItem* item, int key)
{
    item->forceActiveFocus();
    QTest::keyClick(item->window(), Qt::Key(key));
}
void UiFixture::typeText(QQuickItem* item, const QString& text)
{
    if (!item)
        return;
    item->forceActiveFocus();
    QInputMethodEvent event;
    event.setCommitString(text);
    QCoreApplication::sendEvent(item, &event);
}

bool UiFixture::screenshot(QQuickWindow* window, const QString& name)
{
    const auto directory = qEnvironmentVariable("IMSHARE_SCREENSHOTS");
    if (directory.isEmpty())
        return true;
    QDir().mkpath(directory);
    return window && window->grabWindow().save(QDir(directory).filePath(name + QStringLiteral(".png")));
}

QString UiFixture::footerDigest(QQuickWindow* window, QQuickItem* editor)
{
    const auto image = window->grabWindow();
    const auto bottom = editor->mapToScene(QPointF(0, editor->height())).y();
    const int top = qCeil(bottom * image.height() / window->height());
    if (image.isNull() || top <= 0 || top >= image.height())
        return {};
    const auto footer = image.copy(0, top, image.width(), image.height() - top);
    const QByteArrayView pixels(reinterpret_cast<const char*>(footer.constBits()), footer.sizeInBytes());
    return QString::fromLatin1(QCryptographicHash::hash(pixels, QCryptographicHash::Sha256).toHex());
}

bool UiFixture::redIcon(QQuickWindow* window)
{
    const auto image = window->grabWindow();
    const auto scale = qreal(image.width()) / window->width();
    int count = 0;
    for (int y = int(140 * scale); y < int(200 * scale) && y < image.height(); ++y)
        for (int x = int(8 * scale); x < int(45 * scale) && x < image.width(); ++x) {
            const auto c = image.pixelColor(x, y);
            if (c.red() > 150 && c.green() < 130 && c.blue() < 160)
                ++count;
        }
    return count > 5;
}

void UiFixture::startServer()
{
    m_server = std::make_unique<HttpCaptureServer>();
    m_server->start();
    m_server->enqueueResponse({ 200, "OK", "application/json", { }, R"({"url":"https://files.example/qml-test"})" });
    m_manager->draft()->setValue({ QStringLiteral("request"), QStringLiteral("url") }, m_server->url().toString());
    m_manager->draft()->setField({ QStringLiteral("response"), QStringLiteral("url") },
        QJsonObject { { QStringLiteral("type"), QStringLiteral("json_pointer") },
            { QStringLiteral("pointer"), QStringLiteral("/url") } });
}

int UiFixture::requestCount() const { return m_server ? m_server->requests().size() : 0; }

void UiFixture::clear()
{
    m_manager.reset();
    m_server.reset();
    m_files.reset();
    emit changed();
}

void UiFixture::write(const QString& name, const QByteArray& bytes)
{
    QFile file(path(name));
    if (file.open(QIODevice::WriteOnly))
        file.write(bytes);
}

class Setup : public QObject {
    Q_OBJECT
public slots:
    void applicationAvailable()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("imshare-tests"));
        QCoreApplication::setApplicationName(QStringLiteral("imshare-qml-tests"));
        qmlRegisterSingletonInstance("ShareUploaderTests", 1, 0, "Fixture", &fixture);
    }

private:
    UiFixture fixture;
};
int main(int argc, char** argv)
{
    QTemporaryDir cache;
    if (!cache.isValid()) return 1;
    qputenv("XDG_CACHE_HOME", cache.path().toUtf8());
    const auto config = cache.filePath(QStringLiteral("config"));
    QDir().mkpath(config);
    QFile::copy(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/kdeglobals"),
        config + QStringLiteral("/kdeglobals"));
    qputenv("XDG_CONFIG_HOME", config.toUtf8());
    qputenv("XDG_STATE_HOME", cache.filePath(QStringLiteral("state")).toUtf8());
    QApplication app(argc, argv);
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE"))
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    Setup setup;
    return quick_test_main_with_setup(argc, argv, "imshare_qml", QUICK_TEST_SOURCE_DIR, &setup);
}
#include "qmltests.moc"

Q_IMPORT_QML_PLUGIN(ShareUploaderPlugin)
