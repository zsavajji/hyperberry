#include "ChatController.h"

#include "EngineLink.h"
#include "colors.h"
#include "MessageModel.h"
#include "Outbox.h"
#include "Waveform.h"

#include <bb/cascades/Application>
#include <bb/cascades/Window>
#include <bb/system/Clipboard>
#include <bb/utility/i18n/Formatting>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLocale>

using namespace bb::utility::i18n;

void ChatController::composing(const QString &text)
{
    if (text.isEmpty()) {
        setComposing(false);
        return;
    }
    if (!m_composing || !m_composeRepeat.isActive())
        setComposing(true);
    m_composePause.start();
}

void ChatController::setComposing(bool on)
{
    QVariantMap args;
    args["chat"] = m_jid;
    args["on"] = on;
    if (on) {
        if (m_engine && m_engine->connected())
            m_engine->request("chat.typing", args);
        m_composing = true;
        m_composeRepeat.start();
        return;
    }
    if (!m_composing)
        return;
    m_composing = false;
    m_composeRepeat.stop();
    m_composePause.stop();
    if (m_engine && m_engine->connected())
        m_engine->request("chat.typing", args);
}

void ChatController::setTyping(const QString &text)
{
    if (text == m_typing)
        return;
    m_typing = text;
    emit statusChanged();
}


// ponytail: in a group only the last one typing shows; keep a set of names if it matters.
void ChatController::onTyping(const QString &chat, const QString &who, bool on, bool voice)
{
    if (chat != m_jid)
        return;
    if (!on) {
        m_idle.stop();
        setTyping(QString());
        return;
    }
    m_idle.start();
    if (m_group)
        setTyping(voice ? tr("%1 is recording audio…").arg(who) : tr("%1 is typing…").arg(who));
    else
        setTyping(voice ? tr("recording audio…") : tr("typing…"));
}

// A group's status line is "N participants", set when group.info arrives.
void ChatController::onPresence(const QString &chat, bool online, qint64 lastSeen)
{
    if (chat != m_jid || m_group)
        return;
    QString text;
    if (online) {
        text = tr("online");
    } else if (lastSeen > 0) {
        const QLocale locale = m_region.locale();
        const QDateTime when = QDateTime::fromTime_t(lastSeen);
        const QString time = locale.toString(when.time(), timeFormat(locale, DateFormat::Short));
        const int age = when.date().daysTo(QDate::currentDate());
        if (age == 0)
            text = tr("last seen today at %1").arg(time);
        else if (age == 1)
            text = tr("last seen yesterday at %1").arg(time);
        else
            text = tr("last seen %1 at %2").arg(locale.toString(when.date(), QLocale::ShortFormat), time);
    }
    if (text != m_presence) {
        m_presence = text;
        emit statusChanged();
    }
}
