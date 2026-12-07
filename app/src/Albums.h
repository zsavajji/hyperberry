#ifndef ALBUMS_H
#define ALBUMS_H

#include <string>
#include <vector>

// WhatsApp's own display rule for which shown messages are one album. Plain C++ and no Qt, so a host-side check can run it.
namespace Albums {
struct Row
{
    long long ts;
    int day;            // any number that is the same for the same day
    int kind;
    bool deleted;
    bool text;          // has a caption
    bool quote;
    bool spoiler;
    bool forwarded;
    bool out;
    std::string sender;
};
struct Run
{
    int start;
    int count;
};
// Runs of 4 or more consecutive rows (oldest first) that are each a photo or video without caption or quote, all ours or
// all from one sender, each at most 60 s after the one before and on the same day.
std::vector<Run> find(const std::vector<Row> &rows);
}

#endif
