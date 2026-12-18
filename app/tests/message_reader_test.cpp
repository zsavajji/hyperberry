// From the repository root, with Qt6Core and Qt6Sql discoverable by pkg-config:
//   tmp=$(mktemp -d)
//   "$(pkg-config --variable=libexecdir Qt6Core)/moc" app/src/MessageReader.h -o "$tmp/moc_MessageReader.cpp"
//   c++ -std=c++17 -Iapp/src $(pkg-config --cflags Qt6Core Qt6Sql) app/tests/message_reader_test.cpp \
//       app/src/MessageReader.cpp "$tmp/moc_MessageReader.cpp" $(pkg-config --libs Qt6Core Qt6Sql) -o "$tmp/test"
//   "$tmp/test"

#include "MessageReader.h"
#include "Pins.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSemaphore>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cstdlib>

#define CHECK(condition) do { \
    if (!(condition)) \
        qFatal("Line %d: %s", __LINE__, #condition); \
} while (false)

namespace {

QSemaphore preparing, resumePreparation;
const qint64 kNew = 1740000000;
const qint64 kOld = kNew - 2 * 86400;

void execSql(QSqlDatabase &db, const QString &sql)
{
    QSqlQuery query(db);
    CHECK(query.exec(sql));
}

void insertMessage(QSqlDatabase &db, const QString &chat, int id, qint64 ts)
{
    QSqlQuery query(db);
    CHECK(query.prepare("INSERT INTO messages(chat,id,ts,kind) VALUES(?,?,?,1)"));
    query.addBindValue(chat);
    query.addBindValue(QString::number(id));
    query.addBindValue(ts);
    CHECK(query.exec());
}

bool post(MessageReader *reader, const MessageRequest &request)
{
    return QMetaObject::invokeMethod(reader, "read", Qt::QueuedConnection, Q_ARG(MessageRequest, request));
}

template <typename Predicate>
void waitFor(Predicate ready)
{
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready()) {
        CHECK(elapsed.elapsed() < 5000);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
}

}

bool Pins::current(QSqlDatabase &db, const QString &chat, QVariantList &out, const QWeakPointer<int> &token)
{
    CHECK(db.connectionName() == "message-reader" && db.isOpen() && !token.isNull());
    CHECK(QThread::currentThread() != QCoreApplication::instance()->thread());
    out << chat;
    return true;
}

bool prepareMessage(const MessageRequest &request, const QVariantList &columns, QSqlDatabase &db, MessageRow &row)
{
    CHECK(QThread::currentThread() != QCoreApplication::instance()->thread());
    CHECK(db.connectionName() == "message-reader");
    CHECK(columns.size() == 34);
    row.rowid = columns.at(0).toLongLong();
    row.id = columns.at(1).toString();
    row.ts = columns.at(2).toLongLong();
    row.data["translate"] = request.translate;
    if (request.clock == "block") {
        preparing.release();
        CHECK(resumePreparation.tryAcquire(1, 5000));
    }
    if (request.clock == "verify") {
        QSqlQuery query(db);
        CHECK(!query.exec("DELETE FROM messages"));
        QVariantList found;
        CHECK(messageColumns(db, request.chat, row.id, found));
        CHECK(found == columns);
        CHECK(messageColumns(db, request.chat, "missing", found));
        CHECK(found.isEmpty());
    }
    return true;
}

bool prepareOutgoing(const MessageRequest &, const QVariantMap &entry, QSqlDatabase &db, MessageRow &row)
{
    CHECK(QThread::currentThread() != QCoreApplication::instance()->thread());
    CHECK(!db.isOpen());
    row.id = entry.value("id").toString();
    return true;
}

