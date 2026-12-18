// clang++ -O2 -std=c++17 app/tests/message_index_test.cpp app/src/MessageIndex.cpp app/src/Albums.cpp $(pkg-config --cflags --libs Qt6Core) -o /private/tmp/message_index_test
#include "../src/Albums.h"
#include "../src/MessageIndex.h"

#include <QElapsedTimer>

#include <cassert>
#include <cstdio>

using Msg = MessageIndex::Msg;
using Entry = MessageIndex::Entry;

static QList<Entry> group(const QList<Msg> &rows, const QSet<QString> &hidden)
{
    std::vector<Albums::Row> candidates;
    QList<int> shown;
    for (int i = 0; i < rows.size(); ++i) {
        const Msg &m = rows.at(i);
        if (hidden.contains(m.id))
            continue;
        candidates.push_back({m.ts, m.day, m.kind, m.data.value("deleted").toBool(),
                              !m.data.value("text").toString().isEmpty(),
                              !m.data.value("quote").toString().isEmpty(),
                              m.data.value("spoiler").toBool(), m.data.value("forwarded").toInt() > 0,
                              m.data.value("out").toBool(), m.who.toStdString()});
        shown.append(i);
    }
    const int withheld = Albums::leadingRun(candidates);
    candidates.erase(candidates.begin(), candidates.begin() + withheld);
    shown.remove(0, withheld);
    const auto runs = Albums::find(candidates);
    size_t run = 0;
    QList<Entry> units;
    for (int i = 0; i < shown.size();) {
        Entry e;
        e.msg = shown.at(i);
        e.key = rows.at(e.msg).id;
        if (run < runs.size() && runs[run].start == i) {
            const int end = i + runs[run++].count;
            QStringList ids;
            for (; i < end; ++i) {
                e.members.append(shown.at(i));
                ids.append(rows.at(shown.at(i)).id);
            }
            e.key.prepend("album:");
            e.sig = ids.join(",");
        } else {
            ++i;
        }
        units.append(e);
    }
    QList<Entry> entries;
    for (int i = units.size() - 1; i >= 0; --i) {
        entries.append(units.at(i));
        const int day = rows.at(units.at(i).msg).day;
        if (i == 0 || day != rows.at(units.at(i - 1).msg).day) {
            const QString title = QString::number(day);
            entries.append({"day:" + title, title, -1, {}, {}});
        }
    }
    return entries;
}

static QList<Msg> sample(int count)
{
    QList<Msg> rows;
    for (int i = 0; i < count; ++i) {
        Msg m{};
        m.id = QString::number(i);
        m.ts = 1700000000 + i;
        m.rowid = i + 1;
        m.day = 2460263 + (i >= count / 2);
        m.who = "alice";
        m.pending = i == count - 1;
        m.data["id"] = m.id;
        m.data["out"] = true;
        m.data["state"] = 1;
        if (i < 2 || (i >= 3 && i <= 8) || i == 10) {
            m.kind = 1;
            m.data["media"] = "photo";
            m.thumb = "encoded photo";
            m.data["thumb"] = "opaque photo";
            m.data["hasThumb"] = true;
        } else {
            m.data["text"] = "message";
        }
        if (i == 12) {
            m.kind = 11;
            m.data["poll"] = true;
            m.data["voted"] = false;
        }
        rows.append(m);
    }
    rows[10].quoteThumb = "encoded quote";
    rows[10].data["quote"] = "quoted message";
    rows[10].data["quoteThumb"] = "opaque quote";
    rows[10].preview.reset(new MediaPreview::Source{"chat", "10", "photo.jpg", "encoded photo", 1, false, 100});
    rows[10].previewRequested = true;
    rows[10].previewFile = "cached.jpg";
    rows[10].previewCheckAfter = 42;
    rows[10].data["animated"] = false;
    rows[10].data["ratio"] = 1.5;
    return rows;
}

