#ifndef EMOJISEARCH_H
#define EMOJISEARCH_H

#include "emojiNames.h"

#include <QString>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace EmojiSearch {

// An emoji's name and other words in the phone's language (assets/emoji-names, a line each in kEmojiNames' order), folded.
struct Local
{
    std::string name;
    std::string words;
};

// Lower case, no accents, words apart by one space: as scripts/gen-emoji-local.py folded the files.
inline QString fold(const QString &text)
{
    const QString apart = text.toLower().normalized(QString::NormalizationForm_KD);
    QString out;
    for (int i = 0; i < apart.size(); ++i) {
        const QChar c = apart.at(i);
        const ushort u = c.unicode();
        if ((u >= 0x300 && u <= 0x36F) || u == 0x200C || u == 0x200D || u == 0xFE0F)
            continue;
        switch (u) {
        case 0x111: out += 'd'; break;
        case 0x142: out += 'l'; break;
        case 0xF8: out += 'o'; break;
        case 0x131: out += 'i'; break;
        case 0xDF: out += "ss"; break;
        case 0x153: out += "oe"; break;
        case 0xE6: out += "ae"; break;
        default: out += c.isLetterOrNumber() || c.isMark() || u == '+' || u == '-' ? c : QChar(' ');
        }
    }
    return out.simplified();
}

// ASCII only: std::tolower goes by the process's locale.
inline char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }

// Whether a word of `text` (split at spaces and underscores) starts with `word`.
inline bool hasWord(const char *text, const std::string &word)
{
    for (const char *p = text; *p;) {
        if (std::strncmp(p, word.c_str(), word.size()) == 0)
            return true;
        while (*p && *p != ' ' && *p != '_')
            ++p;
        while (*p == ' ' || *p == '_')
            ++p;
    }
    return false;
}

// 2 when one of the shortcodes is `code`, 1 when one starts with it, else 0.
inline int codeMatch(const char *codes, const std::string &code)
{
    int best = 0;
    for (const char *p = codes; *p;) {
        const char *end = p;
        while (*end && *end != ' ')
            ++end;
        const std::string one(p, end);
        if (one == code)
            return 2;
        if (one.compare(0, code.size(), code) == 0)
            best = 1;
        p = *end ? end + 1 : end;
    }
    return best;
}

// The rows of kEmojiNames for what was typed, folded ("heart", "red hea", "thumbs up", "cuore"), at most `limit`: the shortcode
// itself; those that start with it; a local name that starts with it, the short ones first ("cuore rosso" before "cuore con
// freccia"); those whose shortcodes and names hold each word (as a word's start); then with the other words too. Each in the
// picker's order. local: empty in English.
inline std::vector<int> find(const std::string &typed, int limit, const std::vector<Local> &local = std::vector<Local>())
{
    std::vector<std::string> words;
    std::string code;
    for (std::string::size_type i = 0; i <= typed.size(); ++i) {
        const char c = i < typed.size() ? lower(typed[i]) : ' ';
        if (c == ' ' || c == '_') {
            if (words.empty() || !words.back().empty())
                words.push_back(std::string());
        } else {
            if (words.empty())
                words.push_back(std::string());
            words.back() += c;
        }
    }
    while (!words.empty() && words.back().empty())
        words.pop_back();
    if (!words.empty() && words.front().empty())
        words.erase(words.begin());
    std::vector<int> found;
    if (words.empty())
        return found;
    std::string phrase;
    for (std::string::size_type i = 0; i < words.size(); ++i) {
        code += (i ? "_" : "") + words[i];
        phrase += (i ? " " : "") + words[i];
    }
    std::vector<int> ranks[6];
    const int count = sizeof kEmojiNames / sizeof *kEmojiNames;
    for (int i = 0; i < count; ++i) {
        const EmojiName &e = kEmojiNames[i];
        const Local *own = i < int(local.size()) ? &local[i] : 0;
        const int match = codeMatch(e.codes, code);
        int rank = match == 2 ? 0 : match == 1 ? 1 : 4;
        if (rank == 4 && own && own->name.compare(0, phrase.size(), phrase) == 0)
            rank = std::count(own->name.begin(), own->name.end(), ' ') < 2 ? 2 : 3;
        for (std::string::size_type w = 0; w < words.size() && rank >= 4 && rank < 6; ++w) {
            if (hasWord(e.codes, words[w]) || hasWord(e.name, words[w]) || (own && hasWord(own->name.c_str(), words[w])))
                continue;
            rank = hasWord(e.words, words[w]) || (own && hasWord(own->words.c_str(), words[w])) ? 5 : 6;
        }
        if (rank < 6)
            ranks[rank].push_back(i);
    }
    for (int r = 0; r < 6; ++r) {
        for (std::string::size_type i = 0; i < ranks[r].size() && int(found.size()) < limit; ++i)
            found.push_back(ranks[r][i]);
    }
    return found;
}

// The emoji of a whole shortcode, without its colons; "" for none.
inline const char *byCode(std::string code)
{
    for (std::string::size_type i = 0; i < code.size(); ++i)
        code[i] = lower(code[i]);
    for (unsigned i = 0; i < sizeof kEmojiNames / sizeof *kEmojiNames; ++i) {
        if (codeMatch(kEmojiNames[i].codes, code) == 2)
            return kEmojiNames[i].emoji;
    }
    return "";
}

}

#endif
