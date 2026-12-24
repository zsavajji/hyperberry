#ifndef ENGINELINK_H
#define ENGINELINK_H

#include "StartingCall.h"

#include <bb/system/InvokeManager>
#include <QAbstractSocket>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTcpSocket>
#include <QTimer>
#include <QVariantMap>

// Whole-number doubles made integers, in maps and lists too: the engine's integer fields refuse QML's doubles.
QVariant wholeNumbers(const QVariant &v);

// Reconnects and restarts the engine by itself; START goes at most every 1 s.
class EngineLink : public QObject
{
    Q_OBJECT
    // True once the engine answered hello; false while it's down or restarting.
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    // The link body (state, conn, qr, code, me, name), as last received.
    Q_PROPERTY(QVariantMap link READ link NOTIFY linkChanged)
    // offline, connecting or ready.
    Q_PROPERTY(QString conn READ conn NOTIFY connChanged)
    // Kept in settings.ini so a cold start shows the chat list before the engine answers.
    Q_PROPERTY(bool linked READ linked NOTIFY linkedChanged)
    // {cmd, code, message}: code is the engine's or "no_engine"; message is English, for logs. A property
    // so nothing stays connected to a destroyed page. request() of the same cmd clears it.
    Q_PROPERTY(QVariantMap failure READ failure NOTIFY failureChanged)
    // The last `call` event's {id, chat, out, state, reason, since}; after "ended" it stays until the next call.
    // A call.start shows here at once, with id "" until the engine has the call; call.hangup takes that "".
    Q_PROPERTY(QVariantMap call READ call NOTIFY callChanged)
public:
    explicit EngineLink(QObject *parent = 0);
    ~EngineLink();

    // The app's one InvokeManager: it starts the engine, and OpenRequests hears notification taps on it.
    bb::system::InvokeManager *invoker() const { return m_invoker; }

    // The phone's language ("it"), sent with prefs.set on every connect so the engine words previews in it.
    void setLanguage(const QString &language) { m_language = language; }

    bool connected() const;
    QVariantMap link() const;
    QString conn() const;
    bool linked() const;
    QVariantMap failure() const;
    QVariantMap call() const;
    // As last read from engine.json (0 and "" before); the call links say hello with them.
    int port() const { return m_port; }
    QString token() const { return m_token; }
    // Whether the app is on screen full size; thumbnail and invisible both mean false. A Hub card counts only while shown.
    bool fullscreen() const;
    QString openChat() const;
    // The chat page on screen, "" for none. Sends ui.state.
    void setOpenChat(const QString &jid);

    // This process is the Hub card, not the app (before start()): it is on screen only once invoked, and ui.state says ui "card".
    void setHubCard();
    // The Hub card was invoked (true) or pooled (false).
    void setHubCardShown(bool on);

    // Call once, from main().
    void start();

    // A failure shows in failure. Returns the request id, "" when the engine isn't connected.
    // Message sends go through Outbox.
    Q_INVOKABLE QString request(const QString &cmd, const QVariantMap &args);
    // For background fetches: failures are logged, never put in failure. "" when not connected.
    QString requestQuiet(const QString &cmd, const QVariantMap &args);
    void pushOut();
    // Puts a failure in failure, for a caller that sent quietly.
    void fail(const QString &cmd, const QString &code, const QString &message);

    // Ends the call, or declines it while it rings: the Classic's End key.
    Q_INVOKABLE void endKey();

signals:
    void connectedChanged();
    void linkChanged();
    void connChanged();
    // A chats event: these rows of chats.db changed.
    void chatsChanged(const QStringList &jids);
    // A msgs event: these rows of the chat's messages changed or disappeared.
    void msgsChanged(const QString &chat, const QStringList &ids);
    // A stories event: a row of the stories table was added, changed or dropped.
    void storiesChanged();
    // A storyviews event: someone viewed a story of ours (a row of story_views was added).
    void storyViewsChanged();
    // A storyop event: story.post or story.delete (cmd "post" or "delete") of this story ended, ok or not.
    void storyOp(const QString &cmd, const QString &id, bool ok);
    // A typing event: who ("" in 1:1) started or stopped typing in the chat; voice while recording.
    void typing(const QString &chat, const QString &who, bool on, bool voice);
    // A presence event; lastSeen in unix seconds, 0 when hidden.
    void presence(const QString &chat, bool online, qint64 lastSeen);
    // A media.progress event; size 0 when unknown.
    void mediaProgress(const QString &chat, const QString &id, qint64 done, qint64 size);
    // A photo event: a group member's small picture arrived, "" when they have none.
    void photo(const QString &jid, const QString &path);
    // A successful reply, hello's excepted. For C++ objects only: a connection ends with its object, so
    // nothing stays connected to a destroyed page.
    void replied(const QString &id, const QString &cmd, const QVariant &result);
    // Every failed request, quiet ones too; code is the engine's or "no_engine". For C++ objects only.
    void failed(const QString &id, const QString &cmd, const QString &code);
    void linkedChanged();
    void failureChanged();
    void callChanged();
    // Emitted after ui.state went out, so it reaches the engine before a chat.close/chat.open.
    void fullscreenChanged();

private slots:
    void tryConnect();
    void socketConnected();
    void readLines();
    void lost();
    void invokeFinished();
    void onFullscreen();
    void onNotFullscreen();

private:
    void finishLoss();
    void endCall(const QString &reason);
    void startEngine();
    QString post(const QString &cmd, const QVariantMap &args);
    void send(const QVariantMap &map);
    void setLink(const QVariantMap &link);
    void setConn(const QString &conn);
    void setFullscreen(bool on);
    void applyFullscreen();
    void sendUiState();

    QTcpSocket m_socket;
    QTimer m_retry;
    QTimer m_drain;
    bool m_reading;
    bool m_lossPending;
    int m_retryDelay; // ms, doubled per refused START
    bb::system::InvokeManager *m_invoker;
    QElapsedTimer m_invokedAt;
    QString m_token;
    int m_port;
    QString m_language;
    int m_counter;
    QString m_helloId;
    QHash<QString, QString> m_pending;
    QSet<QString> m_quiet; // the ids in m_pending that requestQuiet sent
    bool m_connected;
    QVariantMap m_link;
    QString m_conn;
    bool m_linked;
    QVariantMap m_failure;
    QVariantMap m_call;
    StartingCall m_starting;
    // m_window: what Application's fullscreen, thumbnail and invisible last said; m_fullscreen is the effective value.
    bool m_fullscreen;
    bool m_window;
    bool m_hubCard;
    bool m_shown;
    QString m_openChat;
};

#endif
