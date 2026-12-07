#ifndef QRIMAGE_H
#define QRIMAGE_H

#include <QObject>
#include <QString>
#include <QVariant>

class QrImage : public QObject
{
    Q_OBJECT
public:
    explicit QrImage(QObject *parent = 0);

    // text as a QR code: black modules on white, with the standard 4-module quiet zone, each module a whole
    // number of pixels (no blur), as large as fits in size px. Empty when text is empty or doesn't fit.
    Q_INVOKABLE QVariant image(const QString &text, int size);
};

#endif
