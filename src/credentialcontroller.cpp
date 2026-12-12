#include "credentialcontroller.h"
#include "targetconfigparser.h"
#include "jsonutils.h"
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>

namespace {
enum Mode { ApiKey, Bearer, Basic, Custom };
enum Location { Header, Query, Multipart, Form, Json, Endpoint };

QString walletReference(const QString& key)
{
    return QStringLiteral("${WALLET:%1}").arg(key);
}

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
    // Creating a field must never convert a malformed section into an object.
    const auto parent = ConfigJson::get(document, path.mid(0, path.size() - 1));
    if (!parent.isUndefined() && !parent.isObject()) return {};
    return path;
}
}

CredentialController::CredentialController(TargetDraft* draft, CredentialStore* store, QObject* parent)
    : QObject(parent)
    , m_draft(draft)
    , m_wallet(store)
{
    connect(draft, &TargetDraft::documentChanged, this, [this]() {
        m_message.clear();
        refreshBindings();
        emit changed();
    });
    refreshBindings();
}

bool CredentialController::Binding::authorization() const
{
    return location == Header && path.last().compare(QLatin1StringView("Authorization"), Qt::CaseInsensitive) == 0;
}

void CredentialController::refreshBindings()
{
    // Keep paths as components. Dots, slashes and numeric JSON keys are literal.
    QList<Binding> bindings;
    const auto request = m_draft->document().value(QStringLiteral("request")).toObject();
    const QStringList base { QStringLiteral("request") };
    const auto body = request.value(QStringLiteral("body")).toObject();
    const auto json = body.value(QStringLiteral("value"));
    auto scan = [&](auto&& self, const QJsonValue& value, const QStringList& path, int location) -> void {
        if (value.isObject()) {
            const auto object = value.toObject();
            for (auto it = object.begin(); it != object.end(); ++it) {
                if (location == Json || it.value().isString())
                    self(self, it.value(), path + QStringList { it.key() }, location);
            }
        } else if (location == Json && value.isArray()) {
            const auto array = value.toArray();
            for (int i = 0; i < array.size(); ++i)
                self(self, array.at(i), path + QStringList { QString::number(i) }, location);
        } else if (value.isString()) {
            static const QRegularExpression pattern(QStringLiteral(R"(\$\{WALLET:([A-Za-z0-9_.-]+)\})"));
            const auto text = value.toString();
            auto matches = pattern.globalMatch(text);
            QSet<QString> seen;
            while (matches.hasNext()) {
                const auto match = matches.next();
                const auto key = match.captured(1);
                if (seen.contains(key)) continue;
                seen.insert(key);
                const auto token = match.captured();
                int mode = Custom;
                if (text == token)
                    mode = ApiKey;
                else if (location == Header && text.endsWith(token)) {
                    const auto prefix = text.chopped(token.size()).toLower().simplified();
                    if (match.capturedStart() > 0 && text.at(match.capturedStart() - 1).isSpace()) {
                        if (prefix == QLatin1StringView("bearer")) mode = Bearer;
                        if (prefix == QLatin1StringView("basic")) mode = Basic;
                    }
                }
                const bool canUnlink = mode != Custom && location != Endpoint
                    && (location != Json || (path.size() == 4 && json.isObject()));
                bindings.append(Binding { path, key, mode, location, canUnlink });
            }
        }
    };
    const auto headers = QStringLiteral("headers");
    const auto query = QStringLiteral("query");
    const auto url = QStringLiteral("url");
    scan(scan, request.value(headers).toObject(), base + QStringList { headers }, Header);
    scan(scan, request.value(query).toObject(), base + QStringList { query }, Query);
    scan(scan, request.value(url).toString(), base + QStringList { url }, Endpoint);
    const auto type = body.value(QStringLiteral("type")).toString();
    if (type == QLatin1StringView("json"))
        scan(scan, json, base + QStringList { QStringLiteral("body"), QStringLiteral("value") }, Json);
    else if (type == QLatin1StringView("multipart") || type == QLatin1StringView("form_urlencoded"))
        scan(scan, body.value(QStringLiteral("fields")).toObject(), base + QStringList { QStringLiteral("body"), QStringLiteral("fields") },
            type == QLatin1StringView("multipart") ? Multipart : Form);
    if (bindings != m_bindings) {
        // A removed or renamed placeholder must not leave an orphan write.
        QSet<QString> referenced;
        for (const auto& binding : bindings) referenced.insert(binding.key);
        m_wallet.changes.removeIf([&](auto it) { return !it.value().isEmpty() && !referenced.contains(it.key()); });
        m_bindings = std::move(bindings);
        emit bindingsChanged();
    }
}

