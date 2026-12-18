// c++ -std=c++11 app/tests/album_page_test.cpp app/src/Albums.cpp -o /tmp/hb-album-page-test && /tmp/hb-album-page-test
#include "../src/Albums.h"

#include <cassert>
#include <vector>

using Rows = std::vector<Albums::Row>;

struct Unit {
    int day;
    std::vector<long long> members; // An empty member list represents a day header.

    bool operator==(const Unit &other) const
    {
        return day == other.day && members == other.members;
    }
};

using Units = std::vector<Unit>;

static Units group(const Rows &rows)
{
    const std::vector<Albums::Run> runs = Albums::find(rows);
    Units units;
    unsigned nextRun = 0;
    for (int i = 0; i < int(rows.size());) {
        const int day = rows[i].day;
        if (units.empty() || units.back().day != day)
            units.push_back(Unit{day, {}});
        int count = 1;
        if (nextRun < runs.size() && runs[nextRun].start == i)
            count = runs[nextRun++].count;
        Unit unit = {day, {}};
        while (count-- > 0)
            unit.members.push_back(rows[i++].ts);
        units.push_back(unit);
    }
    return units;
}

struct Display {
    Rows visible;
    Units units;

    void refresh()
    {
        units = group(visible);
    }

    void prepend(Rows older)
    {
        if (older.empty())
            return;
        int count = 0;
        if (!visible.empty() && Albums::joins(older.back(), visible.front()))
            count = Albums::leadingRun(visible);

        Rows prefix = older;
        prefix.insert(prefix.end(), visible.begin(), visible.begin() + count);
        Units merged = group(prefix);

        auto suffix = units.begin();
        if (suffix != units.end() && suffix->day == prefix.back().day)
            ++suffix;
        while (count > 0) {
            assert(suffix != units.end() && !suffix->members.empty());
            count -= int(suffix->members.size());
            ++suffix;
        }
        assert(count == 0);

        merged.insert(merged.end(), suffix, units.end());
        units.swap(merged);
        visible.insert(visible.begin(), older.begin(), older.end());
        assert(units == group(visible));
    }
};

static Albums::Row photo(long long ts, int day = 1)
{
    return Albums::Row{ts, day, 1, false, false, false, false, false, false, "alice"};
}

static void splitAlbum()
{
    for (int count = 1; count <= 3; ++count) {
        Display display;
        const Rows rows = {photo(1), photo(2), photo(3), photo(4)};
        auto split = rows.end() - count;
        display.prepend(Rows(split, rows.end()));
        assert(Albums::leadingRun(display.visible) == count);
        display.prepend(Rows(rows.begin(), split));
        const Units expected = {{1, {}}, {1, {1, 2, 3, 4}}};
        assert(display.units == expected);
    }
}

static void longAlbum()
{
    Display display;
    display.prepend({photo(8), photo(9), photo(10, 2)});
    display.prepend({photo(5), photo(6), photo(7)});
    display.prepend({photo(2), photo(3), photo(4)});
    display.prepend({photo(1, 0)});
    const Units expected = {
        {0, {}}, {0, {1}},
        {1, {}}, {1, {2, 3, 4, 5, 6, 7, 8, 9}},
        {2, {}}, {2, {10}}
    };
    assert(display.units == expected);
}

static void breaks()
{
    auto otherSender = photo(2);
    otherSender.sender = "bob";
    auto outgoing = photo(2);
    outgoing.out = true;
    auto captioned = photo(2);
    captioned.text = true;
    auto deleted = photo(2);
    deleted.deleted = true;
    auto text = photo(2);
    text.kind = 0;
    for (const auto &row : {otherSender, outgoing, captioned, deleted, text, photo(2, 2), photo(62)}) {
        Display display;
        display.prepend({row});
        assert(!Albums::joins(photo(1), row));
        display.prepend({photo(1)});
        assert(!display.units.back().members.empty());
        assert(display.units.back().members.size() == 1);
    }
    assert(Albums::leadingRun({}) == 0);
    assert(Albums::leadingRun({deleted, photo(3)}) == 0);

    Display display;
    display.prepend({photo(61), photo(62), photo(63)});
    assert(Albums::joins(photo(1), photo(61)));
    display.prepend({photo(1)});
    const Units expected = {{1, {}}, {1, {1, 61, 62, 63}}};
    assert(display.units == expected);
}

static void visibilityAndLiveAppend()
{
    auto hidden = photo(3);
    hidden.kind = 0;
    for (bool undone : {false, true}) {
        Display display;
        display.prepend({photo(4), photo(5)});
        display.visible.push_back(photo(6)); // A message arrives between history fetches.
        display.refresh();
        if (undone) {
            display.visible.insert(display.visible.begin(), hidden);
            display.refresh();
        }
        display.prepend({photo(1), photo(2)});
        assert(display.units.size() == (undone ? 7u : 2u));
    }
}

static Units showPage(const Rows &loaded, bool openRun)
{
    const int withheld = openRun ? Albums::leadingRun(loaded) : 0;
    return group(Rows(loaded.begin() + withheld, loaded.end()));
}

static void withholdOpenRun()
{
    auto text = photo(5);
    text.kind = 0;
    const Units textOnly = {{1, {}}, {1, {5}}};
    const Units complete = {{1, {}}, {1, {1, 2, 3, 4}}, {1, {5}}};
    for (int count = 1; count <= 3; ++count) {
        Rows loaded = {text};
        for (int ts = 4; ts > 4 - count; --ts)
            loaded.insert(loaded.begin(), photo(ts));
        assert(showPage(loaded, Albums::joins(photo(4 - count), loaded.front())) == textOnly);
        for (int ts = 4 - count; ts >= 1; --ts)
            loaded.insert(loaded.begin(), photo(ts));
        assert(showPage(loaded, false) == complete);
    }

    Rows loaded;
    for (int ts = 101; ts >= 52; --ts)
        loaded.insert(loaded.begin(), photo(ts));
    assert(loaded.size() == 50);
    assert(showPage(loaded, Albums::joins(photo(51), loaded.front())).empty());
    for (int ts = 51; ts >= 2; --ts)
        loaded.insert(loaded.begin(), photo(ts));
    assert(loaded.size() == 100);
    assert(showPage(loaded, Albums::joins(photo(1), loaded.front())).empty());
    loaded.insert(loaded.begin(), photo(1));
    Unit album = {1, {}};
    for (int ts = 1; ts <= 101; ++ts)
        album.members.push_back(ts);
    const Units expected = {{1, {}}, album};
    assert(showPage(loaded, false) == expected);
}

int main()
{
    splitAlbum();
    longAlbum();
    breaks();
    visibilityAndLiveAppend();
    withholdOpenRun();
}