static void checkRows(const QList<Msg> &actual, const QList<Msg> &expected)
{
    assert(actual.size() == expected.size());
    for (int i = 0; i < actual.size(); ++i) {
        const Msg &a = actual.at(i), &b = expected.at(i);
        assert(a.id == b.id && a.ts == b.ts && a.rowid == b.rowid && a.day == b.day);
        assert(a.kind == b.kind && a.who == b.who && a.service == b.service && a.pending == b.pending);
        assert(a.data == b.data && a.thumb == b.thumb && a.quoteThumb == b.quoteThumb);
        assert(a.preview == b.preview && a.previewRequested == b.previewRequested);
        assert(a.previewFile == b.previewFile && a.previewCheckAfter == b.previewCheckAfter);
    }
}

static void checkRebuild(const MessageIndex &index, const QList<Entry> &entries,
                         const QList<Msg> &actual, const QList<Msg> &expected,
                         const QSet<QString> &hidden)
{
    checkRows(actual, expected);
    const auto rebuiltEntries = group(expected, hidden);
    assert(entries.size() == rebuiltEntries.size());
    MessageIndex rebuilt;
    rebuilt.rebuild(expected, rebuiltEntries);
    for (int i = 0; i < entries.size(); ++i) {
        const Entry &a = entries.at(i), &b = rebuiltEntries.at(i);
        assert(a.key == b.key && a.title == b.title && a.msg == b.msg);
        assert(a.members == b.members && a.sig == b.sig);
        assert(index.entryOf(a.key) == i && rebuilt.entryOf(a.key) == i);
    }
    for (int i = 0; i < actual.size(); ++i) {
        const QString &id = actual.at(i).id;
        assert(index.rowOf(id) == i && rebuilt.rowOf(id) == i);
        assert(index.entryOf(id) == rebuilt.entryOf(id));
    }
}