QVariantList CredentialController::bindings() const
{
    const QStringList places { tr("Header"), tr("Query"), tr("Multipart"), tr("Form"), tr("JSON"), tr("Endpoint") };
    QVariantList result;
    for (const auto& b : m_bindings) {
        auto field = b.path.last();
        if (b.location == Json) {
            auto parts = b.path.mid(3);
            for (auto& part : parts)
                part.replace(QLatin1Char('~'), QStringLiteral("~0")).replace(QLatin1Char('/'), QStringLiteral("~1"));
            field = parts.isEmpty() ? tr("Entire body") : QLatin1Char('/') + parts.join(QLatin1Char('/'));
        }
        const auto label = places.at(b.location) + QLatin1Char(' ') + field + QStringLiteral("  ·  ") + b.key;
        result.append(QVariantMap {
            { QStringLiteral("label"), label }, { QStringLiteral("key"), b.key },
            { QStringLiteral("field"), field }, { QStringLiteral("mode"), b.mode },
            { QStringLiteral("location"), b.location },
            { QStringLiteral("canSwitch"), b.authorization() && (b.mode == ApiKey || b.mode == Bearer) },
            { QStringLiteral("canUnlink"), b.canUnlink }
        });
    }
    return result;
}

QString CredentialController::suggestedKey() const
{
    const auto base = m_draft->document().value(QStringLiteral("id")).toString() + QStringLiteral(".api");
    QSet<QString> used;
    for (const auto& binding : m_bindings) used.insert(binding.key);
    auto key = base;
    int n = 2;
    while (used.contains(key))
        key = base + QString::number(n++);
    return key;
}

bool CredentialController::writable()
{
    if (busy() || !m_draft->editable() || !m_draft->hasObject())
        return false;
    if (m_draft->hasFormErrors()) {
        m_message = tr("Finish incomplete table or JSON body edits first.");
        emit changed();
        return false;
    }
    return true;
}

void CredentialController::setBearer(int index, bool enabled)
{
    if (!writable() || index < 0 || index >= m_bindings.size()) return;
    const auto binding = m_bindings.at(index);
    if (!binding.authorization() || (binding.mode != ApiKey && binding.mode != Bearer)
        || bindingPath(m_draft->document(), Bearer, Header, {}) != binding.path)
        return;
    if (enabled != (binding.mode == Bearer))
        m_draft->setField(binding.path, (enabled ? QStringLiteral("Bearer ") : QString()) + walletReference(binding.key));
}

void CredentialController::useBinding(int index, const QString& key, const QString& secret, const QString& username, bool saveSecret)
{
    if (!writable() || index < 0 || index >= m_bindings.size()) return;
    const auto binding = m_bindings.at(index);
    if (binding.location == Header && bindingPath(m_draft->document(), ApiKey, Header, binding.path.last()) != binding.path) {
        m_message = tr("Resolve duplicate header names in Request first.");
        emit changed();
        return;
    }
    // Rotate a secret without rewriting the request. When changing keys, only
    // replace this placeholder in this field, preserving any custom syntax.
    auto value = m_draft->stringValue(binding.path);
    value.replace(walletReference(binding.key), walletReference(key));
    apply(binding.path, value, binding.mode, key, secret, username, saveSecret);
}

void CredentialController::unlink(int index)
{
    if (!writable() || index < 0 || index >= m_bindings.size()) return;
    const auto binding = m_bindings.at(index);
    if (!binding.canUnlink) return;
    if (bindingPath(m_draft->document(), ApiKey, binding.location, binding.path.last()) != binding.path) {
        m_message = tr("No unique request field matches that name and placement.");
        emit changed();
        return;
    }
    m_draft->removeField(binding.path);
    m_message = tr("Request field removed from the draft. The stored credential is retained.");
    emit changed();
}

