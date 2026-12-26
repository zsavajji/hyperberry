#include "Albums.h"

static const int kMin = 4;

static bool fits(const Albums::Row &r)
{
    return (r.kind == 1 || r.kind == 2) && !r.deleted && !r.text && !r.quote && !r.spoiler;
}

static bool follows(const Albums::Row &p, const Albums::Row &r)
{
    return r.out == p.out && r.forwarded == p.forwarded && r.sender == p.sender && r.day == p.day && r.ts - p.ts <= (r.forwarded ? Albums::kForwardGap : Albums::kGap);
}

bool Albums::joins(const Row &older, const Row &newer)
{
    return fits(older) && fits(newer) && follows(older, newer);
}

int Albums::leadingRun(const std::vector<Row> &rows)
{
    if (rows.empty() || !fits(rows.front()))
        return 0;
    const int n = int(rows.size());
    int count = 1;
    while (count < n && joins(rows[count - 1], rows[count]))
        ++count;
    return count;
}

std::vector<Albums::Run> Albums::find(const std::vector<Row> &rows)
{
    std::vector<Run> runs;
    const int n = int(rows.size());
    int i = 0;
    while (i < n) {
        if (!fits(rows[i])) {
            ++i;
            continue;
        }
        int j = i + 1;
        while (j < n && joins(rows[j - 1], rows[j]))
            ++j;
        if (j - i >= kMin) {
            Run r = { i, j - i };
            runs.push_back(r);
        }
        i = j;
    }
    return runs;
}