static void run(int count)
{
    const QSet<QString> hidden{"5"};
    QList<Msg> rows = sample(count), expected = rows;
    const auto entries = group(rows, hidden);
    MessageIndex index;
    index.rebuild(rows, entries);
    checkRebuild(index, entries, rows, expected, hidden);
    assert(index.entryOf("0") == -1 && index.entryOf("1") == -1 && index.entryOf("5") == -1);
    assert(index.entryOf("absent") == -1 && index.rowOf("absent") == -1);
    const int album = index.entryOf("album:3");
    assert(album >= 0 && entries.at(album).members == (QList<int>{3, 4, 6, 7, 8}));
    assert(index.entryOf("day:2460263") >= 0);

    auto accept = [&](const QList<Msg> &fresh, const QSet<int> &visible, const QList<int> &changedRows) {
        QStringList asked;
        for (const Msg &m : fresh)
            asked.append(m.id);
        QSet<int> touched;
        QList<int> changed;
        assert(index.replace(rows, asked, fresh, touched, changed));
        assert(touched == visible && changed == changedRows);
        checkRebuild(index, entries, rows, expected, hidden);
    };

    Msg receipt = rows.at(11);
    receipt.data["state"] = 3;
    expected[11] = receipt;
    accept({receipt}, {index.entryOf("11")}, {11});

    Msg photo = rows.at(10);
    photo.preview.reset(new MediaPreview::Source(*photo.preview));
    photo.previewRequested = false;
    photo.previewFile.clear();
    photo.previewCheckAfter = 0;
    photo.data["thumb"] = "different opaque photo object";
    photo.data["quoteThumb"] = "different opaque quote object";
    photo.data["hasThumb"] = false;
    photo.data["ratio"] = 0;
    accept({photo}, {}, {});
    photo.data["quoteThumb"] = expected.at(10).data.value("quoteThumb");
    photo.data["state"] = 4;
    expected[10].data["state"] = 4;
    accept({photo}, {index.entryOf("10")}, {10});

    Msg updated = rows.at(10);
    updated.thumb = "new encoded photo";
    updated.data["thumb"] = "new opaque photo";
    updated.preview.reset(new MediaPreview::Source(*updated.preview));
    updated.preview->thumb = updated.thumb;
    updated.previewRequested = false;
    updated.previewFile.clear();
    updated.previewCheckAfter = 0;
    expected[10] = updated;
    accept({updated}, {index.entryOf("10")}, {10});
    updated.quoteThumb = "new encoded quote";
    updated.data["quoteThumb"] = "new opaque quote";
    expected[10] = updated;
    accept({updated}, {index.entryOf("10")}, {10});

    Msg vote = rows.at(12);
    vote.data["votesText"] = "Alice";
    vote.data["voted"] = true;
    expected[12] = vote;
    accept({vote}, {index.entryOf("12")}, {12});

    Msg metadata = rows.at(13);
    metadata.data["readOnly"] = true;
    expected[13] = metadata;
    accept({metadata}, {index.entryOf("13")}, {13});
    metadata.data["reactions"] = QString::fromUtf8("👍");
    metadata.data["reactionCount"] = 1;
    expected[13] = metadata;
    accept({metadata}, {index.entryOf("13")}, {13});
    metadata.data["original"] = metadata.data.value("text");
    metadata.data["text"] = "messaggio";
    metadata.data["translated"] = true;
    expected[13] = metadata;
    accept({metadata}, {index.entryOf("13")}, {13});

    Msg first = rows.at(3), second = rows.at(7), hiddenRow = rows.at(5), withheld = rows.at(0);
    first.data["state"] = 3;
    second.data["state"] = 4;
    hiddenRow.data["state"] = 2;
    withheld.data["state"] = 2;
    expected[3] = first;
    expected[7] = second;
    expected[5] = hiddenRow;
    expected[0] = withheld;
    accept({first, second, hiddenRow, withheld}, {album}, {3, 7});

    auto reject = [&](const QStringList &asked, const QList<Msg> &fresh) {
        QSet<int> touched;
        QList<int> changed;
        assert(!index.replace(rows, asked, fresh, touched, changed));
        assert(touched.isEmpty() && changed.isEmpty());
        checkRebuild(index, entries, rows, expected, hidden);
    };
    Msg bad = rows.at(4);
    ++bad.ts;
    reject({bad.id}, {bad});
    bad = rows.at(4);
    ++bad.rowid;
    reject({bad.id}, {bad});
    bad = rows.at(4);
    ++bad.day;
    reject({bad.id}, {bad});
    bad = rows.at(4);
    bad.who = "bob";
    reject({bad.id}, {bad});
    bad = rows.at(4);
    for (const QString &field : QStringList{"text", "quote", "deleted", "spoiler", "forwarded", "out"}) {
        bad = rows.at(4);
        bad.data[field] = field == "out" ? 0 : 1;
        reject({bad.id}, {bad});
    }
    bad = rows.at(11);
    bad.data["linkTitle"] = "link preview";
    reject({bad.id}, {bad});
    bad = rows.at(4);
    bad.id = "new";
    reject({bad.id}, {bad});
    reject({"4"}, {});
    bad = rows.last();
    bad.data["state"] = 2;
    reject({bad.id}, {bad});
    receipt.data["state"] = 4;
    bad = rows.at(4);
    bad.data["text"] = "new caption";
    reject({receipt.id, bad.id}, {receipt, bad});
}

static void timeReceipts()
{
    QList<Msg> rows = sample(1000);
    MessageIndex index;
    index.rebuild(rows, group(rows, {"5"}));
    Msg delivered = rows.at(11), read = delivered;
    delivered.data["state"] = 3;
    read.data["state"] = 4;
    const QList<Msg> updates[] = {{delivered}, {read}};
    const QStringList asked{delivered.id};
    const int entry = index.entryOf(delivered.id);
    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < 1000; ++i) {
        QSet<int> touched;
        QList<int> changed;
        assert(index.replace(rows, asked, updates[i % 2], touched, changed));
        assert(touched.size() == 1 && touched.contains(entry));
        assert(changed.size() == 1 && changed.first() == 11);
    }
    std::printf("1000 single receipts in 1000 rows: %lld us\n", timer.nsecsElapsed() / 1000);
}

int main()
{
    run(50);
    run(1000);
    timeReceipts();
}
