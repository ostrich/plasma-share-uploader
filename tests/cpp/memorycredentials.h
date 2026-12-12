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
    void write(const QString& key, const QString& value, QObject* context, WriteCallback callback) override
    {
        values.insert(key, value);
        QTimer::singleShot(0, context, [callback]() { callback({ }); });
    }
    void remove(const QString& key, QObject* context, WriteCallback callback) override
    {
        values.remove(key);
        QTimer::singleShot(0, context, [callback]() { callback({ }); });
    }
};
