#ifndef CONTACTINFO_H
#define CONTACTINFO_H

#include <bb/system/InvokeManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantMap>

class EngineLink;

// The contact info page's reply, made by QML in the page's attachedObjects: the request's owner dies with the page, so no
// connection to the engine outlives it.
class ContactInfo : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject *link READ link WRITE setLink)
    // The request asked: the channel page asks channel.info through the same object.
    Q_PROPERTY(QString command READ command WRITE setCommand)
    // The last contact.info result {phone, about, groups}, each group with initials and color
    // added; empty until it comes.
    Q_PROPERTY(QVariantMap info READ info NOTIFY infoChanged)
public:
    explicit ContactInfo(QObject *parent = 0);

    QObject *link() const;
    void setLink(QObject *link);
    QString command() const { return m_command; }
    void setCommand(const QString &command) { m_command = command; }
    QVariantMap info() const;

    Q_INVOKABLE void ask(const QString &jid);
    // info.blocked follows once it's done.
    Q_INVOKABLE void block(bool on);
    // Writes the chat as a text file into Downloads; exported() says where.
    Q_INVOKABLE void exportChat();
    Q_INVOKABLE void saveNumber(const QString &phone);

signals:
    void infoChanged();
    void exported(const QString &path);

private slots:
    void onReplied(const QString &id, const QString &cmd, const QVariant &result);
    void onConnected();

private:
    QPointer<EngineLink> m_engine;
    QVariantMap m_info;
    QString m_command;
    QString m_jid;
    QString m_id;
    QString m_blockId;
    QString m_exportId;
    bb::system::InvokeManager m_invoker;
};

#endif
