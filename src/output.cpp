#include "output.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QThreadPool>
#include <unistd.h>

QString picturesFolder() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation))
        .filePath("Screenshots");
}

QString suggestedName() {
    return QDateTime::currentDateTime().toString("'Screenshot_'yyyy-MM-dd_HH-mm-ss-zzz'.png'");
}

static QByteArray encodePng(const QImage &image) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    // Qt's PNG quality scale is inverted. 85 requests fast, lossless deflate.
    if (!image.save(&buffer, "PNG", 85)) return {};
    return bytes;
}

Png preparePng(const QImage &image) {
    auto encoded = std::make_shared<std::promise<QByteArray>>();
    auto result = encoded->get_future().share();
    QThreadPool::globalInstance()->start([image, encoded] {
        encoded->set_value(encodePng(image));
    });
    return result;
}

SaveResult writePng(const QByteArray &png, const QString &name, const QString &target) {
    if (png.isEmpty()) return {{}, "Could not encode the image."};
    if (!target.isEmpty()) {
        QSaveFile file(target);
        if (!file.open(QFile::WriteOnly) || file.write(png) != png.size() || !file.commit())
            return {{}, file.errorString()};
        return {target, {}};
    }

    QDir dir(picturesFolder());
    if (!dir.mkpath(".")) return {{}, "Could not create " + dir.path()};
    QTemporaryFile temp(dir.filePath(".snipshot-XXXXXX"));
    if (!temp.open() || temp.write(png) != png.size() || !temp.flush())
        return {{}, temp.errorString()};

    // Publish the complete PNG in one step without overwriting an existing file.
    const auto source = QFile::encodeName(temp.fileName());
    for (int i = 0; ; ++i) {
        auto filename = i ? name.chopped(4) + "-" + QString::number(i) + ".png" : name;
        auto path = dir.filePath(filename);
        if (::link(source.constData(), QFile::encodeName(path).constData()) == 0) return {path, {}};
        if (errno != EEXIST) return {{}, QString::fromLocal8Bit(strerror(errno))};
    }
}
