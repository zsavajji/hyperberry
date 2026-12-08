#ifndef INVITES_H
#define INVITES_H

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantMap>

class EngineLink;

// Joining a group from an invite: a link tapped in a message, or an invite card's button. One per app, made in main(), as the
// dialog that asks is main.qml's.
class Invites : public QObject
{
    Q_OBJECT
public:
    Invites(EngineLink *engine, QObject *parent = 0);

    // A tap on a link: true when it's a WhatsApp group or channel link, now being asked about (offered or joined follows; a
    // failure shows in engine's failure), false for anything else, which the caller opens as usual. A link to a number (wa.me,
    // api.whatsapp.com/send, whatsapp://send) is one too: the engine finds its chat (contact.lookup) and chatLinked follows.
    Q_INVOKABLE bool openLink(const QString &url);
    // A link the system sent us (bar-descriptor's WhatsApp addresses): openLink, or the browser for what openLink doesn't take
    // (wa.me/message/..., wa.me/qr/...).
    Q_INVOKABLE void openExternal(const QString &url);
    Q_INVOKABLE void openCard(const QString &chat, const QString &id, const QString &name);
    Q_INVOKABLE void accept();

signals:
    // kind: "group" or "channel"; count 0 when unknown.
    void offered(const QString &kind, const QString &name, int count);
    void joined(const QString &jid);
    // A number's chat: phone is its digits, text the link's text= for the composer.
    void chatLinked(const QString &jid, const QString &phone, const QString &text);

private slots:
    void onReplied(const QString &id, const QString &cmd, const QVariant &result);

private:
    QPointer<EngineLink> m_engine;
    QString m_asking;
    QString m_accepting;
    QString m_looking;
    QString m_phone, m_text;
    QString m_cmd;
    QVariantMap m_args;
};

#endif
