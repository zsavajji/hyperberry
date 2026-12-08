#ifndef MESSAGEKINDS_H
#define MESSAGEKINDS_H

#include <QLocale>
#include <QString>
#include <QVariantMap>

namespace MessageKinds {
// The `extra` column's JSON as a map: empty for "" (NULL) or a damaged one.
QVariantMap parse(const QString &json);

// Words a message of messages.kind `kind`; time is the message's time as the model words it. Sets label
// (the card's grey line) and shown (the text under it) for kinds 7, 9 to 12 and 14, and leaves them alone
// for the others (shown starts as text). data gets, always set so QML never reads undefined: poll, and a
// text's linkTitle, linkDesc, linkUrl ("" without a preview). A location (9) adds lat, lon and place; a
// contact (10) has no label and an empty shown (MediaBubble draws it) and adds vcard (every card's vCard
// joined by "\r\n") and contactInfo; a poll (11) keeps the question as shown and adds Polls::fill's keys.
// Returns true for a service line (kinds 6 and 13): then shown is the whole line and label is not used.
bool fill(int kind, const QString &chat, const QString &id, const QString &text,
          const QVariantMap &extra, bool out, const QString &sender, const QString &time,
          const QLocale &locale, QVariantMap &data, QString &label, QString &shown);

// The bubble's text as HTML, when `extra` has mentions with a page to open whose "@name" is in `shown`, or
// when `shown` has WhatsApp's styles (see Markup.h): escaped, a newline a <br/>, U+20E3 dropped as the
// Label does, each "@name" an anchor to "hbmention:<key>". "" otherwise: the Label then shows `shown` as
// plain text. With `urls` (our own messages), each web address is an anchor too, which MessageCard
// colours: ActiveText draws links in the theme's primary colour, green on our green bubble.
QString html(const QString &shown, const QVariantMap &extra, bool urls = false);
}

#endif
