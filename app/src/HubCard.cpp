#include "HubCard.h"

#include <bb/system/InvokeManager>
#include <bb/system/InvokeReplyError>
#include <bb/system/InvokeTargetReply>
#include <QDebug>

#include "EngineLink.h"

using namespace bb::system;

HubCard::HubCard(EngineLink *engine, QObject *parent)
    : QObject(parent)
    , m_engine(engine)
{
    connect(engine->invoker(), SIGNAL(invoked(const bb::system::InvokeRequest &)), this,
            SLOT(invoked(const bb::system::InvokeRequest &)));
    connect(engine->invoker(), SIGNAL(cardPooled(const bb::system::CardDoneMessage &)), this,
            SLOT(cardPooled(const bb::system::CardDoneMessage &)));
}

// The chat itself is announced by OpenRequests.
void HubCard::invoked(const InvokeRequest &)
{
    m_engine->setHubCardShown(true);
}

void HubCard::cardPooled(const CardDoneMessage &)
{
    m_engine->setHubCardShown(false);
    emit pooled();
}

void HubCard::done()
{
    CardDoneMessage message;
    message.setReason("Done");
    m_engine->invoker()->sendCardDone(message);
}

void HubCard::openApp(const QString &jid)
{
    InvokeRequest request;
    request.setTarget("com.zsavajji.hyperberry");
    request.setAction("com.zsavajji.hyperberry.CHAT");
    request.setMimeType("application/vnd.zsavajji.hyperberry.chat");
    request.setData(("chat_" + jid.toUtf8().toHex()));
    InvokeTargetReply *reply = m_engine->invoker()->invoke(request);
    if (!reply) {
        qWarning() << "hubcard: no reply from the system to the app's CHAT";
        return;
    }
    reply->setParent(this);
    connect(reply, SIGNAL(finished()), this, SLOT(appOpened()));
}

void HubCard::appOpened()
{
    InvokeTargetReply *reply = qobject_cast<InvokeTargetReply *>(sender());
    if (!reply)
        return;
    if (reply->error() == InvokeReplyError::None)
        done();
    else
        qWarning() << "hubcard: opening the app failed, error" << reply->error();
    reply->deleteLater();
}
