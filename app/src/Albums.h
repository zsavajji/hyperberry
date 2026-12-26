#ifndef ALBUMS_H
#define ALBUMS_H

#include <string>
#include <vector>

// WhatsApp's own display rule for which shown messages are one album. Plain C++ and no Qt, so a host-side check can run it.
namespace Albums {
static const long long kGap = 60;
// Forwards need no upload: an album's leave together, and a picture forwarded by itself a moment later is not one of them.
static const long long kForwardGap = 5;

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
// Whether two adjacent visible rows, oldest first, can belong to the same album.
bool joins(const Row &older, const Row &newer);
// Length of the first eligible run, even when it is too short to form an album.
int leadingRun(const std::vector<Row> &rows);
// Runs of 4 or more consecutive rows (oldest first) that are each a photo or video without caption or quote, all ours or
// all from one sender, all forwarded or none, each at most 60 s (forwarded: 5 s) after the one before and on the same day.
std::vector<Run> find(const std::vector<Row> &rows);
}

#endif
