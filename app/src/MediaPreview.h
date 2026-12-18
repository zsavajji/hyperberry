#ifndef MEDIAPREVIEW_H
#define MEDIAPREVIEW_H

#include <QByteArray>
#include <QSharedPointer>
#include <QSize>
#include <QString>

namespace MediaPreview {

struct Source {
    QString chat, id, path;
    QByteArray thumb;
    int kind;
    bool covered;
    qint64 size;
};

struct Result {
    QString file;
    QByteArray bytes;
    QSize dimensions;
    bool animated, published;
    Result() : animated(false), published(false) {}
};

Result make(QWeakPointer<Source> request);

}

#endif
