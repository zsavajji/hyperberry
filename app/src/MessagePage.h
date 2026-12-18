#ifndef MESSAGEPAGE_H
#define MESSAGEPAGE_H

namespace MessagePage {

static const int kMinimum = 20;
static const int kMaximum = 50;
static const int kQueryLimit = kMaximum + 1;
static const char kBefore[] = " AND ts <= ? AND (ts < ? OR rowid < ?)";

inline bool takeRow(int count, int lastDay, int day)
{
    return count < kMaximum && (count < kMinimum || lastDay == day);
}

}

#endif
