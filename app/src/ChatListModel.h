#ifndef CHATLISTMODEL_H
#define CHATLISTMODEL_H

#include <bb/cascades/DataModel>
#include <bb/system/LocaleHandler>
#include <bb/utility/i18n/RelativeDateFormatter>
#include <QDate>
#include <QHash>
#include <QList>
#include <QLocale>
#include <QMetaType>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class EngineLink;
class Outbox;
class QThread;

struct ChatListGroup
{
    QString title;
    QList<QVariantMap> rows;
};

// Made on the UI thread (BB10's formatters are asked there), then a plain value: the reader's thread uses a copy, and
// place() asks nothing but Qt.
struct RowClock
{
    RowClock() : now(0) {}
    explicit RowClock(const QLocale &l);   // UI thread only
    // Sets row["time"] from last_ts (null when the chat has no message) and pinned; returns the row's group title.
    QString place(QVariantMap *row, const QVariant &lastTs, bool pinned) const;

    QLocale locale;
    QString clock;
    QDate today;
    qint64 now;
    QHash<int, QString> days; // the day's label by julian day, tomorrow to six days back
};

struct ChatListRequest
{
    QString where;
    QString filter;
    RowClock clock;
};

// Its answer. ok is false when chats.db could not be read (the engine hasn't made it yet).
struct ChatListRead
{
    ChatListRead() : ok(false), chats(0) {}
    bool ok;
    QList<ChatListGroup> groups;
    QHash<QString, int> groupAt;
    QHash<QString, QPair<int, int> > itemAt;
    int chats;
};
Q_DECLARE_METATYPE(ChatListRequest)
Q_DECLARE_METATYPE(ChatListRead)

// Reads the list on its own thread, under its own connection to chats.db (a connection belongs to one thread).
class ChatListReader : public QObject
{
    Q_OBJECT
public:
    explicit ChatListReader(const QString &connectionName); // no parent: it moves to a thread
public slots:
    void read(const ChatListRequest &request);
signals:
    void done(const ChatListRead &read);
private:
    QString m_dbName;
};

// chats.db's chats that aren't archived or channels (or, for the Archived and Channels pages, only those; All, the Send to
// page's, has the archived ones too), pinned first, then newest first. Headers are the top level ([g]) and the chats their
// children ([g, i]): a map of jid, kind, name, initials, color, preview, time, out, state, unread, muted, pinned, archived
// and photo (a file path, or ""), and ts, the last message's time (null for none) that the rows are sorted by. A chat with
// sends waiting in the outbox shows the newest as its last line.
class ChatListModel : public bb::cascades::DataModel
{
    Q_OBJECT
    // True when there's no chat to show, once the first read has answered.
    Q_PROPERTY(bool empty READ empty NOTIFY emptyChanged)
    // The Active Frame's facts: unread messages in unmuted chats, and those chats' names. Only recomputed while the app isn't
    // fullscreen.
    Q_PROPERTY(int unreadTotal READ unreadTotal NOTIFY frameChanged)
    Q_PROPERTY(QString unreadChats READ unreadChats NOTIFY frameChanged)
    // Bumped after each reload, so a QML binding that calls chat() is evaluated again.
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
public:
    enum Mode { Chats, Archived, Channels, All };
    ChatListModel(EngineLink *engine, Outbox *outbox, Mode mode = Chats, QObject *parent = 0);
    ~ChatListModel();

    int childCount(const QVariantList &indexPath);
    bool hasChildren(const QVariantList &indexPath);
    QString itemType(const QVariantList &indexPath);
    QVariant data(const QVariantList &indexPath);
    bool empty() const;
    int unreadTotal() const { return m_unreadTotal; }
    QString unreadChats() const { return m_unreadChats; }
    int revision() const { return m_revision; }
    // The chat's map as the rows have it, archived chats included; empty when there is none.
    Q_INVOKABLE QVariantMap chat(const QString &jid);
    Q_INVOKABLE QStringList findMessages(const QString &jid, const QString &text);
    // The starred messages, newest first, each a map of chat (its jid), id, chatName, sender (the sender's name, "You"
    // for ours, in a group; "" elsewhere), text (Pins::summary's line) and time (as a chat's row has it); deleted ones are left out.
    Q_INVOKABLE QVariantList starred();
    // Who reacted to a message, oldest first: jid ("" for us), name, initials, color, photo and emoji.
    Q_INVOKABLE QVariantList reactors(const QString &jid, const QString &id);
    // How far a message of ours got: lines (line, time) and, in a group, the people under theirs (as reactors, with time).
    Q_INVOKABLE QVariantList receipts(const QString &jid, const QString &id);
    // Shows only the chats whose name has a word starting with text; "" shows all.
    Q_INVOKABLE void setFilter(const QString &text);
    // An All model reads only when asked: the Send to page asks while it is open.
    Q_INVOKABLE void reload();

signals:
    void emptyChanged();
    void frameChanged();
    void revisionChanged();
    void readWanted(const ChatListRequest &request);

private slots:
    void reloadSoon();
    void updateFrame();
    void onRead(const ChatListRead &read);
    void onOutbox();

private:
    bool matches(const QString &name) const;
    ChatListRead withOutbox(const ChatListRead &read);
    void show(const ChatListRead &read);
    typedef ChatListGroup Group;
    EngineLink *m_engine;
    Outbox *m_outbox;
    Mode m_mode;
    QString m_dbName;
    QList<Group> m_groups;
    ChatListRead m_raw;      // the last read, as chats.db has it: the outbox is applied over it each time it shows
    int m_unreadTotal;
    QString m_unreadChats;
    int m_revision;
    QString m_filter;
    QTimer m_soon;
    bb::system::LocaleHandler m_region;
    QThread *m_thread;       // no parent, see ~ChatListModel
    bool m_reading;
    bool m_again;
    bool m_loaded;           // the first answer has come: before it an empty list is not "no chats"
};

#endif
