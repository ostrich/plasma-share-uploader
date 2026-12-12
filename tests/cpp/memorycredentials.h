#pragma once
#include "credentialstore.h"
#include <QTimer>

class MemoryCredentials final : public CredentialStore {
public:
    Values values;
    int reads = 0;
    void read(const QStringList& keys, QObject* context, ReadCallback callback) override
    {
        ++reads;
        Values result;
        QString error;
        for (const auto& key : keys) {
            if (!values.contains(key)) {
                error = QStringLiteral("Missing credential: ") + key;
                break;
            }
            result.insert(key, values.value(key));
        }
        QTimer::singleShot(0, context, [callback, result, error]() { callback(result, error); });
    }
    QString failKey;
    void commit(const Values& changes, QObject* context, SaveFile saveFile, WriteCallback done) override
    {
        QTimer::singleShot(0, context, [this, changes, saveFile, done]() {
            const auto original = values;
            done(applyChanges(changes, original, [this](const QString& key, const QString* value) {
                if (key == failKey) return false;
                if (value) values.insert(key, *value);
                else values.remove(key);
                return true;
            }, saveFile));
        });
    }
};
