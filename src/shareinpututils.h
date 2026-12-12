#pragma once

#include <QJsonObject>
#include <QStringList>

QStringList collectSharedFilePaths(const QJsonObject &data, bool *incomplete = nullptr);
