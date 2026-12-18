#ifndef MEDIADATA_H
#define MEDIADATA_H

#include <QByteArray>
#include <QLocale>
#include <QString>
#include <QVariantMap>

// What a photo, video, audio file or document row hands QML on top of the common message fields.
namespace MediaData {
// "m:ss".
QString clock(int seconds);

// A kind's name as a reply and the long-press menu show a message with no text: "Photo", "Video", "Document", "Sticker",
// "Audio file", "Location" or "Contact"; "" for any other kind.
QString kindName(int kind);

// Sets data's media keys from the row's columns; kind is messages.kind, 0 for a deleted row. The embedded
// thumbnail stands in for a file preview until MessageModel asks for it. A location's is its map picture,
// its ratio from the JPEG's own size. A text (kind 0, also a deleted row's) gets linkThumb, an Image of the row's thumbnail
// (empty without one), and hasLinkThumb. media: "photo", "video", "doc", "sticker", "audio", "location" or "contact", "" for any
// other kind (always set, so QML never reads undefined); the rest only for media; animated is true for a downloaded sticker
// that moves, once its still arrives. Returns whether it is media. A spoiler starts with an empty image.
bool fill(QVariantMap &data, int kind, const QString &text,
          const QByteArray &thumb, int width, int height, qint64 size, int duration,
          int mediaState, const QString &path, const QLocale &locale, bool blur);
}

#endif
