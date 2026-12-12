#pragma once

#include <QQuickTextDocument>
#include <QTextBlock>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

class JsonLines : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    // Use the document's block index so scrolling never scans the text prefix.
    Q_INVOKABLE QVariantList visibleBlocks(QQuickTextDocument* document, int first, int last) const
    {
        QVariantList rows;
        if (!document || !document->textDocument() || first < 0 || last < first) return rows;
        auto block = document->textDocument()->findBlock(first);
        while (block.isValid() && block.position() <= last) {
            rows.append(QVariantMap { { QStringLiteral("number"), block.blockNumber() + 1 },
                { QStringLiteral("position"), block.position() } });
            block = block.next();
        }
        return rows;
    }
};
