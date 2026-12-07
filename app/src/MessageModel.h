#ifndef MESSAGEMODEL_H
#define MESSAGEMODEL_H

#include <bb/cascades/DataModel>
#include <bb/system/LocaleHandler>
#include <bb/utility/i18n/RelativeDateFormatter>
#include <QDate>
#include <QHash>
#include <QList>
#include <QLocale>
#include <QPointer>
#include <QSet>
#include <QSqlQuery>
#include <QString>
#include <QTimer>
#include <QStringList>
#include <QVariantMap>

class EngineLink;
class Outbox;

// One chat's messages, read-only from chats.db. The model is flat and newest first: the newest day's
// messages newest to oldest, then that day's header, then the next older day. The list is bottom to top,
// so index 0 is at the bottom and an older page is appended at the model's end (the visual top) without
// moving the rows on screen. itemType: "header" (data: the title), "msg", or "service" for kinds 6 and 13.
// A "msg" is a map with the keys MediaData.h lists and album, a list: empty, or for an album (Albums.h's
// rule) the members' maps oldest first. An album is ONE entry, keyed "album:" and its first member's id,
// whose map is that first member's plus album, albumCount, media "" (so MediaBubble isn't built) and the
// last member's time and state, since the card shows when it ended. The newest 50 load at once, older pages
// as the list nears its top; the loaded set always holds whole days. After them come the chat's outbox
// (Outbox.h) as our rows still sending, state 0, last whatever their time, each until chats.db has a row
// with its id.
class MessageModel : public bb::cascades::DataModel
{
    Q_OBJECT
    Q_PROPERTY(bool empty READ empty NOTIFY emptyChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString translate READ translate NOTIFY translateChanged)
    Q_PROPERTY(bool translating READ translating NOTIFY translatingChanged)
public:
    MessageModel(EngineLink *engine, Outbox *outbox, const QString &chat, bool group, QObject *parent = 0);

    int childCount(const QVariantList &indexPath);
    bool hasChildren(const QVariantList &indexPath);
    QString itemType(const QVariantList &indexPath);
    QVariant data(const QVariantList &indexPath);

    // Loads an older page when the first visible entry is within kNearTop entries of the visual top.
    Q_INVOKABLE void nearTop(const QVariantList &firstVisible);

    // The entry index of a message for a jump, after loading older messages back to its day; -1 when it isn't shown.
    Q_INVOKABLE int reveal(const QString &id);
    Q_INVOKABLE void unspoil(const QString &id);

    bool empty() const { return m_entries.isEmpty(); }
    bool loading() const { return m_loading; }
    QString translate() const { return m_translate; }
    bool translating() const { return !m_translating.isEmpty(); }

    int unread() const;

    // Messages deleted for me that may be taken back: they leave the list at once, before the engine's msgs event.
    void hide(const QStringList &ids);
    void unhide(const QStringList &ids);

signals:
    void emptyChanged();
    void loadingChanged();
    void translateChanged();
    void translatingChanged();
    void translateStalled(const QString &code);
    // A merge added a message that isn't ours, not from a first load or an older page.
    void incoming();
    // A new row is about to go in at the bottom, before itemAdded tells the list: the page pins the list there so the row slides in from below the screen.
    void newestComing();

private slots:
    void loadFirst();
    void onMsgs(const QString &chat, const QStringList &ids);
    void onConnected();
    void onChats(const QStringList &jids);
    void onOutbox(const QString &chat);
    void onReplied(const QString &id, const QString &cmd, const QVariant &result);
    void onFailed(const QString &id, const QString &cmd, const QString &code);
    void retryTranslate();
    void askTranslate();

private:
    struct Msg
    {
        qint64 ts;
        qint64 rowid;
        int day;  // a julian day in local time
        QString id;
        int kind;
        QString who;  // the sender Albums compares
        bool service;
        bool pending;  // an outbox row: last in m_all
        QVariantMap data;
    };
    struct Entry
    {
        QString key;       // the message id, "album:" and the first member's id, or "day:" and the julian day
        QString title;
        int msg;  // index into m_all; -1 for a header
        QList<int> members;
        QString sig;  // an album's member ids joined: refresh tells a changed album by it
    };

    static bool lessThan(const Msg &a, const Msg &b);
    // q is the row's columns, in the order of kColumns (MessageRows.cpp).
    Msg read(const QVariantList &q);
    QVariantList rowValues(const QString &chat, const QString &id);
    QList<Msg> pending(const QList<Msg> &db);
    const Msg *oldest() const;
    void tick();
    QList<Msg> select(const QString &where, const QVariantList &args, int limit);
    QList<qint64> pageTimes(const QString &where, const QVariantList &args, int limit);
    void loadPage();
    void merge(const QStringList &asked, const QList<Msg> &fresh, bool older);
    void rebuild();
    QStringList keys() const;
    int entryOf(const QString &id) const;
    QVariantMap albumData(const Entry &e) const;
    void refresh(const QStringList &old, const QSet<QString> &updated);
    QString longDay(const QDate &date, const QLocale &locale);
    QString dayTitle(const Msg &m);
    QString readTranslate() const;
    void reload();
    void wantTranslation(const Msg &m);

    QPointer<EngineLink> m_engine;
    QPointer<Outbox> m_outbox;
    QString m_chat;
    bool m_group;
    bool m_atStart;
    bool m_loading;
    QList<Msg> m_all;
    QSet<QString> m_hidden;
    QSet<QString> m_revealed;
    QSet<QString> m_asked;
    QString m_translate;
    QSet<QString> m_askedTr;
    QHash<QString, QStringList> m_translating;  // the msg.translate requests in flight: request id and the message ids
    QTimer m_retry;  // single shot: the one retry after a failure that may pass
    int m_retries;  // the retries in a row; a reply, a new language or a reconnect resets it
    QStringList m_toTranslate;
    QTimer m_trSoon;  // single shot, 200 ms: a screenful of rows is one request
    QList<Entry> m_entries;
    bb::system::LocaleHandler m_region;
    QLocale m_locale;
    QString m_clock;
    uint m_now;  // unix seconds
    QHash<int, QString> m_longDays;
    QHash<int, QString> m_dayTitles;
    int m_titlesDay; // today's julian day when m_dayTitles was filled: "Today" moves at midnight
};

#endif
