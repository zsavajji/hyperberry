// c++ -std=c++98 -Wall -I app/src app/tests/call_playout_test.cpp -o /tmp/t && /tmp/t
#include "CallPlayout.h"
#include <cassert>
#include <cstdio>

// A device that plays 32 ms fragments, and frames that come at the given times: how often it ran dry.
static int run(const int *frames, int count, int stallAt, int stallMs, CallPlayout &p)
{
    int dry = 0, next = 0, left = 0;
    long long queueEnds = 0, now = 0;
    while (next < count) {
        if (now >= stallAt && now < stallAt + stallMs)
            now = stallAt + stallMs; // the thread wasn't run
        int ms = 0;
        if (frames[next] <= now) {
            ms = p.frame(now) + 60 + left;
            next++;
        } else if (p.waitMs(now) == 0) {
            p.filled();
            ms = 32;
        } else {
            now++;
            continue;
        }
        left = ms % 32;
        for (; ms >= 32; ms -= 32) {
            if (queueEnds > 0 && queueEnds < now)
                dry++;
            queueEnds = (queueEnds > now ? queueEnds : now) + 32;
            p.wrote(now, 32);
        }
    }
    return dry;
}

int main()
{
    // 120 ms packets, a 300 ms pause, one packet 200 ms late, then 3 s of silence.
    const int frames[] = { 500, 500, 620, 620, 740, 740, 1160, 1160, 1280, 1280, 1600, 1600, 1640, 1640, 4700, 4700, 4820, 4820 };
    const int count = sizeof frames / sizeof frames[0];
    CallPlayout p;
    assert(run(frames, count, 1 << 30, 0, p) == 0);
    assert(p.leadTop() <= CallPlayout::LeadMost);
    CallPlayout held; // up to the margin, a thread that isn't run does no harm
    assert(run(frames, count, 3000, CallPlayout::Margin - 34, held) == 0);

    CallPlayout q;
    assert(q.waitMs(0) == 0);              // silence from the start
    q.filled();
    q.wrote(0, 32);
    assert(q.frame(10) == 120 - 22);       // the first frame gets the lead, less what is queued
    q.wrote(10, 98 + 60);
    assert(q.frame(70) == 0);              // no silence written between them
    assert(q.holes() == 0);
    q.dried(500);
    assert(q.waitMs(500) == 0 && q.frame(500) == 120 && q.holes() == 0); // 430 ms: a pause
    q.dried(700);
    assert(q.frame(700) == 180 && q.holes() == 1); // 200 ms: a hole
    printf("ok\n");
}
