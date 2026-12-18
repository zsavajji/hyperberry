#include "MessageReader.h"

#include "Albums.h"
#include "MessagePage.h"
#include "Pins.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

namespace {

const char kDb[] = "message-reader";

// The three QUOTED are the quoted message's out, sender and sender_name, by its primary key. The reactions
// columns are the message's reactions, all and ours (sender '' is us); the engine makes that table when it
// migrates chats.db, before the UI reads it. The last two are a sticker's name and whether it is a favourite.
#define QUOTED(col) "(SELECT " col " FROM messages q WHERE q.chat = messages.chat AND q.id = messages.quote_id)"
static const char *const kColumns = "rowid, id, ts, out, state, sender, sender_name, kind, "
                                    "text, quote_preview, edited, deleted, "
                                    QUOTED("out") ", " QUOTED("sender") ", " QUOTED("sender_name") ", duration, waveform, media_state, played, "
                                    "thumb, width, height, size, path, "
                                    "(SELECT group_concat(emoji, ' ') FROM reactions r WHERE r.chat = messages.chat AND r.msg = messages.id), "
                                    "(SELECT emoji FROM reactions r WHERE r.chat = messages.chat AND r.msg = messages.id AND r.sender = ''), extra, starred, quote_id, "
                                    "tr, tr_lang, tr_from, sticker, "
                                    "EXISTS(SELECT 1 FROM sticker_faves f WHERE f.hash = messages.sticker)";
#undef QUOTED
static const int kColumnCount = 34;

static QVariantList columns(QSqlQuery &q)
{
    QVariantList v;
    for (int i = 0; i < kColumnCount; ++i)
        v << q.value(i);
    return v;
}

QSqlDatabase database()
{
    QSqlDatabase db;
    if (QSqlDatabase::contains(kDb)) {
        db = QSqlDatabase::database(kDb, false);
    } else {
        db = QSqlDatabase::addDatabase("QSQLITE", kDb);
        db.setDatabaseName(QDir::homePath() + "/chats.db");
        // A locked database must not hold up the next chat for seconds.
        // The model retries failed reads without clearing the current rows.
        db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=250");
    }
    if (!db.isOpen())
        db.open();
    return db;
}

bool chatMetadata(QSqlDatabase &db, const QString &chat, MessageRead &result)
{
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.prepare("SELECT translate, unread FROM chats WHERE jid = ?"))
        return false;
    query.addBindValue(chat);
    if (!query.exec())
        return false;
    if (query.next()) {
        result.translate = query.value(0).toString();
        result.unread = query.value(1).toInt();
    }
    return !query.lastError().isValid();
}

bool selectMessages(QSqlDatabase &db, const MessageRequest &request, QList<QVariantList> &selected,
                    bool &more, bool &openRun)
{
    QString where;
    QVariantList args;
    int limit = MessagePage::kQueryLimit;
    args << request.chat;
    switch (request.kind) {
    case MessageRequest::Page:
    case MessageRequest::Range:
        if (request.before) {
            where += MessagePage::kBefore;
            args << request.beforeTs << request.beforeTs << request.beforeRow;
        }
        if (request.kind == MessageRequest::Range && request.floor) {
            where += " AND ts >= ? AND (ts > ? OR rowid >= ?)";
            args << request.floorTs << request.floorTs << request.floorRow;
        }
        break;
    case MessageRequest::Ids: {
        const QStringList ids = request.ids.mid(0, MessagePage::kMaximum);
        if (ids.isEmpty())
            return true;
        QStringList placeholders;
        foreach (const QString &id, ids) {
            placeholders << "?";
            args << id;
        }
        where = " AND id IN (" + placeholders.join(",") + ")";
        limit = MessagePage::kMaximum;
        break;
    }
    case MessageRequest::Target:
        if (request.ids.isEmpty())
            return true;
        where = " AND id = ?";
        args << request.ids.first();
        limit = 1;
        break;
    default:
        return false;
    }

    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.prepare(QString("SELECT %1 FROM messages WHERE chat = ?%2 ORDER BY ts DESC, rowid DESC LIMIT %3")
                       .arg(kColumns, where).arg(limit)))
        return false;
    foreach (const QVariant &arg, args)
        query.addBindValue(arg);
    if (request.token.isNull() || !query.exec())
        return false;

    int lastDay = 0;
    while (!request.token.isNull() && query.next()) {
        if (request.kind == MessageRequest::Page) {
            const qint64 ts = query.value(2).toLongLong();
            const int day = QDateTime::fromMSecsSinceEpoch(ts * 1000).date().toJulianDay();
            if (!MessagePage::takeRow(selected.size(), lastDay, day)) {
                more = true;
                const int kind = query.value(7).toInt();
                openRun = day == lastDay && (kind == 1 || kind == 2)
                          && selected.first().value(2).toLongLong() - ts <= Albums::kGap;
                break;
            }
            lastDay = day;
        } else if (request.kind == MessageRequest::Range && selected.size() == MessagePage::kMaximum) {
            more = true;
            break;
        }
        selected.prepend(columns(query));
    }
    return !query.lastError().isValid();
}

