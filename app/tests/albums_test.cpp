// c++ -std=c++11 app/tests/albums_test.cpp app/src/Albums.cpp -o /tmp/albums_test && /tmp/albums_test
#include "../src/Albums.h"

#include <assert.h>
#include <stdio.h>

static std::vector<Albums::Row> rows(int n, int forwardedFrom)
{
    std::vector<Albums::Row> v;
    for (int i = 0; i < n; ++i) {
        Albums::Row r = { 100 + i, 1, 1, false, false, false, false, i >= forwardedFrom, true, "" };
        v.push_back(r);
    }
    return v;
}

int main()
{
    assert(Albums::find(rows(6, 6)).size() == 1);     // none forwarded
    const std::vector<Albums::Run> all = Albums::find(rows(6, 0)); // a forwarded album
    assert(all.size() == 1 && all[0].start == 0 && all[0].count == 6);
    const std::vector<Albums::Run> mixed = Albums::find(rows(9, 5)); // ours, then forwarded ones: apart
    assert(mixed.size() == 2 && mixed[0].count == 5 && mixed[1].count == 4);
    assert(Albums::find(rows(3, 0)).empty());
    std::vector<Albums::Row> later = rows(7, 0); // an album, then one picture by itself 21 s later
    later[6].ts += 20;
    const std::vector<Albums::Run> apart = Albums::find(later);
    assert(apart.size() == 1 && apart[0].count == 6);
    later = rows(7, 7); // not forwarded: uploads take their time
    later[6].ts += 20;
    assert(Albums::find(later)[0].count == 7);
    puts("albums: ok");
    return 0;
}
