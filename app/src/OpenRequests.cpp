#include "OpenRequests.h"

#include "Vcard.h"

#include <QByteArray>
#include <QDebug>
#include <QFile>
#include <QRegExp>

using namespace bb::system;

// The invocation that started the app comes through the same signal once the event loop runs: main()
// connects before exec().
OpenRequests::OpenRequests(InvokeManager *manager, QObject *parent)
    : QObject(parent)
{
    connect(manager, SIGNAL(invoked(const bb::system::InvokeRequest &)), this,
            SLOT(invoked(const bb::system::InvokeRequest &)));
}

void OpenRequests::invoked(const InvokeRequest &request)
{
    if (request.action() == "bb.action.SHARE") {
        // ponytail: one file; a multi-file share (filelist) isn't offered by the descriptor.
        const QString path = request.uri().scheme() == "file" ? request.uri().toLocalFile() : QString();
        if (request.target() == "com.zsavajji.hyperberry.contact") {
            QFile card(path);
            const bool read = card.open(QIODevice::ReadOnly);
            const QStringList phones = Vcard::phones(QString::fromUtf8(read ? card.read(1 << 20) : request.data()));
            qDebug() << "contact card:" << (read ? "read," : "not readable,") << phones.size() << "numbers";
            emit contact(phones, read ? QString() : Vcard::call(QString::fromUtf8(request.data())));
            return;
        }
        const QString text = path.isEmpty() ? QString::fromUtf8(request.data()) : QString();
        if (!path.isEmpty() || !text.trimmed().isEmpty())
            emit shared(path, text);
        return;
    }
    // CHAT is the Hub card's "Open in HyperBerry".
    if (request.action() != "bb.action.OPEN" && request.action() != "bb.action.VIEW"
        && request.action() != "com.zsavajji.hyperberry.CHAT")
        return;
    const QString scheme = request.uri().scheme();
    if (scheme == "http" || scheme == "https" || scheme == "whatsapp") {
        emit link(request.uri().toString());
        return;
    }
    // Both open the chat; the call's sheet shows the call if it still rings.
    QRegExp item("(?:chat|call)_([0-9a-f]+)");
    if (item.indexIn(request.uri().toString() + " " + QString::fromUtf8(request.data())) >= 0)
        emit openChat(QString::fromUtf8(QByteArray::fromHex(item.cap(1).toLatin1())));
}
