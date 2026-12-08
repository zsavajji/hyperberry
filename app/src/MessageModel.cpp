#include "MessageModel.h"

#include "Albums.h"
#include "EngineLink.h"
#include "Moves.h"
#include "Outbox.h"
#include "dates.h"

#include <bb/utility/i18n/Formatting>
#include <QDateTime>
#include <QDebug>
#include <QTimer>
#include <QHash>
#include <QLocale>
#include <QSet>

using namespace bb::cascades;
using namespace bb::utility::i18n;

static const int kPage = 50;
// What a page holds at least when it stops at a day's end: more than the 13 cards the list makes.
static const int kPageMin = 20;
// Not much more than a screen: at 25 the next page was asked for with no scroll at all, holding the UI thread 1.4 s.
static const int kNearTop = 8;
// Long enough for the page's push to reach the system before the first page takes the UI thread.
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
    , m_translate(readTranslate())
    , m_retries(0)
    , m_region(bb::system::LocaleType::Region)
    , m_now(0)
    , m_titlesDay(0)
{
    connect(engine, SIGNAL(msgsChanged(QString, QStringList)), this,
            SLOT(onMsgs(QString, QStringList)));
    connect(engine, SIGNAL(connectedChanged()), this, SLOT(onConnected()));
    connect(engine, SIGNAL(chatsChanged(QStringList)), this, SLOT(onChats(QStringList)));
    connect(outbox, SIGNAL(changed(QString)), this, SLOT(onOutbox(QString)));
    connect(engine, SIGNAL(replied(QString, QString, QVariant)), this, SLOT(onReplied(QString, QString, QVariant)));
    connect(engine, SIGNAL(failed(QString, QString, QString)), this, SLOT(onFailed(QString, QString, QString)));
    m_retry.setSingleShot(true);
    connect(&m_retry, SIGNAL(timeout()), this, SLOT(retryTranslate()));
    m_trSoon.setSingleShot(true);
    connect(&m_trSoon, SIGNAL(timeout()), this, SLOT(askTranslate()));
    QTimer::singleShot(kFirstLoadMs, this, SLOT(loadFirst()));
}

// The page goes first, with a spinner: the first page's cards hold the UI thread for most of a second.
void MessageModel::loadFirst()
{
    loadPage();
    m_loading = false;
    emit loadingChanged();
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
    const Msg &m = m_all[e.msg];
    if (m.service)
        return "service";
    // A row's type never changes: its kind, media, link preview and a location's map picture don't.
    const QString media = m.data["media"].toString();
    if (e.members.isEmpty() && (media == "photo" || media == "video"
                                || (media == "location" && m.data["hasThumb"].toBool())))
        return "picture";
    return e.members.isEmpty() && m.kind == 0 && m.data["linkTitle"].toString().isEmpty() ? "text" : "msg";
}

QVariant MessageModel::data(const QVariantList &indexPath)
{
    const Entry e = m_entries.value(indexPath.value(0).toInt());
    if (e.msg < 0)
        return e.title;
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
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i].key == id)
            return i;
        foreach (int j, m_entries[i].members) {
            if (m_all[j].id == id)
                return i;
        }
    }
    return -1;
}

// A row costs about 3 ms to read, so a page stops at the first day's end with kPageMin rows in it, found from the
// rows' times alone; with none in kPage rows it takes the rest of its oldest row's day. The loaded set holds whole days.
void MessageModel::loadPage()
{
    QString where;
    QVariantList args;
    if (const Msg *o = oldest()) {
        where = "AND (ts < ? OR (ts = ? AND rowid < ?))";
        args << o->ts << o->ts << o->rowid;
    }
    const QList<qint64> times = pageTimes(where, args, kPage);
    int cut = -1;
    for (int i = kPageMin; i < times.size() && cut < 0; ++i) {
        if (QDateTime::fromTime_t(times[i]).date() != QDateTime::fromTime_t(times[i - 1]).date())
            cut = i;
    }
    m_atStart = cut < 0 && times.size() < kPage;
    QList<Msg> rows = select(where, args, cut >= 0 ? cut : kPage);
    if (cut < 0 && !m_atStart && !rows.isEmpty()) {
        const Msg o = rows.first();
        const uint midnight =
            QDateTime(QDateTime::fromTime_t(o.ts).date(), QTime(0, 0)).toTime_t();
        rows = select("AND ts >= ? AND (ts < ? OR (ts = ? AND rowid < ?))",
                      QVariantList() << midnight << o.ts << o.ts << o.rowid, -1) + rows;
    }
    merge(QStringList(), rows, true);
}

