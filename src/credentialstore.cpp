#include "credentialstore.h"

#include <KWallet>
#include <QBitArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

namespace {
const QString folder = QStringLiteral("plasma-share-uploader");

void openWallet(QObject* context, std::function<void(KWallet::Wallet*, QString)> callback)
{
    auto* wallet = KWallet::Wallet::openWallet(KWallet::Wallet::NetworkWallet(), 0, KWallet::Wallet::Asynchronous);
    if (!wallet) {
        QTimer::singleShot(0, context,
            [callback]() { callback(nullptr, QStringLiteral("KWallet is unavailable or access was cancelled.")); });
        return;
    }
    wallet->setParent(context);
    QObject::connect(wallet, &KWallet::Wallet::walletOpened, context, [wallet, callback](bool ok) {
        const bool ready
            = ok && (wallet->hasFolder(folder) || wallet->createFolder(folder)) && wallet->setFolder(folder);
        // A callback can synchronously cancel the run and delete context.
        wallet->setParent(nullptr);
        wallet->deleteLater();
        callback(ready ? wallet : nullptr,
            ready ? QString { } : QStringLiteral("Could not open the uploader's KWallet folder."));
    });
}

void strings(const QJsonValue& value, QStringList& out)
{
    if (value.isString())
        out.append(value.toString());
    else if (value.isArray())
        for (const auto& item : value.toArray())
            strings(item, out);
    else if (value.isObject()) {
        const auto object = value.toObject();
        for (auto it = object.begin(); it != object.end(); ++it)
            strings(it.value(), out);
    }
}
}

bool CredentialStore::validKey(const QString& key)
{
    return QRegularExpression(QStringLiteral("\\A[A-Za-z0-9_.-]+\\z")).match(key).hasMatch();
}

void CredentialStore::read(const QStringList& keys, QObject* context, ReadCallback callback)
{
    if (keys.isEmpty()) {
        QTimer::singleShot(0, context, [callback]() { callback({ }, { }); });
        return;
    }
    openWallet(context, [keys, callback](KWallet::Wallet* wallet, const QString& error) {
        if (!wallet) {
            callback({ }, error);
            return;
        }
        Values values;
        for (const auto& key : keys) {
            QString value;
            if (!validKey(key) || !wallet->hasEntry(key) || wallet->readPassword(key, value) != 0 || value.isEmpty()) {
                callback({ },
                    QStringLiteral("Credential '%1' is missing or empty. Configure it in the target manager.")
                        .arg(key));
                return;
            }
            values.insert(key, value);
        }
        callback(values, { });
    });
}

void CredentialStore::commit(const Values& changes, QObject* context, SaveFile saveFile, WriteCallback done)
{
    openWallet(context, [changes, saveFile, done](KWallet::Wallet* wallet, const QString& error) {
        if (!wallet) {
            done(error);
            return;
        }
        Values original;
        for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
            if (!validKey(it.key()) || (wallet->hasEntry(it.key())
                    && wallet->readPassword(it.key(), original[it.key()]) != 0)) {
                done(QStringLiteral("Could not read the original credential '%1'. Nothing was saved.").arg(it.key()));
                return;
            }
        }
        done(applyChanges(changes, original, [wallet](const QString& key, const QString* value) {
            return (value ? wallet->writePassword(key, *value) : wallet->removeEntry(key)) == 0;
        }, saveFile));
    });
}

QString CredentialStore::applyChanges(const Values& changes, const Values& original, Update update, SaveFile saveFile)
{
    QStringList written;
    QString failure;
    for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
        if (it.value().isEmpty() && !original.contains(it.key())) continue;
        if (!update(it.key(), it.value().isEmpty() ? nullptr : &it.value())) {
            failure = QStringLiteral("Could not update credential '%1'.").arg(it.key());
            break;
        }
        written.append(it.key());
    }
    if (failure.isEmpty()) failure = saveFile();
    if (failure.isEmpty()) return {};
    for (const auto& key : written) {
        const auto previous = original.constFind(key);
        if (!update(key, previous == original.cend() ? nullptr : &previous.value()))
            failure += QStringLiteral("\nCould not restore '%1'. Check this credential in KWallet.").arg(key);
    }
    return failure;
}

QStringList CredentialStore::requestStrings(const ParsedRequestConfig& request)
{
    QStringList out { request.url };
    out.append(request.headers.values());
    out.append(request.query.values());
    switch (request.type) {
    case RequestBodyType::Multipart:
        out.append(request.multipartFields.values());
        break;
    case RequestBodyType::FormUrlencoded:
        out.append(request.formFields.values());
        break;
    case RequestBodyType::Json:
        strings(request.jsonValue, out);
        break;
    case RequestBodyType::Raw:
        break;
    }
    return out;
}

