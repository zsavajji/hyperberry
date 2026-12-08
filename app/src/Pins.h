#ifndef PINS_H
#define PINS_H

#include <QString>
#include <QVariantList>

// A chat's pinned messages, read from the "chats" connection MessageModel has open.
namespace Pins {
// The messages pinned now, newest pin first, each a map {id, preview}. For an id the latest pin or unpin
// notice wins; a pin holds until its notice's `until`, or for 7 days (WhatsApp's default) from the notice
// when it has none. preview is "" when chats.db doesn't hold the message.
QVariantList current(const QString &chat);

// The first line of a message's text cut to about 60 characters, else the kind's name, else "Message".
QString summary(int kind, const QString &text);
}

#endif