int main(int argc, char **argv)
{
    QTemporaryDir home;
    CHECK(home.isValid());
    CHECK(qputenv("HOME", home.path().toUtf8()));
    QCoreApplication app(argc, argv);
    MessageReader *reader = MessageReader::instance();
    QList<MessageRead> received;
    QObject::connect(reader, &MessageReader::done, &app, [&](const MessageRead &result) {
        received.append(result);
    });
    const auto read = [&](const MessageRequest &request) {
        CHECK(received.isEmpty());
        CHECK(post(reader, request));
        waitFor([&] { return !received.isEmpty(); });
        CHECK(received.size() == 1);
        MessageRead result = received.takeFirst();
        CHECK(result.request.kind == request.kind && result.request.chat == request.chat);
        CHECK(result.request.token.toStrongRef() == request.token.toStrongRef());
        return result;
    };

    auto token = QSharedPointer<int>::create(0);
    MessageRequest pending;
    pending.token = token;
    pending.kind = MessageRequest::Pending;
    pending.outgoing << QVariantMap{{"id", "p2"}} << QVariantMap{{"id", "p1"}};
    MessageRead result = read(pending);
    CHECK(result.ok && result.rows.size() == 2);
    CHECK(result.rows.first().id == "p2" && result.rows.last().id == "p1");

    QSqlDatabase fixture = QSqlDatabase::addDatabase("QSQLITE", "fixture");
    fixture.setDatabaseName(home.filePath("chats.db"));
    CHECK(fixture.open());
    execSql(fixture, "CREATE TABLE chats(jid PRIMARY KEY, translate, unread)");
    execSql(fixture, "INSERT INTO chats VALUES('chat','it',7)");
    execSql(fixture, "CREATE TABLE messages(chat,id,ts,out,state,sender,sender_name,kind,"
                     "text,quote_preview,edited,deleted,duration,waveform,media_state,played,"
                     "thumb,width,height,size,path,extra,starred,quote_id,tr,tr_lang,tr_from,sticker,"
                     "PRIMARY KEY(chat,id))");
    execSql(fixture, "CREATE TABLE reactions(chat,msg,sender,emoji)");
    execSql(fixture, "CREATE TABLE sticker_faves(hash)");
    for (int id = 1; id <= 59; ++id)
        insertMessage(fixture, "chat", id, id <= 4 ? kOld : kNew);
    for (int id = 1; id <= 25; ++id)
        insertMessage(fixture, "without-metadata", id, id <= 3 ? kOld : kNew);

    auto canceled = QSharedPointer<int>::create(0);
    MessageRequest page;
    page.chat = "chat";
    page.token = canceled;
    page.clock = "block";
    CHECK(post(reader, page));
    bool uiTick = false;
    QTimer::singleShot(0, &app, [&] { uiTick = true; });
    CHECK(preparing.tryAcquire(1, 5000));
    waitFor([&] { return uiTick; });
    canceled.clear();
    resumePreparation.release();
    page.token = token;
    page.clock = "verify";
    result = read(page);
    CHECK(result.ok && result.more && result.openRun && result.rows.size() == 50);
    CHECK(result.translate == "it" && result.unread == 7);
    CHECK(result.request.translate.isEmpty() && result.rows.first().data.value("translate") == "it");
    CHECK(result.rows.first().id == "10" && result.rows.last().id == "59");

    MessageRequest older = page;
    older.before = true;
    older.beforeTs = result.rows.first().ts;
    older.beforeRow = result.rows.first().rowid;
    result = read(older);
    CHECK(result.ok && !result.more && result.rows.size() == 9);
    CHECK(result.rows.first().id == "1" && result.rows.last().id == "9");

    MessageRequest day = page;
    day.chat = "without-metadata";
    result = read(day);
    CHECK(result.ok && result.more && !result.openRun && result.rows.size() == 22);
    CHECK(result.translate.isEmpty() && result.unread == 0 && result.rows.first().id == "4");

    MessageRequest range = page;
    range.kind = MessageRequest::Range;
    range.floor = true;
    range.floorTs = kOld;
    range.floorRow = 4;
    result = read(range);
    CHECK(result.ok && result.more && result.rows.size() == 50);
    range.before = true;
    range.beforeTs = result.rows.first().ts;
    range.beforeRow = result.rows.first().rowid;
    result = read(range);
    CHECK(result.ok && !result.more && result.rows.size() == 6);
    CHECK(result.rows.first().id == "4" && result.rows.last().id == "9");

    MessageRequest target = page;
    target.kind = MessageRequest::Target;
    target.ids << "10";
    result = read(target);
    CHECK(result.ok && result.rows.size() == 1 && result.rows.first().id == "10");

    MessageRequest ids = page;
    ids.kind = MessageRequest::Ids;
    ids.ids << "10" << "11";
    execSql(fixture, "DELETE FROM messages WHERE chat='chat' AND id='11'");
    result = read(ids);
    CHECK(result.ok && result.rows.size() == 1 && result.rows.first().id == "10");
    execSql(fixture, "DROP TABLE reactions");
    result = read(ids);
    CHECK(!result.ok && result.rows.isEmpty());
    execSql(fixture, "CREATE TABLE reactions(chat,msg,sender,emoji)");
    CHECK(QMetaObject::invokeMethod(reader, "reset", Qt::QueuedConnection));
    result = read(ids);
    CHECK(result.ok && result.rows.size() == 1);

    // Keep an exclusive writer lock until the UI processes a timer.
    bool released = false;
    execSql(fixture, "BEGIN EXCLUSIVE");
    QTimer::singleShot(50, &app, [&] {
        execSql(fixture, "COMMIT");
        released = true;
    });
    result = read(ids);
    CHECK(released && result.ok && result.rows.size() == 1);
    CHECK(result.rows.first().id == "10");

    execSql(fixture, "BEGIN EXCLUSIVE");
    result = read(ids);
    CHECK(!result.ok && result.rows.isEmpty());
    execSql(fixture, "COMMIT");
    result = read(ids);
    CHECK(result.ok && result.rows.size() == 1 && result.rows.first().id == "10");

    MessageRequest meta = page;
    meta.kind = MessageRequest::Meta;
    result = read(meta);
    CHECK(result.ok && result.rows.isEmpty() && result.translate == "it" && result.unread == 7);
    meta.kind = MessageRequest::Pins;
    result = read(meta);
    CHECK(result.ok && result.pins == QVariantList{"chat"});
    fixture = QSqlDatabase();
    QSqlDatabase::removeDatabase("fixture");
    QTimer::singleShot(0, &app, &QCoreApplication::quit);
    return app.exec();
}