void CredentialController::reset()
{
    ++m_generation;
    m_operation = Operation::Idle;
    if (m_context) m_context->deleteLater();
    m_context.clear();
    m_wallet.changes.clear();
    m_inputPending = false;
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
    m_wallet.read(CredentialStore::walletKeys(parsed.request), m_context,
        [this, revision, generation](CredentialStore::Values, const QString& error) {
            if (!finish(generation)) return;
            if (current(generation))
                m_message = revision != m_draft->revision() ? tr("The draft changed; check its credentials again.")
                    : error.isEmpty() ? tr("Referenced credentials are available. No upload performed.")
                                      : error;
            emit changed();
        });
}
void CredentialController::addBinding(int mode, int location, const QString& field, const QString& key, const QString& secret,
    const QString& username, bool saveSecret)
{
    if (!writable()) return;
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
    const auto old = ConfigJson::get(m_draft->document(), path);
    if (!old.isUndefined() && !(old.isString() && old.toString().isEmpty())) {
        m_message = tr("This field is in use. Select its binding or clear the field in Request first.");
        emit changed();
        return;
    }
    const auto prefix = mode == Bearer ? QStringLiteral("Bearer ") : mode == Basic ? QStringLiteral("Basic ") : QString();
    apply(path, prefix + walletReference(key), mode, key, secret, username, saveSecret);
}

void CredentialController::apply(const QStringList& path, const QString& reference, int mode, const QString& key,
    const QString& secret, const QString& username, bool saveSecret)
{
    if (!CredentialStore::validKey(key)) {
        m_message = tr("Enter a valid credential name.");
        emit changed();
        return;
    }
    if (saveSecret && (secret.isEmpty() || (mode == Basic && username.contains(QLatin1Char(':'))))) {
        m_message = tr("Enter a nonempty secret. A basic-auth username cannot contain a colon.");
        emit changed();
        return;
    }
    QString value = secret;
    if (mode == Basic)
        value = QString::fromLatin1((username + QLatin1Char(':') + secret).toUtf8().toBase64());
    if (saveSecret) {
        m_wallet.changes.insert(key, value);
        if (m_draft->stringValue(path) != reference)
            m_draft->setField(path, reference);
        m_inputPending = false;
        emit clearSecret();
        m_message.clear();
        emit changed();
        return;
    }
    const auto revision = m_draft->revision();
    const auto generation = begin(Operation::Binding);
    if (!current(generation)) return;
    m_wallet.read({ key }, m_context, [this, revision, generation, path, reference](CredentialStore::Values, const QString& error) {
        if (!finish(generation)) return;
        const bool ok = error.isEmpty() && revision == m_draft->revision();
        if (!error.isEmpty())
            m_message = error;
        else if (revision != m_draft->revision())
            m_message = tr("The draft changed. Select the intended field again.");
        else {
            m_draft->setField(path, reference);
            m_inputPending = false;
            m_message = tr("Reference added to the draft.");
        }
        emit changed();
        emit linkFinished(ok);
    });
}

void CredentialController::setInputPending(bool pending)
{
    if (m_inputPending == pending) return;
    m_inputPending = pending;
    emit changed();
}

void CredentialController::remove(const QString& key)
{
    if (!writable() || !CredentialStore::validKey(key)) return;
    m_wallet.changes.insert(key, QString());
    m_message.clear();
    emit changed();
}

void CredentialController::undoChanges()
{
    if (busy()) return;
    m_wallet.changes.clear();
    m_message.clear();
    emit changed();
}

QString CredentialController::pendingSummary() const
{
    QStringList lines;
    for (auto it = m_wallet.changes.cbegin(); it != m_wallet.changes.cend(); ++it)
        lines << (it.value().isEmpty() ? tr("Forget %1") : tr("Set secret for %1")).arg(it.key());
    return lines.join(QLatin1Char('\n'));
}

void DraftWallet::read(const QStringList& keys, QObject* context, ReadCallback callback)
{
    // Checks and test uploads use the draft, without publishing it to KWallet.
    Values staged;
    QStringList remaining;
    for (const auto& key : keys) {
        if (!changes.contains(key)) remaining.append(key);
        else if (changes.value(key).isEmpty()) {
            callback({}, tr("Credential '%1' is marked for deletion.").arg(key));
            return;
        } else staged.insert(key, changes.value(key));
    }
    if (remaining.isEmpty() && !staged.isEmpty()) {
        callback(staged, {});
        return;
    }
    store->read(remaining, context, [staged, callback](Values values, const QString& error) {
        values.insert(staged);
        callback(values, error);
    });
}

void CredentialController::saveChanges(CredentialStore::SaveFile saveFile, CredentialStore::WriteCallback done)
{
    const auto generation = begin(Operation::Saving);
    m_wallet.store->commit(m_wallet.changes, m_context, std::move(saveFile), [this, generation, done](const QString& error) {
        if (!finish(generation)) return;
        if (error.isEmpty()) m_wallet.changes.clear();
        done(error);
        emit changed();
    });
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
