#ifndef DRAWABLE_H
#define DRAWABLE_H

#include "flagCodes.h"

#include <QString>

// What a Label is given for a text: the renderer applies none of the font's GSUB, so
// - U+20E3 goes: a keycap's digit and frame come from different fonts and the digit is lost;
// - a country's flag, two letters it drew one by one, becomes the private code point the emoji font has it under
//   (scripts/build-emoji-font.py), as England's, Scotland's and Wales's do.
// For drawing only: never store, send or copy it, and count no entity's offset in it.
inline QString drawable(const QString &text)
{
    static bool known[26 * 26];
    static bool ready = false;
    if (!ready) {
        for (const char *c = kFlagCodes; *c; c += 3)
            known[(c[0] - 'A') * 26 + c[1] - 'A'] = true;
        ready = true;
    }
    if (!text.contains(QChar(0x20E3)) && !text.contains(QChar(0xD83C)))
        return text;
    static const char *const kNations[] = { "gbeng", "gbsct", "gbwls" };
    QString out;
    out.reserve(text.size());
    const int size = text.size();
    for (int i = 0; i < size; ++i) {
        const ushort c = text.at(i).unicode();
        if (c == 0x20E3)
            continue;
        const ushort low = c == 0xD83C && i + 1 < size ? text.at(i + 1).unicode() : 0;
        int flag = -1, used = 0;
        if (low >= 0xDDE6 && low <= 0xDDFF && i + 3 < size && text.at(i + 2).unicode() == 0xD83C
            && text.at(i + 3).unicode() >= 0xDDE6 && text.at(i + 3).unicode() <= 0xDDFF) {
            const int pair = (low - 0xDDE6) * 26 + text.at(i + 3).unicode() - 0xDDE6;
            used = 4;
            flag = known[pair] ? pair : -1;
        } else if (low == 0xDFF4 && i + 13 < size) { // the black flag, five tag letters, the cancel tag
            for (int n = 0; n < 3 && flag < 0; ++n) {
                bool all = text.at(i + 12).unicode() == 0xDB40 && text.at(i + 13).unicode() == 0xDC7F;
                for (int k = 0; k < 5 && all; ++k)
                    all = text.at(i + 2 + 2 * k).unicode() == 0xDB40 && text.at(i + 3 + 2 * k).unicode() == 0xDC00 + kNations[n][k];
                if (all) {
                    flag = 676 + n;
                    used = 14;
                }
            }
        }
        if (flag >= 0) {
            const uint cp = 0xF0000 + flag;
            out += QChar(QChar::highSurrogate(cp));
            out += QChar(QChar::lowSurrogate(cp));
        } else {
            out += text.mid(i, qMax(used, 1)); // two letters that are no flag stay a pair, or the next one would start askew
        }
        i += qMax(used, 1) - 1;
    }
    return out;
}

#endif
