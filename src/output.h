#pragma once
#include <QImage>
#include <future>

QString picturesFolder();
QString suggestedName();
using Png = std::shared_future<QByteArray>;
Png preparePng(const QImage &image);

// Empty target means quick-save with an automatically chosen unique name.
struct SaveResult {
    QString path;
    QString error;
};
SaveResult writePng(const QByteArray &png, const QString &name, const QString &target);
