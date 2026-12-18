#include "MediaData.h"
#include "sizes.h"

#include <bb/cascades/Image>
#include <QBuffer>
#include <QCoreApplication>
#include <QImageReader>

QString MediaData::clock(int seconds)
{
    return QString("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'));
}

QString MediaData::kindName(int kind)
{
    static const char *const names[] = { "", QT_TRANSLATE_NOOP("MediaData", "Photo"),
        QT_TRANSLATE_NOOP("MediaData", "Video"), "", QT_TRANSLATE_NOOP("MediaData", "Document"),
        QT_TRANSLATE_NOOP("MediaData", "Sticker"), "", "", QT_TRANSLATE_NOOP("MediaData", "Audio file"),
        QT_TRANSLATE_NOOP("MediaData", "Location"),
        QT_TRANSLATE_NOOP("MediaData", "Contact") };
    if (kind < 0 || kind >= int(sizeof names / sizeof *names) || !*names[kind])
        return QString();
    return QCoreApplication::translate("MediaData", names[kind]);
}

bool MediaData::fill(QVariantMap &data, int kind, const QString &text,
                     const QByteArray &thumb, int width, int height, qint64 size, int duration,
                     int mediaState, const QString &path, const QLocale &locale, bool blur)
{
    QString media;
    switch (kind) {
    case 1: media = "photo"; break;
    case 2: media = "video"; break;
    case 4: media = "doc"; break;
    case 5: media = "sticker"; break;
    case 8: media = "audio"; break;
    case 9: media = "location"; break;
    case 10: media = "contact"; break;
    }
    data["media"] = media;
    // A text's link preview picture, before the return below: kind 0 is no media. An Image even when empty, as thumb below, so
    // a recycled card never keeps another row's.
    if (kind == 0) {
        data["linkThumb"] = QVariant::fromValue(thumb.isEmpty() ? bb::cascades::Image()
                                                                : bb::cascades::Image(thumb));
        data["hasLinkThumb"] = !thumb.isEmpty();
    }
    if (media.isEmpty())
        return false;
    // Never hand the raw bytes of a covered picture to Cascades. The worker
    // returns only a blur, leaving a plain box here until then or on failure.
    const QByteArray shown = blur ? QByteArray() : thumb;
    // A location has no width or height columns: its map picture is a JPEG, sized by its own header.
    if (kind == 9 && !thumb.isEmpty()) {
        QBuffer buffer;
        buffer.setData(thumb);
        buffer.open(QIODevice::ReadOnly);
        const QSize size = QImageReader(&buffer).size();
        width = size.width();
        height = size.height();
    }
    // Always an Image, an empty one without a thumbnail: a recycled card assigned undefined would
    // keep the picture of the row it showed before.
    data["thumb"] = QVariant::fromValue(shown.isEmpty() ? bb::cascades::Image() : bb::cascades::Image(shown));
    data["hasThumb"] = !shown.isEmpty();
    data["ratio"] = width > 0 && height > 0 ? double(height) / width : 0.75;
    data["mediaState"] = mediaState;
    data["path"] = path;
    data["animated"] = false; // set with the sticker's first frame
    data["sizeText"] = sizeText(size, locale);
    data["durationText"] = (kind == 2 || kind == 8) && duration > 0 ? clock(duration) : QString();
    data["fileName"] = kind == 4 ? text : QString();
    data["summary"] = (kind == 4 || kind == 10) && !text.isEmpty() ? text : kindName(kind);
    return true;
}
