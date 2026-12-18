#include "MediaPreview.h"
#include "Sticker.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QTemporaryFile>
#include <stdio.h>

namespace {

const int PreviewSide = 640;

struct Revision {
    bool readable;
    qint64 size;
    QDateTime modified;

    explicit Revision(const QString &path) : readable(false), size(0)
    {
        if (path.isEmpty())
            return;
        const QFileInfo info(path);
        readable = info.isFile() && info.isReadable();
        size = info.size();
        modified = info.lastModified();
    }

    bool operator==(const Revision &other) const
    {
        return readable == other.readable && size == other.size && modified == other.modified;
    }
};

QSize photoSize(QSize size)
{
    if (qMin(size.width(), size.height()) > PreviewSide)
        size.scale(PreviewSide, PreviewSide, Qt::KeepAspectRatioByExpanding);
    if (qMax(size.width(), size.height()) > 2 * PreviewSide)
        size.scale(2 * PreviewSide, 2 * PreviewSide, Qt::KeepAspectRatio);
    return size.expandedTo(QSize(1, 1));
}

QByteArray blurred(const QImage &image)
{
    if (image.isNull())
        return QByteArray();
    QSize small = image.size();
    small.scale(12, 12, Qt::KeepAspectRatio);
    const QImage out = image.scaled(small.expandedTo(QSize(1, 1)), Qt::IgnoreAspectRatio,
                                    Qt::SmoothTransformation)
                            .scaled(160, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    return out.save(&buffer, "JPEG", 70) ? bytes : QByteArray();
}

}

MediaPreview::Result MediaPreview::make(QWeakPointer<Source> request)
{
    Source source;
    {
        const QSharedPointer<Source> current = request.toStrongRef();
        if (current.isNull())
            return Result();
        source = *current;
    }

    const QString path = source.covered && source.kind == 2 ? QString() : source.path;
    const Revision revision(path);
    const auto valid = [&]() {
        return Revision(path) == revision && !request.isNull();
    };
    Result result;
    if (source.covered) {
        QImage image;
        if (source.kind == 1 && revision.readable) {
            QImageReader reader(source.path);
            const QSize dimensions = reader.size();
            if (!dimensions.isEmpty()) {
                reader.setScaledSize(photoSize(dimensions));
                image = reader.read();
            }
        }
        if (source.kind != 1 && source.kind != 2)
            return Result();
        if (image.isNull())
            image = QImage::fromData(source.thumb);
        result.bytes = blurred(image);
        return valid() ? result : Result();
    }

    if (!revision.readable || (source.kind != 1 && source.kind != 5))
        return Result();

    const bool photo = source.kind == 1;
    const QString dir = QDir::homePath() + "/cache/previews";
    QByteArray key;
    QDataStream stream(&key, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_4_8);
    stream << source.chat << source.id << source.path << revision.size << revision.modified
           << source.size << source.kind << (photo ? PreviewSide : Sticker::kStickerPx) << source.thumb;
    const QString file = dir + "/media-" + QString::fromLatin1(
        QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex()) + (photo ? ".jpg" : ".png");

    QImageReader reader(source.path);
    if (photo) {
        result.dimensions = reader.size();
        if (result.dimensions.isEmpty())
            return Result();
        reader.setScaledSize(photoSize(result.dimensions));
    }
    if (!QFileInfo(file).isReadable()) {
        const QImage image = photo ? reader.read() : Sticker::still(source.path, Sticker::kStickerPx);
        if (image.isNull() || !valid() || !QDir().mkpath(dir))
            return Result();

        QTemporaryFile temp(dir + "/media-XXXXXX");
        if (!temp.open() || !image.save(&temp, photo ? "JPEG" : "PNG", photo ? 80 : -1)
            || !temp.flush())
            return Result();
        const QByteArray temporaryPath = QFile::encodeName(temp.fileName());
        const QByteArray cachePath = QFile::encodeName(file);
        temp.close();
        if (!valid() || ::rename(temporaryPath.constData(), cachePath.constData()) != 0)
            return Result();
        temp.setAutoRemove(false);
        result.published = true;
    }

    if (photo) {
        result.file = file;
    } else {
        QFile cached(file);
        if (!cached.open(QIODevice::ReadOnly))
            return Result();
        result.bytes = cached.readAll();
        if (result.bytes.isEmpty() || cached.error() != QFile::NoError)
            return Result();
        result.animated = Sticker::animated(source.path);
    }
    return valid() ? result : Result();
}
