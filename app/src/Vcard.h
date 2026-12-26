#ifndef VCARD_H
#define VCARD_H

#include <QRegExp>
#include <QString>
#include <QStringList>

namespace Vcard {
// The phone numbers of a contact file's first card, as they are saved, mobile ones first.
inline QStringList phones(QString text)
{
    text.replace("\r\n", "\n");
    text.remove(QRegExp("\n[ \t]")); // a long line is folded
    QStringList mobile, others;
    foreach (const QString &line, text.split('\n')) {
        if (line.trimmed().compare("END:VCARD", Qt::CaseInsensitive) == 0)
            break;
        QRegExp tel("(?:[^.:;]+\\.)?TEL((?:;[^:]*)?):(.+)", Qt::CaseInsensitive); // item1.TEL;TYPE=CELL:+39...
        if (!tel.exactMatch(line))
            continue;
        QString number = tel.cap(2).trimmed();
        if (number.startsWith("tel:", Qt::CaseInsensitive)) // vCard 4
            number.remove(0, 4);
        if (!number.isEmpty() && !mobile.contains(number) && !others.contains(number))
            (tel.cap(1).contains("CELL", Qt::CaseInsensitive) ? mobile : others) << number;
    }
    return mobile + others;
}

// "audio" or "video" from a row of ../contacts-patch that calls, else "". Ask it of the invocation's own data only: a contact file anyone sent must not call.
inline QString call(const QString &data)
{
    QRegExp line("(?:^|\n)X-HYPERBERRY-CALL:(audio|video)(?:\n|$)");
    return line.indexIn(data) < 0 ? QString() : line.cap(1);
}
}

#endif
