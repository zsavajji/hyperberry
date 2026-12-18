#ifndef MESSAGEREAD_H
#define MESSAGEREAD_H

#include <QLocale>
#include <QMetaType>
#include <QSharedPointer>
#include <QStringList>
#include <QVariantMap>

class QSqlDatabase;

// Value types only. The model owns the sole strong reference to an active read.
struct MessageRequest
{
    enum Kind { Page, Ids, Range, Meta, Pending, Target, Pins };
    Kind kind = Page;
    QWeakPointer<int> token;
    QString chat, translate, clock;
    QLocale locale;
    uint now = 0;
    bool group = false;
    bool before = false, floor = false;
    qint64 beforeTs = 0, beforeRow = 0, floorTs = 0, floorRow = 0;
    QStringList ids;
    QVariantList outgoing;
};

struct MessageRow
{
    qint64 ts = 0, rowid = 0;
    int day = 0, kind = 0;
    QString id, who;
    bool service = false;
    QVariantMap data;
    QVariantList columns;
    QByteArray storyThumb;
};

struct MessageRead
{
    MessageRequest request;
    bool ok = false, more = false, openRun = false;
    int unread = 0;
    QVariantList pins;
    QString translate;
    QList<MessageRow> rows; // oldest first
};

Q_DECLARE_METATYPE(MessageRequest)
Q_DECLARE_METATYPE(MessageRead)

bool prepareMessage(const MessageRequest &request, const QVariantList &columns, QSqlDatabase &db, MessageRow &row);
bool prepareOutgoing(const MessageRequest &request, const QVariantMap &entry, QSqlDatabase &db, MessageRow &row);
bool messageColumns(QSqlDatabase &db, const QString &chat, const QString &id, QVariantList &columns);

#endif
