#ifndef OUTBOX_H
#define OUTBOX_H

#include "OutboxIndex.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

class EngineLink;

// Every send that makes a message of ours goes through here, engine up or not. Entries {id, cmd, chat, args, ts (unix s)}
// are kept in outbox.json, oldest first. The id is chosen here and the engine takes it as the row's id, so a repeated send
// makes no second message. Any answer but no_engine removes the entry.
class Outbox : public QObject
{
    Q_OBJECT
public:
    // persist false: memory only. The Hub card is a second UI process; outbox.json and the outbox/ folder are the app's.
    // ponytail: a file the card copies to outbox/<id>/ while the engine is down can be swept by an app that starts meanwhile; give the card its own folder if that ever bites.
    Outbox(EngineLink *engine, QObject *parent = 0, bool persist = true);

    // The messages.kind and text the engine's row will have. A forward's are its source's (kind 0 and "" when not in chats.db).
    static void row(const QVariantMap &entry, int *kind, QString *text);

    // Returns the new message id, also in args ("newId" for msg.forward and story.reply, else "id"). A media.send made while
    // the engine is down first copies the file to outbox/<id>/ under its own name (the engine names a document by it), as the
    // picked file may go and the cache's PNG-as-JPEG gets overwritten; args.original keeps the picked file.
    Q_INVOKABLE QString send(const QString &cmd, const QVariantMap &args);
    // takenBack: the send is cancelled, so a voice note's WAV goes too (otherwise the engine deletes it).
    void remove(const QString &id, bool takenBack);
    bool has(const QString &id) const;
    // The entries going to chat, oldest first.
    QVariantList entries(const QString &chat) const;
    QVariantMap latest(const QString &chat) const;
    bool isEmpty() const { return m_entries.isEmpty(); }

signals:
    void changed(const QString &chat);
    // For callers that wait for the engine's acceptance (story.reply).
    void replied(const QString &id, const QString &cmd, const QVariant &result);

private slots:
    void onCopied();
    void flush();
    void onReplied(const QString &req, const QString &cmd, const QVariant &result);
    void onFailed(const QString &req, const QString &cmd, const QString &code);
    void onLinked();

private:
    void save() const;
    void notifyChanged(const QString &chat);
    // Sends the entry if the engine is up and its file is ready; otherwise the next hello (flush) does.
    void post(const QVariantMap &entry);
    void startCopy(const QString &id, const QString &from);

    EngineLink *m_engine;
    bool m_persist;
    QVariantList m_entries;
    OutboxIndex m_index;
    QHash<QString, QString> m_sent; // request id -> entry id
    QHash<QString, QString> m_copying; // entry id -> the copy's path
};

#endif
