#include "ChatListModel.h"

#include "colors.h"
#include "dates.h"

#include <bb/utility/i18n/Formatting>
#include <QDateTime>
#include <QDebug>
#include <QLocale>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>

using namespace bb::utility::i18n;

// What the Message info page lists: who reacted to a message, and who got, read and played one of ours.

// A ContactRow's row. sender is '' for us, else a person's key; name is the one kept with the row.
static QVariantMap person(const QString &sender, const QString &chatName, const QString &name, const QString &photo)
{
    const QString who = sender.isEmpty() ? ChatListModel::tr("You")
        : !chatName.isEmpty() ? chatName : !name.isEmpty() ? name : sender.section('@', 0, 0);
    QVariantMap row;
    row["jid"] = sender;
    row["name"] = who;
    row["initials"] = initials(who);
    row["color"] = pickColor(sender, kSenders, kSenderCount);
    row["photo"] = photo;
    return row;
}

static QVariantMap line(const QString &text, const QString &time = QString())
{
    QVariantMap row;
    row["line"] = text;
    row["time"] = time;
    return row;
}

QVariantList ChatListModel::reactors(const QString &jid, const QString &id)
{
    QVariantList rows;
    QSqlDatabase db = QSqlDatabase::database(m_dbName, false);
    if (!db.isOpen() && !db.open())
        return rows;
    QSqlQuery q(db);
    q.prepare("SELECT r.sender, c.name, r.sender_name, c.photo, r.emoji FROM reactions r "
              "LEFT JOIN chats c ON c.jid = r.sender WHERE r.chat = ? AND r.msg = ? ORDER BY r.ts, r.sender");
    q.addBindValue(jid);
    q.addBindValue(id);
    if (!q.exec()) {
        qWarning() << "reactions:" << q.lastError().text();
        return rows;
    }
    while (q.next()) {
        QVariantMap row = person(q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString());
        row["emoji"] = q.value(4);
        rows << row;
    }
    return rows;
}

QVariantList ChatListModel::receipts(const QString &jid, const QString &id)
{
    QVariantList rows;
    QSqlDatabase db = QSqlDatabase::database(m_dbName, false);
    if (!db.isOpen() && !db.open())
        return rows;
    QSqlQuery q(db);
    q.prepare("SELECT ts, state FROM messages WHERE chat = ? AND id = ?");
    q.addBindValue(jid);
    q.addBindValue(id);
    if (!q.exec() || !q.next())
        return rows;
    const uint sent = q.value(0).toUInt();
    const int state = q.value(1).toInt();
    dayFormatter().applyCurrentTimeAsAnchor();
    const QLocale locale = m_region.locale();
    const QString clock = timeFormat(locale, DateFormat::Short);
    const QDate today = QDate::currentDate();
    const auto at = [&](uint ts) {
        const QDateTime when = QDateTime::fromTime_t(ts);
        const QString time = locale.toString(when.time(), clock);
        return when.date() == today ? time : dayLabel(when, today, locale, dayFormatter()) + ", " + time;
    };
    if (state >= 1 && state <= 3)
        rows << line(tr("Sent"), at(sent));

    q.prepare("SELECT r.sender, c.name, r.sender_name, c.photo, r.delivered, r.read, r.played FROM receipts r "
              "LEFT JOIN chats c ON c.jid = r.sender WHERE r.chat = ? AND r.msg = ? "
              "ORDER BY COALESCE(r.played, r.read, r.delivered) DESC, r.sender");
    q.addBindValue(jid);
    q.addBindValue(id);
    if (!q.exec()) { // an engine older than the table
        qWarning() << "receipts:" << q.lastError().text();
        return rows;
    }
    const bool group = jid.endsWith("@g.us");
    QVariantList played, read, delivered;
    while (q.next()) {
        const uint d = q.value(4).toUInt(), r = q.value(5).toUInt(), p = q.value(6).toUInt();
        if (!group) {
            if (d)
                delivered << line(tr("Delivered"), at(d));
            if (r)
                read << line(tr("Read"), at(r));
            if (p)
                played << line(tr("Played"), at(p));
            continue;
        }
        // Each person once, under the furthest they got.
        QVariantMap row = person(q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString());
        row["time"] = at(p ? p : r ? r : d);
        (p ? played : r ? read : delivered) << row;
    }
    if (!group) {
        rows << delivered << read << played;
    } else {
        if (!played.isEmpty())
            rows << line(tr("Played by (%1)").arg(played.size())) << played;
        if (!read.isEmpty())
            rows << line(tr("Read by (%1)").arg(read.size())) << read;
        if (!delivered.isEmpty())
            rows << line(tr("Delivered to (%1)").arg(delivered.size())) << delivered;
    }
    // Sent before the engine kept the receipts: how far it got, with no time.
    if (played.isEmpty() && read.isEmpty() && delivered.isEmpty() && (state == 2 || state == 3))
        rows << line(state == 3 ? tr("Read") : tr("Delivered"));
    return rows;
}