bool readMessages(const MessageRequest &request, MessageRead &result)
{
    QSqlDatabase db = database();
    if (request.token.isNull())
        return false;
    if (request.kind == MessageRequest::Pending) {
        foreach (const QVariant &entry, request.outgoing) {
            MessageRow row;
            if (request.token.isNull() || !prepareOutgoing(request, entry.toMap(), db, row))
                return false;
            result.rows.append(row);
        }
        return true;
    }
    if (!db.isOpen())
        return false;

    if (request.kind == MessageRequest::Pins)
        return Pins::current(db, request.chat, result.pins, request.token);

    MessageRequest preparation = request;
    if (request.kind == MessageRequest::Meta || (request.kind == MessageRequest::Page && !request.before)) {
        if (request.token.isNull() || !chatMetadata(db, request.chat, result))
            return false;
        if (request.kind == MessageRequest::Meta)
            return true;
        preparation.translate = result.translate;
    }

    QList<QVariantList> selected;
    if (!selectMessages(db, request, selected, result.more, result.openRun))
        return false;
    foreach (const QVariantList &values, selected) {
        MessageRow row;
        if (request.token.isNull() || !prepareMessage(preparation, values, db, row))
            return false;
        result.rows.append(row);
    }
    return true;
}

}

bool messageColumns(QSqlDatabase &db, const QString &chat, const QString &id, QVariantList &values)
{
    values.clear();
    if (!db.isOpen())
        return false;
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.prepare(QString("SELECT %1 FROM messages WHERE chat = ? AND id = ?").arg(kColumns)))
        return false;
    query.addBindValue(chat);
    query.addBindValue(id);
    if (!query.exec())
        return false;
    if (query.next())
        values = columns(query);
    return !query.lastError().isValid();
}

MessageReaderThread::MessageReaderThread(MessageReader *reader)
    : QThread(QCoreApplication::instance())
    , m_reader(reader)
{
    connect(this, SIGNAL(finished()), m_reader, SLOT(deleteLater()));
}

MessageReaderThread::~MessageReaderThread()
{
    stop();
}

void MessageReaderThread::stop()
{
    if (isRunning()) {
        quit();
        wait();
    }
}

void MessageReaderThread::run()
{
    exec();
    m_reader->reset();
}

MessageReader *MessageReader::instance()
{
    static MessageReader *reader = 0;
    if (!reader) {
        qRegisterMetaType<MessageRequest>("MessageRequest");
        qRegisterMetaType<MessageRead>("MessageRead");
        reader = new MessageReader;
        MessageReaderThread *thread = new MessageReaderThread(reader);
        reader->moveToThread(thread);
        connect(QCoreApplication::instance(), SIGNAL(aboutToQuit()), thread, SLOT(stop()));
        thread->start();
    }
    return reader;
}

void MessageReader::read(const MessageRequest &request)
{
    if (request.token.isNull())
        return;
    MessageRead result;
    result.request = request;
    result.ok = readMessages(request, result);
    if (request.token.isNull())
        return;
    if (!result.ok) {
        result = MessageRead();
        result.request = request;
        reset();
    }
    emit done(result);
}

void MessageReader::reset()
{
    if (QSqlDatabase::contains(kDb))
        QSqlDatabase::removeDatabase(kDb);
}
