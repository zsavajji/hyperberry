#ifndef COLORS_H
#define COLORS_H

#include <QString>
#include <QStringList>

// One of n colours for a key (a jid, a sender), the same on every run. Not qHash: Qt 4's string hash keeps the
// last character in its low bits, so every "…@s.whatsapp.net" got one colour. FNV-1a spreads them.
inline const char *pickColor(const QString &key, const char *const *colors, int n)
{
    uint h = 2166136261u;
    for (int i = 0; i < key.size(); ++i) {
        h ^= key.at(i).unicode();
        h *= 16777619u;
    }
    return colors[h % n];
}

// Tile colours, from the BB10 guidelines' icon palette and accents.
static const char *const kColors[] = { "#779933", "#CC3F10", "#087099", "#A30D7E" };
static const int kColorCount = sizeof kColors / sizeof *kColors;

// Sender name colours; light enough to read on the dark card. Shared by the chat's cards and the group info
// page, so a member has one colour in both.
static const char *const kSenders[] = { "#4FC3F7", "#FF8A65", "#AED581", "#BA68C8", "#FFD54F",
                                        "#4DB6AC", "#F06292", "#7986CB" };
static const int kSenderCount = sizeof kSenders / sizeof *kSenders;

// The same hues, deep enough to read on Bright's light cards.
static const char *const kSendersBright[] = { "#0277BD", "#D84315", "#558B2F", "#8E24AA", "#A67C00",
                                              "#00796B", "#C2185B", "#303F9F" };

// A sender colour as Bright shows it: its deep twin; anything else as it is.
inline QString onBright(const QString &color)
{
    for (int i = 0; i < kSenderCount; ++i)
        if (color.compare(QLatin1String(kSenders[i]), Qt::CaseInsensitive) == 0)
            return QLatin1String(kSendersBright[i]);
    return color;
}

inline QString firstChar(const QString &word)
{
    return word.left(word.at(0).isHighSurrogate() ? 2 : 1).toUpper();
}

// Up to two initials for a tile; "#" for a bare number.
inline QString initials(const QString &name)
{
    const QStringList words = name.split(' ', QString::SkipEmptyParts);
    if (words.isEmpty() || name.startsWith('+'))
        return "#";
    QString s = firstChar(words.first());
    if (words.size() > 1 && words.last().at(0).isLetter())
        s += firstChar(words.last());
    return s;
}

#endif
