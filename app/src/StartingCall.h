#ifndef STARTINGCALL_H
#define STARTINGCALL_H

#include <QString>
#include <QVariantMap>

// A call of ours between the tap and the engine's first word of it: the engine looks up the other side's devices first,
// and answers nothing while it is still logging in. The call screen shows it meanwhile, with id "".
class StartingCall
{
public:
    StartingCall() : m_dropped(false) {}

    // call.start went out as this request. What engine.call shows until the engine's own event.
    QVariantMap begin(const QString &request, const QVariantMap &args)
    {
        m_request = request;
        m_dropped = false;
        const QString chat = args["chat"].toString();
        const bool video = args["video"].toBool();
        QVariantMap call;
        call["id"] = QString();
        call["chat"] = chat;
        call["out"] = true;
        call["state"] = QString("calling");
        call["since"] = 0;
        call["video"] = video;
        call["videoOurs"] = video;
        call["group"] = chat.endsWith("@g.us");
        call["people"] = QVariantList();
        return call;
    }
    // Hung up before the engine had the call: it is hung up once it has. Until then no other call can start.
    void drop() { m_dropped = !m_request.isEmpty(); }
    bool dropped() const { return m_dropped; }

    // The engine answered call.start. True when it failed after being dropped, which nobody needs to hear of.
    bool answered(const QString &request, bool ok)
    {
        if (request.isEmpty() || request != m_request)
            return false;
        m_request.clear();
        const bool quiet = !ok && m_dropped;
        if (!ok)
            m_dropped = false; // with a call, its ended event is still to come
        return quiet;
    }

    enum Event { Show, Hide, HangUp };
    // What to do with a call event of the engine's.
    Event event(const QVariantMap &call)
    {
        if (!m_dropped || !call["out"].toBool())
            return Show;
        if (call["state"].toString() != "ended")
            return HangUp;
        m_dropped = false;
        return Hide;
    }
    void reset()
    {
        m_request.clear();
        m_dropped = false;
    }

private:
    QString m_request;
    bool m_dropped;
};

#endif
