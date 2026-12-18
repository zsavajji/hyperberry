#include "MessageModel.h"

#include "EngineLink.h"
#include "MessageReader.h"
#include "Outbox.h"

using namespace bb::cascades;

// Start reading immediately, but let the push reach the system before publishing.
static const int kFirstLoadMs = 50;

bool MessageModel::lessThan(const Msg &a, const Msg &b)
{
    return a.ts < b.ts || (a.ts == b.ts && a.rowid < b.rowid);
}

MessageModel::MessageModel(EngineLink *engine, Outbox *outbox, const QString &chat, bool group, QObject *parent)
    : DataModel(parent)
    , m_engine(engine)
    , m_outbox(outbox)
    , m_chat(chat)
    , m_group(group)
    , m_atStart(false)
    , m_loading(true)
    , m_openRun(false)
    , m_firstVisible(0)
    , m_retries(0)
    , m_region(bb::system::LocaleType::Region)
    , m_now(0)
    , m_titlesDay(0)
{
    connect(engine, SIGNAL(msgsChanged(QString, QStringList)), this,
            SLOT(onMsgs(QString, QStringList)));
    connect(engine, SIGNAL(connectedChanged()), this, SLOT(onConnected()));
    connect(engine, SIGNAL(linkedChanged()), this, SLOT(accountChanged()));
    connect(engine, SIGNAL(chatsChanged(QStringList)), this, SLOT(onChats(QStringList)));
    connect(outbox, SIGNAL(changed(QString)), this, SLOT(onOutbox(QString)));
    connect(engine, SIGNAL(replied(QString, QString, QVariant)), this, SLOT(onReplied(QString, QString, QVariant)));
    connect(engine, SIGNAL(failed(QString, QString, QString)), this, SLOT(onFailed(QString, QString, QString)));
    m_retry.setSingleShot(true);
    connect(&m_retry, SIGNAL(timeout()), this, SLOT(retryTranslate()));
    m_trSoon.setSingleShot(true);
    connect(&m_trSoon, SIGNAL(timeout()), this, SLOT(askTranslate()));
    m_older.setSingleShot(true);
    m_older.setInterval(20); // let the list lay out the last inserts before checking the edge again
    connect(&m_older, SIGNAL(timeout()), this, SLOT(loadOlder()));
    m_dispatch.setSingleShot(true);
    connect(&m_dispatch, SIGNAL(timeout()), this, SLOT(dispatch()));
    m_backoff.setSingleShot(true);
    connect(&m_backoff, SIGNAL(timeout()), this, SLOT(dispatch()));
    m_delay.setSingleShot(true);
    connect(&m_delay, SIGNAL(timeout()), this, SLOT(applyRows()));
    MessageReader *reader = MessageReader::instance();
    // Both endpoints outlive individual pages. Drop the open database even
    // when the account changes with no chat on the navigation stack.
    connect(engine, SIGNAL(linkedChanged()), reader, SLOT(reset()), Qt::UniqueConnection);
    connect(engine, SIGNAL(connectedChanged()), reader, SLOT(reset()), Qt::UniqueConnection);
    connect(this, SIGNAL(readWanted(MessageRequest)), reader, SLOT(read(MessageRequest)), Qt::QueuedConnection);
    connect(reader, SIGNAL(done(MessageRead)), this, SLOT(onRead(MessageRead)), Qt::QueuedConnection);
    m_delay.start(kFirstLoadMs);
    onOutbox(m_chat);
    dispatch();
}

int MessageModel::childCount(const QVariantList &indexPath)
{
    return indexPath.isEmpty() ? m_entries.size() : 0;
}

bool MessageModel::hasChildren(const QVariantList &indexPath)
{
    return indexPath.isEmpty() && !m_entries.isEmpty();
}

QString MessageModel::itemType(const QVariantList &indexPath)
{
    const Entry e = m_entries.value(indexPath.value(0).toInt());
    if (e.msg < 0)
        return "header";
    return MessageIndex::itemType(m_all.at(e.msg), !e.members.isEmpty());
}

QVariant MessageModel::data(const QVariantList &indexPath)
{
    const Entry e = m_entries.value(indexPath.value(0).toInt());
    if (e.msg < 0)
        return e.title;
    if (e.members.isEmpty())
        requestPreview(e.msg);
    else {
        // The album grid asks for the other members as its cells are recycled.
        for (int i = 0; i < e.members.size() && i < 4; ++i)
            requestPreview(e.members.at(i));
    }
    if (!m_translate.isEmpty()) {
        wantTranslation(m_all[e.msg]);
        foreach (int member, e.members)
            wantTranslation(m_all[member]);
    }
    return e.members.isEmpty() ? QVariant(m_all[e.msg].data) : QVariant(albumData(e));
}