QStringList CredentialStore::walletKeys(const ParsedRequestConfig& request)
{
    QStringList keys;
    const QRegularExpression pattern(QStringLiteral(R"(\$\{WALLET:([A-Za-z0-9_.-]+)\})"));
    for (const auto& text : requestStrings(request)) {
        auto matches = pattern.globalMatch(text);
        while (matches.hasNext())
            keys.append(matches.next().captured(1));
    }
    keys.removeDuplicates();
    return keys;
}

QStringList CredentialStore::missingEnvironment(const ParsedRequestConfig& request)
{
    QStringList missing;
    const QRegularExpression pattern(QStringLiteral(R"(\$\{ENV:([A-Za-z_][A-Za-z0-9_]*)\})"));
    for (const auto& text : requestStrings(request)) {
        auto matches = pattern.globalMatch(text);
        while (matches.hasNext()) {
            const auto key = matches.next().captured(1);
            if (qgetenv(key.toUtf8().constData()).isEmpty())
                missing.append(key);
        }
    }
    missing.removeDuplicates();
    return missing;
}

bool CredentialStore::sensitiveField(const QString& name)
{
    static const QRegularExpression pattern(
        QStringLiteral("authorization|cookie|password|passwd|secret|token|api.?key|userhash|^key$"),
        QRegularExpression::CaseInsensitiveOption);
    return pattern.match(name).hasMatch();
}

QStringList CredentialStore::secretValues(const ParsedRequestConfig& request, const Values& walletValues)
{
    QStringList values = walletValues.values();
    const QRegularExpression pattern(QStringLiteral(R"(\$\{ENV:([A-Za-z_][A-Za-z0-9_]*)\})"));
    for (const auto& text : requestStrings(request)) {
        auto matches = pattern.globalMatch(text);
        while (matches.hasNext())
            values.append(QString::fromLocal8Bit(qgetenv(matches.next().captured(1).toUtf8().constData())));
    }
    auto addSecret = [&values](const QString& value) {
        values.append(value);
        if (value.startsWith(QLatin1StringView("Bearer "), Qt::CaseInsensitive)
            || value.startsWith(QLatin1StringView("Basic "), Qt::CaseInsensitive))
            values.append(value.mid(value.indexOf(QLatin1Char(' ')) + 1));
    };
    for (const auto& map : { request.headers, request.query, request.multipartFields, request.formFields })
        for (auto it = map.begin(); it != map.end(); ++it)
            if (sensitiveField(it.key()))
                addSecret(it.value());
    std::function<void(QJsonValue, bool)> collect = [&](QJsonValue value, bool sensitive) {
        if (value.isArray()) {
            for (const auto& item : value.toArray())
                collect(item, sensitive);
        } else if (value.isObject()) {
            const auto object = value.toObject();
            for (auto it = object.begin(); it != object.end(); ++it)
                collect(it.value(), sensitive || sensitiveField(it.key()));
        } else if (sensitive && value.isString()) {
            addSecret(value.toString());
        } else if (sensitive && (value.isDouble() || value.isBool())) {
            const auto json = QJsonDocument(QJsonArray { value }).toJson(QJsonDocument::Compact);
            addSecret(QString::fromUtf8(json.mid(1, json.size() - 2)));
        }
    };
    collect(request.jsonValue, false);
    const QUrl url(request.url);
    if (!url.password().isEmpty())
        addSecret(url.password());
    for (const auto& item : QUrlQuery(url).queryItems(QUrl::FullyDecoded))
        if (sensitiveField(item.first))
            addSecret(item.second);
    values.removeAll(QString { });
    values.removeDuplicates();
    return values;
}

QString CredentialStore::redact(QString text, const QStringList& secrets)
{
    if (text.isEmpty() || secrets.isEmpty()) return text;
    QStringList variants;
    for (const auto& secret : secrets) {
        if (secret.isEmpty())
            continue;
        variants.append(secret);
        const auto encoded = QUrl::toPercentEncoding(secret);
        variants.append(QString::fromLatin1(encoded));
        // Network error strings can contain Qt's partially decoded display URL.
        variants.append(QUrl::fromEncoded(QByteArray("?") + encoded).query());
        auto json = QJsonDocument(QJsonArray { secret }).toJson(QJsonDocument::Compact);
        variants.append(QString::fromUtf8(json.mid(2, json.size() - 4)));
    }
    variants.removeDuplicates();
    // Match the original only. Short secrets can also occur in "[redacted]".
    QBitArray hidden;
    for (const auto& value : variants) {
        if (value.isEmpty()) continue;
        qsizetype pos = 0;
        while ((pos = text.indexOf(value, pos)) >= 0) {
            if (hidden.isEmpty()) hidden.resize(text.size());
            hidden.fill(true, pos, pos + value.size());
            ++pos;
        }
    }
    if (!hidden.isEmpty()) {
        QString result;
        for (qsizetype i = 0; i < text.size(); ++i) {
            if (!hidden.testBit(i)) result += text.at(i);
            else if (i == 0 || !hidden.testBit(i - 1)) result += QStringLiteral("[redacted]");
        }
        return result;
    }
    return text;
}
