#pragma once

#include "targetrequestconfigparser.h"
#include <QObject>
#include <QMap>
#include <functional>

// References are shared by name; deleting a target never deletes its credentials.
class CredentialStore : public QObject
{
public:
    using Values = QMap<QString, QString>;
    using ReadCallback = std::function<void(Values, QString)>;
    using WriteCallback = std::function<void(QString)>;
    using QObject::QObject;
    virtual void read(const QStringList &keys, QObject *context, ReadCallback callback);
    // Empty values mean deletion. The final file operation runs only after
    // wallet writes succeed. A failed file operation rolls the wallet back.
    using SaveFile = std::function<QString()>;
    virtual void commit(const Values& changes, QObject* context, SaveFile saveFile, WriteCallback done);

    static QStringList requestStrings(const ParsedRequestConfig &request);
    static QStringList walletKeys(const ParsedRequestConfig &request);
    static QStringList missingEnvironment(const ParsedRequestConfig &request);
    static QStringList secretValues(const ParsedRequestConfig &request, const Values &walletValues);
    static QString redact(QString text, const QStringList &secrets);
    static bool sensitiveField(const QString& name);
    static bool validKey(const QString &key);

protected:
    // A null value pointer deletes a key. A present empty password is distinct.
    using Update = std::function<bool(const QString&, const QString*)>;
    static QString applyChanges(const Values& changes, const Values& original, Update update, SaveFile saveFile);
};
