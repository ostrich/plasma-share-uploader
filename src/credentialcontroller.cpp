#include "credentialcontroller.h"
#include "targetconfigparser.h"
#include "jsonutils.h"
#include <QRegularExpression>

namespace {
QStringList bindingPath(const QJsonObject& document, int mode, int location, const QString& field)
{
    if (mode < 0 || mode > 2 || location < 0 || location > 4 || (mode == 0 && field.isEmpty()))
        return { };
    QStringList path { QStringLiteral("request") };
    if (mode != 0 || location == 0)
        path.append(QStringLiteral("headers"));
    else if (location == 1)
        path.append(QStringLiteral("query"));
    else if (location == 2 || location == 3)
        path.append({ QStringLiteral("body"), QStringLiteral("fields") });
    else
        path.append({ QStringLiteral("body"), QStringLiteral("value") });
    path.append(mode == 0 ? field : QStringLiteral("Authorization"));
    const auto request = document.value(path.first()).toObject();
    if (path.at(1) == QLatin1StringView("headers")) {
        const auto headers = request.value(path.at(1)).toObject();
        const auto name = path.last();
        bool found = false;
        for (auto it = headers.begin(); it != headers.end(); ++it) {
            if (it.key().compare(name, Qt::CaseInsensitive) != 0) continue;
            if (found) return {}; // Ambiguous header, repair the request first.
            path.last() = it.key();
            found = true;
        }
    } else if (location >= 2) {
        const auto body = request.value(QStringLiteral("body")).toObject();
        const auto type = body.value(QStringLiteral("type")).toString();
        if ((location == 2 && type != QLatin1StringView("multipart"))
            || (location == 3 && type != QLatin1StringView("form_urlencoded"))
            || (location == 4 && (type != QLatin1StringView("json") || !body.value(QStringLiteral("value")).isObject())))
            return {};
    }
    return path;
}
}