void MessageModel::nearTop(const QVariantList &firstVisible)
{
    if (m_atStart || firstVisible.isEmpty())
        return;
    if (firstVisible.value(0).toInt() >= m_entries.size() - kNearTop)
        loadPage();
}

// ponytail: a match far back loads every message in between, one itemAdded each; a window around
// the match if that is slow.
int MessageModel::reveal(const QString &id)
{
    const int at = entryOf(id);
    if (at >= 0 || m_atStart || !oldest())
        return at;
    const QList<Msg> target = select("AND id = ?", QVariantList() << id, 1);
    if (target.isEmpty())
        return -1;
    const Msg o = *oldest();
    const uint midnight =
        QDateTime(QDateTime::fromTime_t(target.first().ts).date(), QTime(0, 0)).toTime_t();
    merge(QStringList(), select("AND ts >= ? AND (ts < ? OR (ts = ? AND rowid < ?))",
                                QVariantList() << midnight << o.ts << o.ts << o.rowid, -1), true);
    return entryOf(id);
}

void MessageModel::unspoil(const QString &id)
{
    m_revealed.insert(id);
    onMsgs(m_chat, QStringList(id));
}

void MessageModel::onMsgs(const QString &chat, const QStringList &ids)
{
    if (chat != m_chat || m_loading) // the first page reads it anyway
        return;
    // SQLite binds 999 values at most.
    QList<Msg> fresh;
    for (int from = 0; from < ids.size(); from += 500) {
        const QStringList part = ids.mid(from, 500);
        QVariantList args;
        QStringList marks;
        foreach (const QString &id, part) {
            args << id;
            marks << "?";
        }
        fresh += select(QString("AND id IN (%1)").arg(marks.join(",")), args, part.size());
    }
    merge(ids, fresh, false);
}

// Events sent while the link was down are lost: read everything from the oldest loaded message
// on again (not the newest N: messages that came meanwhile would push loaded ones out).
void MessageModel::onConnected()
{
    if (!m_engine || !m_engine->connected() || m_loading)
        return;
    m_asked.clear(); // a fetch the engine lost with its restart is asked again
    m_askedTr.clear(); // and a translation
    m_toTranslate.clear();
    if (!m_translating.isEmpty()) {
        m_translating.clear();
        emit translatingChanged();
    }
    m_retries = 0;
    m_retry.stop();
    reload();
}

void MessageModel::onChats(const QStringList &jids)
{
    if (m_loading || !jids.contains(m_chat))
        return;
    const QString now = readTranslate();
    if (now == m_translate)
        return;
    m_translate = now;
    emit translateChanged();
    m_askedTr.clear();
    m_toTranslate.clear();
    m_trSoon.stop();
    if (!m_translating.isEmpty()) {
        m_translating.clear();
        emit translatingChanged();
    }
    m_retries = 0;
    m_retry.stop();
    reload();
}

// What left the outbox is the engine's now, and its row is in chats.db before the answer that took it, so it
// is read at once: the msgs event may be behind, and the bubble must not vanish meanwhile. A taken-back send
// has no row, and goes.
void MessageModel::onOutbox(const QString &chat)
{
    if (chat != m_chat || m_loading || !m_outbox)
        return;
    QStringList gone;
    foreach (const Msg &m, m_all) {
        if (m.pending && !m_outbox->has(m.id))
            gone << m.id;
    }
    if (gone.isEmpty())
        merge(QStringList(), QList<Msg>(), false);
    else
        onMsgs(m_chat, gone);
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
    if (m_loading || !m_engine || !m_engine->connected())
        return;
    ++m_retries;
    reload();
}

void MessageModel::reload()
{
    if (!oldest()) {
        loadPage();
        return;
    }
    const Msg o = *oldest();
    QStringList asked;
    foreach (const Msg &m, m_all)
        asked << m.id; // one that isn't read again is gone
    const QList<Msg> fresh = select("AND (ts > ? OR (ts = ? AND rowid >= ?))",
                                    QVariantList() << o.ts << o.ts << o.rowid, -1);
    foreach (const Msg &m, fresh)
        asked << m.id;
    merge(asked, fresh, false);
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
