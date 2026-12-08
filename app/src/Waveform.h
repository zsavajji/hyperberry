#ifndef WAVEFORM_H
#define WAVEFORM_H

#include <QByteArray>
#include <QVariant>

namespace Waveform {
// 32 bars, 6 px wide with a 6 px gap and 2 px rounded corners, 45 px tall in 381 px, white on transparent so QML
// tints it with filterColor. The BLOB is 64 values of 0 to 100; another length is resampled, an empty one gives
// all-minimum bars. Each bar is the higher of the two 64ths it covers.
QVariant image(const QByteArray &values);
// Only the bars whose first 64th is among the first `bars` 64ths, at their places: the played part, laid over the grey whole.
QVariant image(const QByteArray &values, int bars);
}

#endif