CredentialController::CredentialController(TargetDraft* draft, CredentialStore* store, QObject* parent)
    : QObject(parent)
    , m_draft(draft)
    , m_store(store)
{
    connect(draft, &TargetDraft::documentChanged, this, &CredentialController::changed);
}
QStringList CredentialController::references() const
{
    ParsedTargetConfig parsed;
    TargetConfigParser::parse(m_draft->document(), &parsed);
    return CredentialStore::walletKeys(parsed.request);
}
QString CredentialController::suggestedKey() const
{
    // Prefer the exact Authorization binding over unrelated URL or header references.
    const auto document = m_draft->document();
    const auto path = bindingPath(document, 1, 0, {});
    if (!path.isEmpty()) {
        static const QRegularExpression authorization(
            QStringLiteral(R"(\A(?:Bearer |Basic )?\$\{WALLET:([A-Za-z0-9_.-]+)\}\z)"));
        const auto match = authorization.match(ConfigJson::get(document, path).toString());
        if (match.hasMatch())
            return match.captured(1);
    }
    const auto keys = references();
    return keys.isEmpty() ? m_draft->document().value(QStringLiteral("id")).toString() + QStringLiteral(".api")
                          : keys.first();
}
void CredentialController::reset()
{
    ++m_generation;
    m_operation = Operation::Idle;
    if (m_context) m_context->deleteLater();
    m_context.clear();
    m_message.clear();
    emit resetRequested();
    emit changed();
}
void CredentialController::check()
{
    if (busy())
        return;
    ParsedTargetConfig parsed;
    if (!m_draft->problems().isEmpty() || !TargetConfigParser::parse(m_draft->document(), &parsed)) {
        m_message = tr("Fix configuration errors first.");
        emit changed();
        return;
    }
    const auto missing = CredentialStore::missingEnvironment(parsed.request);
    if (!missing.isEmpty()) {
        m_message = tr("Missing environment values: %1").arg(missing.join(QStringLiteral(", ")));
        emit changed();
        return;
    }
    const auto revision = m_draft->revision();
    const auto generation = begin(Operation::Checking);
    if (!current(generation)) return;
    m_store->read(CredentialStore::walletKeys(parsed.request), m_context,
        [this, revision, generation](CredentialStore::Values, const QString& error) {
            if (!finish(generation)) return;
            if (current(generation))
                m_message = revision != m_draft->revision() ? tr("The draft changed; check its credentials again.")
                    : error.isEmpty() ? tr("Referenced credentials are available. No upload performed.")
                                      : error;
            emit changed();
        });
}
void CredentialController::bind(int mode, int location, const QString& field, const QString& key, const QString& secret,
    const QString& username, bool saveSecret)
{
    if (busy() || !m_draft->editable() || !m_draft->hasObject())
        return;
    if (m_draft->hasFormErrors()) {
        m_message = tr("Repair incomplete table or JSON body edits before binding credentials.");
        emit changed();
        return;
    }
    if (!CredentialStore::validKey(key) || (mode == 0 && field.isEmpty()) || mode < 0 || mode > 2 || location < 0
        || location > 4) {
        m_message = tr("Enter a valid credential name and request field.");
        emit changed();
        return;
    }
    const auto path = bindingPath(m_draft->document(), mode, location, field);
    if (path.isEmpty()) {
        m_message = tr("Check for duplicate headers and choose a placement matching the request body. JSON placement requires an object.");
        emit changed();
        return;
    }
    if (saveSecret && (secret.isEmpty() || (mode == 2 && username.contains(QLatin1Char(':'))))) {
        m_message = tr("Enter a nonempty secret. A basic-auth username cannot contain a colon.");
        emit changed();
        return;
    }
    QString reference = QStringLiteral("${WALLET:%1}").arg(key);
    QString value = secret;
    if (mode == 1)
        reference.prepend(QStringLiteral("Bearer "));
    if (mode == 2) {
        reference.prepend(QStringLiteral("Basic "));
        value = QString::fromLatin1((username + QLatin1Char(':') + secret).toUtf8().toBase64());
    }
    const auto revision = m_draft->revision();
    const auto generation = begin(Operation::Binding);
    if (!current(generation)) return;
    auto apply = [this, revision, generation, path, reference, saveSecret](const QString& error) {
        if (!finish(generation)) return;
        if (!error.isEmpty()) {
            m_message = error;
            emit changed();
            return;
        }
        emit clearSecret();
        if (!current(generation)) return;
        if (revision != m_draft->revision())
            m_message = tr(
                "Credential ready, but the draft changed. Use existing credential to bind it to the intended target.");
        else {
            const auto previous = m_draft->revision();
            m_draft->setField(path, reference);
            if (!current(generation)) return;
            m_message = saveSecret ? tr("Secret stored in KWallet. ") : QString();
            m_message += previous == m_draft->revision() ? tr("This draft already uses that credential.")
                                                       : tr("Save the target to apply the new reference.");
        }
        emit changed();
    };
    if (saveSecret)
        m_store->write(key, value, m_context, apply);
    else
        m_store->read({ key }, m_context, [apply](CredentialStore::Values, const QString& error) { apply(error); });
}
void CredentialController::remove(const QString& key)
{
    if (busy() || !m_draft->editable() || !CredentialStore::validKey(key))
        return;
    const auto generation = begin(Operation::Removing);
    if (!current(generation)) return;
    m_store->remove(key, m_context, [this, generation](const QString& error) {
        if (!finish(generation)) return;
        if (current(generation))
            m_message = error.isEmpty() ? tr("Credential deleted. References in targets are retained.") : error;
        emit changed();
    });
}
void CredentialController::removeBinding(int mode, int location, const QString& field)
{
    if (busy() || !m_draft->editable() || !m_draft->hasObject())
        return;
    if (m_draft->hasFormErrors()) {
        m_message = tr("Repair incomplete table or JSON body edits before removing a request field.");
        emit changed();
        return;
    }
    const auto path = bindingPath(m_draft->document(), mode, location, field);
    if (path.isEmpty() || ConfigJson::get(m_draft->document(), path).isUndefined()) {
        m_message = tr("No unique request field matches that name and placement.");
        emit changed();
        return;
    }
    m_draft->removeField(path);
    m_message = tr("Request field removed from the draft. The stored credential is retained.");
    emit changed();
}

quint64 CredentialController::begin(Operation operation)
{
    const auto generation = ++m_generation;
    m_operation = operation;
    m_context = new QObject(this);
    emit changed();
    return generation;
}

bool CredentialController::finish(quint64 generation)
{
    if (!current(generation) || !busy()) return false;
    m_operation = Operation::Idle;
    if (m_context) m_context->deleteLater();
    m_context.clear();
    return true;
}
