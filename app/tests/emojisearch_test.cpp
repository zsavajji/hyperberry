// The emoji a typed name or shortcode finds, and drawable's flags. From the repository root, with Qt 4 or 5 core (a debian container with qtbase5-dev):
//   g++ -fPIC -std=c++11 -I app/src $(pkg-config --cflags --libs Qt5Core) app/tests/emojisearch_test.cpp -o /tmp/emojisearch_test && /tmp/emojisearch_test
#include "drawable.h"
#include "EmojiSearch.h"
#include "emojiTable.h"

#include <QFile>
#include <QSet>
#include <QStringList>
#include <assert.h>
#include <stdio.h>

static QStringList find(const char *typed, int limit = 300)
{
    QStringList out;
    const std::vector<int> found = EmojiSearch::find(typed, limit);
    for (unsigned i = 0; i < found.size(); ++i)
        out << QString::fromUtf8(kEmojiNames[found[i]].emoji);
    return out;
}

static QString u(const char *s) { return QString::fromUtf8(s); }

// assets/emoji-names, as EmojiModel reads it.
static std::vector<EmojiSearch::Local> names(const char *language)
{
    std::vector<EmojiSearch::Local> out;
    QFile file(QString("app/assets/emoji-names/%1.txt").arg(language));
    assert(file.open(QIODevice::ReadOnly));
    foreach (const QByteArray &line, file.readAll().split('\n')) {
        // Folding what is folded changes nothing: Qt's and the script's agree.
        assert(EmojiSearch::fold(QString::fromUtf8(line).replace('\t', ' ')) == QString::fromUtf8(line).replace('\t', ' ').simplified());
        EmojiSearch::Local one;
        one.name = line.split('\t').value(0).constData();
        one.words = line.split('\t').value(1).constData();
        out.push_back(one);
    }
    assert(out.size() == sizeof kEmojiNames / sizeof *kEmojiNames + 1); // and the empty one after the last line's end
    return out;
}

static QStringList findIn(const char *language, const char *typed)
{
    QStringList out;
    const std::vector<int> found = EmojiSearch::find(EmojiSearch::fold(u(typed)).toUtf8().constData(), 300, names(language));
    for (unsigned i = 0; i < found.size(); ++i)
        out << u(kEmojiNames[found[i]].emoji);
    return out;
}

static QString flag(int n)
{
    const uint cp = 0xF0000 + n;
    return QString(QChar(QChar::highSurrogate(cp))) + QChar(QChar::lowSurrogate(cp));
}

int main()
{
    // Every emoji of the picker, in its order.
    QStringList table;
    for (unsigned g = 0; g < sizeof kEmojiTable / sizeof *kEmojiTable; ++g)
        table += u(kEmojiTable[g].emoji).split(' ');
    assert(table.size() == int(sizeof kEmojiNames / sizeof *kEmojiNames));
    for (int i = 0; i < table.size(); ++i)
        assert(table[i] == u(kEmojiNames[i].emoji));

    // The shortcode itself first, then those that start with it, then a word of a name.
    QStringList r = find("heart");
    assert(r.first() == u("❤️"));
    assert(r.indexOf(u("😍")) > 0 && r.indexOf(u("😍")) < r.indexOf(u("💖"))); // heart_eyes, sparkling_heart
    assert(find("HEART") == r && find("heart ") == r);
    assert(find("hear").contains(u("❤️")));
    assert(find("red hea").first() == u("❤️"));
    assert(find("thumbs up").first() == u("👍") && find("thumbs_up").first() == u("👍") && find("+1").first() == u("👍"));
    assert(find("love").contains(u("❤️"))); // one of its other words
    assert(!find("eart").contains(u("❤️")) && find("eart").contains(u("🌍"))); // a word's start ("earth"), not its middle
    assert(find("").isEmpty() && find(" _ ").isEmpty() && find("zzzz").isEmpty() && find("\xC3\xA8").isEmpty());
    assert(find("a", 5).size() == 5);
    // Flags, by country, by letters, and all of them.
    assert(find("italy").first() == u("🇮🇹") && find("it").first() == u("🇮🇹") && find("england").first() == u("🏴󠁧󠁢󠁥󠁮󠁧󠁿"));
    assert(find("flag").size() >= 262);

    // The phone's language beside English.
    assert(findIn("it", "cuore").mid(0, 8).contains(u("❤️")) && findIn("it", "cuore rosso").first() == u("❤️"));
    assert(findIn("it", "heart").first() == u("❤️") && findIn("it", "italia").first() == u("🇮🇹"));
    assert(findIn("it", "gioia").contains(u("😂")) && findIn("it", "CITTÀ") == findIn("it", "citta") && !findIn("it", "citta").isEmpty());
    assert(findIn("fr", "cœur").contains(u("❤️")) && findIn("fr", "coeur") == findIn("fr", "Cœur"));
    assert(findIn("de", "herz").contains(u("❤️")) && findIn("es", "corazón").contains(u("❤️")));
    assert(findIn("ru", "сердце").contains(u("❤️")) && findIn("uk", "серце").contains(u("❤️")) && findIn("pl", "serce").contains(u("❤️")));
    assert(findIn("hi", "दिल").contains(u("❤️")) && findIn("id", "hati").contains(u("❤️")) && findIn("vi", "trái tim").contains(u("❤️")));

    assert(u(EmojiSearch::byCode("heart")) == u("❤️") && u(EmojiSearch::byCode("Joy")) == u("😂"));
    assert(u(EmojiSearch::byCode("thumbsup")) == u("👍"));
    assert(!*EmojiSearch::byCode("hear") && !*EmojiSearch::byCode(""));

    // Drawing: a flag is one private code point; anything else as it was.
    assert(drawable(u("ciao 🇮🇹!")) == u("ciao ") + flag(8 * 26 + 19) + "!");
    assert(drawable(u("🇮🇹🇫🇷")) == flag(8 * 26 + 19) + flag(5 * 26 + 17));
    assert(drawable(u("🇿🇿🇮🇹")) == u("🇿🇿") + flag(8 * 26 + 19)); // no such country: both letters stay, the next pair is whole
    assert(drawable(u("🇮")) == u("🇮") && drawable(u("a🇮 🇹")) == u("a🇮 🇹"));
    assert(drawable(u("🏴󠁧󠁢󠁥󠁮󠁧󠁿🏴󠁧󠁢󠁷󠁬󠁳󠁿")) == flag(676) + flag(678));
    assert(drawable(u("🏴")) == u("🏴") && drawable(u("🏴‍☠️")) == u("🏴‍☠️"));
    assert(drawable(u("1️⃣")) == u("1️") && drawable(u("")) == u("") && drawable(u("😂 text")) == u("😂 text"));
    // Every flag of the picker is drawn as its own.
    QSet<QString> flags;
    foreach (const QString &e, table) {
        const QString d = drawable(e);
        if (d != e)
            flags << d;
    }
    assert(flags.size() == 262);
    printf("emojisearch: ok\n");
    return 0;
}