QVariantMap MessageModel::albumData(const Entry &e) const
{
    QVariantMap d = m_all[e.members.first()].data;
    const QVariantMap last = m_all[e.members.last()].data;
    QVariantList members;
    foreach (int i, e.members)
        members << m_all[i].data;
    d["album"] = members;
    d["albumCount"] = members.size();
    d["media"] = QString();
    d["time"] = last["time"];
    d["stamp"] = last["stamp"];
    d["state"] = last["state"];
    return d;
}

int MessageModel::entryOf(const QString &id) const
{
    return m_index.entryOf(id);
}

void MessageModel::nearTop(const QVariantList &firstVisible)
{
    if (m_atStart || firstVisible.isEmpty() || m_stopped)
        return;
    m_firstVisible = firstVisible.first().toInt();
    if (!m_loading && !m_page && !m_older.isActive() && m_firstVisible >= m_entries.size() - kNearTop)
        m_older.start();
}

void MessageModel::loadOlder()
{
    if (!m_stopped && !m_atStart && m_firstVisible >= m_entries.size() - kNearTop) {
        m_page = true;
        schedule();
    }
}

int MessageModel::reveal(const QString &id)
{
    m_jump.clear();
    m_targetKnown = false;
    const int at = entryOf(id);
    if (at >= 0 || m_stopped || m_atStart || id.isEmpty())
        return at;
    m_jump = id;
    schedule();
    return -2;
}

void MessageModel::unspoil(const QString &id)
{
    m_revealed.insert(id);
    onMsgs(m_chat, QStringList(id));
}

void MessageModel::onMsgs(const QString &chat, const QStringList &ids)
{
    if (chat == m_chat && !m_stopped)
        queueIds(ids);
}

void MessageModel::clearTranslations()
{
    m_askedTr.clear();
    m_toTranslate.clear();
    m_trSoon.stop();
    if (!m_translating.isEmpty()) {
        m_translating.clear();
        emit translatingChanged();
    }
    m_retries = 0;
    m_retry.stop();
}

void MessageModel::onConnected()
{
    if (!m_engine || !m_engine->connected() || m_stopped)
        return;
    m_asked.clear();
    clearTranslations();
    m_backoff.stop();
    m_meta = true;
    reload();
}

void MessageModel::onChats(const QStringList &jids)
{
    if (!m_stopped && jids.contains(m_chat)) {
        m_meta = true;
        schedule();
    }
}

const MessageModel::Msg *MessageModel::oldest() const
{
    return m_all.isEmpty() || m_all.first().pending ? 0 : &m_all.first();
}

void MessageModel::onReplied(const QString &id, const QString &cmd, const QVariant &)
{
    if (cmd != "msg.translate" || m_translating.remove(id) == 0)
        return;
    m_retries = 0;
    if (m_translating.isEmpty())
        emit translatingChanged();
}

// A failed translation's ids are asked again by whatever reads those rows next. A failure never asks again by
// itself: only the one timer (60 s) re-reads the loaded rows.
void MessageModel::onFailed(const QString &id, const QString &cmd, const QString &code)
{
    if (cmd != "msg.translate" || !m_translating.contains(id))
        return;
    foreach (const QString &m, m_translating.take(id))
        m_askedTr.remove(m);
    if (m_translating.isEmpty())
        emit translatingChanged();
    emit translateStalled(code);
    // ponytail: a fixed 60 s, 5 times; the engine's pause doubles up to 15 min, so after the fifth the next page or reconnect asks again.
    if ((code == "rate_limited" || code == "offline" || code == "no_engine") && m_retries < 5 && !m_retry.isActive())
        m_retry.start(60000);
}

void MessageModel::retryTranslate()
{
    if (m_stopped || !m_engine || !m_engine->connected())
        return;
    ++m_retries;
    reload();
}

void MessageModel::reload()
{
    m_refresh = true;
    schedule();
}

QStringList MessageModel::keys() const
{
    QStringList k;
    foreach (const Entry &e, m_entries)
        k << e.key;
    return k;
}

void MessageModel::hide(const QStringList &ids)
{
    const QStringList old = keys();
    foreach (const QString &id, ids)
        m_hidden.insert(id);
    refresh(old, QSet<QString>());
}

void MessageModel::unhide(const QStringList &ids)
{
    const QStringList old = keys();
    foreach (const QString &id, ids)
        m_hidden.remove(id);
    refresh(old, QSet<QString>());
}
