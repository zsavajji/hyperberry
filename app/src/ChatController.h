#ifndef CHATCONTROLLER_H
#define CHATCONTROLLER_H

#include "Pins.h"

#include <bb/cascades/DataModel>
#include <bb/system/LocaleHandler>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class EngineLink;
class Outbox;
class MessageModel;

// One open chat page, made by QML in the page's attachedObjects so it dies with the page.
class ChatController : public QObject
{
    Q_OBJECT
    // The EngineLink (a QObject so QML can pass the context property). Not named engine: in
    // `engine: engine` QML would read the controller's own property, not the context's.
    Q_PROPERTY(QObject *link READ link WRITE setLink)
    // The outbox the page's sends go through (not named outbox: the context property of that name would read it).
    Q_PROPERTY(QObject *outgoing READ outgoing WRITE setOutgoing)
    Q_PROPERTY(bb::cascades::DataModel *messages READ messages NOTIFY messagesChanged)
    // The title bar's status line: "typing…", "online", "last seen …", a group's "N participants" or "".
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString replyName READ replyName NOTIFY replyChanged)
    Q_PROPERTY(QString replyText READ replyText NOTIFY replyChanged)
    // The composer edits one of our messages (replyText is its text): the next send replaces it.
    Q_PROPERTY(bool editing READ editing NOTIFY replyChanged)
    // The last group.info result {subject, description, participants}, each participant with initials, color and photo (when
    // it has one); empty until it comes (groups only).
    Q_PROPERTY(QVariantMap groupInfo READ groupInfo NOTIFY groupInfoChanged)
public:
    explicit ChatController(QObject *parent = 0);
    ~ChatController();

    QObject *link() const;
    void setLink(QObject *link);
    QObject *outgoing() const;
    void setOutgoing(QObject *outbox);
    bb::cascades::DataModel *messages() const;
    QString status() const;
    QString replyName() const;
    QString replyText() const;
    bool editing() const { return !m_editId.isEmpty(); }
    QVariantMap groupInfo() const;

    // chat is a ChatListModel row (jid, kind). Once; later calls do nothing.
    Q_INVOKABLE void open(const QVariantMap &chat);
    Q_INVOKABLE void nearTop(const QVariantList &firstVisible);
    // False for an edit while the engine isn't connected: nothing was sent, so QML keeps the text. A plain send goes through
    // the outbox, engine up or down. mentions are the {jid, name} of the people the text's "@name"s name.
    Q_INVOKABLE bool send(const QString &text, const QVariantList &mentions = QVariantList());
    Q_INVOKABLE void composing(const QString &text);
    Q_INVOKABLE void setAtBottom(bool atBottom);

    // startVoice returns the absolute path of the WAV to record into, "" when there is no engine link; with the engine down the
    // note is recorded all the same. The page's recorder stops before sendVoice, so the tail is on disk.
    Q_INVOKABLE QString startVoice();
    Q_INVOKABLE void sendVoice();
    Q_INVOKABLE void cancelVoice();
    // The first `bars` of a voice note's 64 bars (its waveData), for the part played.
    Q_INVOKABLE QVariant playedWave(const QVariant &values, int bars) const;

    Q_INVOKABLE void reply(const QVariantMap &msg);
    Q_INVOKABLE void edit(const QVariantMap &msg);
    Q_INVOKABLE void cancelReply();
    Q_INVOKABLE QString quoteId() const { return m_quoteId; }
    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE QVariantList pins() const { return Pins::current(m_jid); }
    // Delete for me waits for the Undo toast: the card hides at once, the request goes with commitDelete.
    Q_INVOKABLE void deleteForMe(const QString &id);
    Q_INVOKABLE void undoDelete();
    Q_INVOKABLE void commitDelete();
    // False when the engine isn't connected: nothing was sent.
    Q_INVOKABLE bool deleteForEveryone(const QString &id);
    // One the outbox holds just leaves it, with its file; one the engine has is asked to drop it (msg.cancel), which refuses once
    // its attempt has started (in_flight, in failure).
    Q_INVOKABLE void cancelSending(const QString &id);
    // A refusal (cannot_retry: its file is gone) shows in failure.
    Q_INVOKABLE void retrySending(const QString &id);
    // action is add, remove, promote or demote; groupInfo is asked again once WhatsApp agrees.
    Q_INVOKABLE void changeParticipant(const QString &jid, const QString &action);
    // Answers with translated or translateFailed.
    Q_INVOKABLE void translate(const QString &id, const QString &to);
    // A language's name in its own language, capitalised ("Italiano"); the code when Qt knows none.
    Q_INVOKABLE QString languageName(const QString &code) const;

signals:
    void messagesChanged();
    void statusChanged();
    void replyChanged();
    void groupInfoChanged();
    void voiceReady(const QString &id, const QString &path);
    // A recording was dropped from here (minimised): the page resets its recorder.
    void voiceCancelled();
    // The answer to translate(): the message, its text in `to` ("" when it already is in it), the language the service saw.
    void translated(const QString &msgId, const QString &text, const QString &from, const QString &to);
    // The engine's error code (no_key, unsupported, rate_limited, offline, no_engine, ...).
    void translateFailed(const QString &code);

private slots:
    void onTyping(const QString &chat, const QString &who, bool on, bool voice);
    void onPresence(const QString &chat, bool online, qint64 lastSeen);
    void onConnected();
    void typingIdle();
    void composePaused();
    void onIncoming();
    void onFullscreenChanged();
    void onReplied(const QString &id, const QString &cmd, const QVariant &result);
    void onPhoto(const QString &jid, const QString &path);
    void onTranslateReplied(const QString &id, const QString &cmd, const QVariant &result);
    void onTranslateFailure();

private:
    void takeGroupInfo(QVariantMap info);
    void sendOpen();
    void askGroupInfo();
    void markRead();
    void setTyping(const QString &text);
    void setComposing(bool on);

    QPointer<EngineLink> m_engine;
    QPointer<Outbox> m_outbox;
    MessageModel *m_messages;
    QString m_jid;
    QString m_name;
    QString m_quoteId;
    QString m_editId;
    QString m_voicePath;
    QString m_replyName;
    QString m_replyText;
    QVariantMap m_groupInfo;
    QString m_infoId;
    QString m_changeId;
    QString m_translateId;
    QString m_translateTo;
    QString m_participants;
    QStringList m_pending;
    bool m_group;
    bool m_unseen;
    bool m_atBottom;
    QString m_typing;
    QString m_presence;
    QTimer m_idle;
    bool m_composing;
    QTimer m_composeRepeat;
    QTimer m_composePause;
    bb::system::LocaleHandler m_region;
};

#endif
