#ifndef MARKUP_H
#define MARKUP_H

#include "drawable.h"

#include <QString>
#include <QStringList>

// WhatsApp's text styles as the rich text a Label shows: *bold*, _italic_, ~strike~, `mono` and ```block```. Only QtCore,
// so a host-side test builds it.
namespace Markup {
inline QString escaped(QString s)
{
    s.replace('&', "&amp;").replace('<', "&lt;").replace('>', "&gt;").replace('"', "&quot;");
    return s.replace('\n', "<br/>");
}

inline bool word(const QString &s, int i)
{
    return i >= 0 && i < s.size() && s.at(i).isLetterOrNumber();
}

// Where the span whose `n`-char mark opens at s[i] closes (the index of its closing mark), or -1.
// WhatsApp's rule: the opening mark follows a non-letter (or starts the text) and a non-space
// follows it; the closing one follows a non-space and a non-letter (or the end) follows it; a span
// stays on its line, a block (n == 3) doesn't have to.
inline int closing(const QString &s, int i, int n, int to)
{
    const QString mark = s.mid(i, n);
    const bool block = n == 3;
    if (word(s, i - 1) || i + n >= to || (!block && (s.at(i + n).isSpace() || s.at(i + n) == mark.at(0))))
        return -1;
    for (int k = i + n + 1; k + n <= to; ++k) {
        if (!block && s.at(k) == '\n')
            return -1;
        if (s.at(k) == mark.at(0) && s.mid(k, n) == mark && (block || !s.at(k - 1).isSpace()) && !word(s, k + n))
            return k;
    }
    return -1;
}

// inner between a style's tags, which close around a flag (drawable.h): only our emoji font has its code point, and a style has a font
// of its own.
inline QString wrapped(const QString &open, const QString &inner, const QString &close)
{
    QString out = open;
    for (int i = 0; i < inner.size(); ++i) {
        if (inner.at(i).unicode() == 0xDB80 && i + 1 < inner.size()) // the first half of every flag's code point
            out += close + inner.mid(i++, 2) + open;
        else
            out += inner.at(i);
    }
    out += close;
    return out.remove(open + close); // a flag at either end leaves an empty style
}

// s[from, to) as rich text; `styled` says whether any span was made.
inline QString span(const QString &s, int from, int to, bool &styled)
{
    QString out;
    for (int i = from; i < to;) {
        const QChar c = s.at(i);
        const int n = s.mid(i, 3) == "```" ? 3 : 1;
        const char *tag = c == '*' ? "b" : c == '_' ? "i" : c == '~' ? "s" : c == '`' ? "tt" : 0;
        const int k = tag ? closing(s, i, n, to) : -1;
        if (k < 0) {
            out += escaped(QString(c));
            ++i;
            continue;
        }
        styled = true;
        // Mono keeps its marks and text as typed; the others nest.
        const QString inner = c == '`' ? escaped(s.mid(i + n, k - i - n)) : span(s, i + n, k, styled);
        // In the body's fonts (ChatPane's emoji style) a Label draws an <i> upright once anything follows it, the time's blanks too, and a <b>
        // smeared and too wide; a span of sans-serif gets the real faces, any list with HBEmoji in it doesn't. Measured by width, debug/italic.
        // ponytail: an emoji inside either is the phone's own, not ours; close the span around emoji if that shows.
        const bool sans = c == '_' || c == '*';
        const QString name = QString::fromLatin1(tag);
        out += wrapped((sans ? "<span style=\"font-family:sans-serif\"><" : "<") + name + ">", inner,
                       "</" + name + (sans ? "></span>" : ">"));
        i = k + n;
    }
    return out;
}

// The text as rich text, as a Label can draw it (drawable.h); "" when it has no style (the Label then shows it as plain text).
inline QString html(const QString &text)
{
    if (text.indexOf('*') < 0 && text.indexOf('_') < 0 && text.indexOf('~') < 0 && text.indexOf('`') < 0)
        return QString();
    const QString s = drawable(text);
    bool styled = false;
    const QString out = span(s, 0, s.size(), styled);
    return styled ? out : QString();
}

// The text in a style's marks, as the composer sends it: a pair a line, a span not crossing one, with the spaces at its ends left
// outside (closing()'s rule). A ``` block takes the whole text in one pair.
inline QString marked(const QString &s, const QString &mark)
{
    const QStringList lines = mark.size() == 3 ? QStringList(s) : s.split('\n');
    QStringList out;
    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines.at(i), core = line.trimmed();
        const int at = line.indexOf(core);
        out << (core.isEmpty() ? line : line.left(at) + mark + core + mark + line.mid(at + core.size()));
    }
    return out.join("\n");
}

} // namespace Markup

#endif
