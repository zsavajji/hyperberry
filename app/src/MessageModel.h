#ifndef MESSAGEMODEL_H
#define MESSAGEMODEL_H

#include "MessageIndex.h"
#include "MessageRead.h"

#include <bb/cascades/DataModel>
#include <bb/system/LocaleHandler>
#include <bb/utility/i18n/RelativeDateFormatter>
#include <QDate>
#include <QHash>
#include <QList>
#include <QLocale>
#include <QPointer>
#include <QSet>
#include <QElapsedTimer>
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
// last member's time and state, since the card shows when it ended. A page reads up to 50 messages and
// can stop within a day. An unfinished album waits for the adjoining page. After them come the chat's outbox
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

    // >= 0 if loaded, -1 if absent, -2 if jumpReady will answer after paging.
    Q_INVOKABLE int reveal(const QString &id);
    Q_INVOKABLE void stopReading();
    Q_INVOKABLE void requestPins();
    Q_INVOKABLE void unspoil(const QString &id);
    Q_INVOKABLE QVariantMap albumMember(const QString &id);

    bool empty() const { return m_entries.isEmpty(); }
    bool loading() const { return m_loading; }
    QString translate() const { return m_translate; }
    bool translating() const { return !m_translating.isEmpty(); }

    // Messages deleted for me that may be taken back: they leave the list at once, before the engine's msgs event.
    void hide(const QStringList &ids);
    void unhide(const QStringList &ids);

signals:
    void readWanted(const MessageRequest &request);
    void jumpReady(const QString &id, int index);
    void unreadFound();
    void pinsReady(const QVariantList &pins);
    void albumPreview(const QVariantMap &member);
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
    void accountChanged();
    void dispatch();
    void onRead(const MessageRead &result);
    void applyRows();
    void loadOlder();
    void onMsgs(const QString &chat, const QStringList &ids);
    void onConnected();
    void onChats(const QStringList &jids);
    void onOutbox(const QString &chat);
    void onReplied(const QString &id, const QString &cmd, const QVariant &result);
    void onFailed(const QString &id, const QString &cmd, const QString &code);
    void retryTranslate();
    void askTranslate();

private:
    friend class MessagePreviewTask;
    enum { kNearTop = 8 };
    typedef MessageIndex::Msg Msg;
    typedef MessageIndex::Entry Entry;
    MessageIndex m_index;

    static bool lessThan(const Msg &a, const Msg &b);
    void invalidatePreviews();
    void requestPreview(int index);
    void applyPreview(const QSharedPointer<MediaPreview::Source> &source, const MediaPreview::Result &result);
    Msg read(MessageRow &row);
    QList<Msg> pending(const QList<Msg> &db);
    const Msg *oldest() const;
    void tick();
    void schedule();
    void finishRead();
    void retryRead(const MessageRequest &request);
    void metadata(const MessageRead &result);
    void clearTranslations();
    void checkJump();
    void queueIds(const QStringList &ids);
    void merge(const QStringList &asked, const QList<Msg> &fresh, bool older,
               const QStringList &pendingUpdates = QStringList());
    void rebuild(int prepended = 0);
    QStringList keys() const;
    int entryOf(const QString &id) const;
    QVariantMap albumData(const Entry &e) const;
    void refresh(const QStringList &old, const QSet<QString> &updated, bool older = false, int prepended = 0);
    QString longDay(const QDate &date, const QLocale &locale);
    QString dayTitle(const Msg &m);
    void reload();
    void wantTranslation(const Msg &m);

    QPointer<EngineLink> m_engine;
    QPointer<Outbox> m_outbox;
    QString m_chat;
    bool m_group;
    bool m_atStart;
    bool m_loading;
    bool m_openRun;
    int m_firstVisible;
    QTimer m_older;
    QTimer m_dispatch, m_delay, m_backoff;
    bool m_stopped = false, m_first = true, m_page = true, m_meta = false, m_refresh = false;
    bool m_scanning = false;
    bool m_pins = false;
    bool m_pendingRetry = false;
    int m_retryMs = 250;
    MessageRequest m_history, m_range;
    QSet<QString> m_verify;
    QSharedPointer<int> m_token;
    MessageRead m_answer;
    QList<Msg> m_prepared;
    QStringList m_dirtyIds;
    QSet<QString> m_dirty;
    bool m_overflow = false;
    QString m_jump;
    bool m_targetKnown = false;
    qint64 m_targetTs = 0, m_targetRow = 0;
    QHash<QString, QVariantMap> m_outgoing;
    QStringList m_order, m_prepare;
    QHash<QString, Msg> m_pendingRows;
    QSet<QString> m_handoff;
#ifdef HB_PAGE_TIMINGS
    QElapsedTimer m_readTime;
#endif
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
