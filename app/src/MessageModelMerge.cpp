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

void MessageModel::merge(const QStringList &asked, const QList<Msg> &fresh, bool older,
                         const QStringList &pendingUpdates)
{
    // A midnight rollover also needs fresh day headers.
    if (!older && pendingUpdates.isEmpty() && m_titlesDay == QDate::currentDate().toJulianDay()) {
        QSet<int> touched;
        QList<int> changed;
        if (m_index.replace(m_all, asked, fresh, touched, changed)) {
#ifdef HB_LIVE_TIMINGS
            qDebug() << "messages: indexed, loaded/asked/entries updated" << m_all.size() << asked.size() << touched.size();
#endif
            foreach (int row, changed) {
                const Msg &m = m_all.at(row);
                if (!m_entries.at(entryOf(m.id)).members.isEmpty())
                    emit albumPreview(m.data);
            }
            foreach (int at, touched)
                emit itemUpdated(QVariantList() << at);
            return;
        }
    }
#ifdef HB_LIVE_TIMINGS
    qDebug() << "messages: structural, loaded/asked" << m_all.size() << asked.size();
#endif
    QHash<QString, Msg> back;
    foreach (const Msg &m, fresh)
        back.insert(m.id, m);
    const QSet<QString> was = QSet<QString>::fromList(asked);

    const Msg *first = oldest();
    bool prepend = older && asked.isEmpty() && first && !fresh.isEmpty()
        && lessThan(fresh.last(), *first) && m_pendingRows.isEmpty();
    if (prepend) {
        for (int i = 1; i < fresh.size(); ++i) {
            if (lessThan(fresh[i], fresh[i - 1])) {
                prepend = false;
                break;
            }
        }
    }
    if (prepend) {
        foreach (const Msg &m, m_all) {
            if (m.pending || back.contains(m.id)) {
                prepend = false;
                break;
            }
        }
    }
    if (prepend) {
        const QStringList old = keys();
        m_all = fresh + m_all;
        refresh(old, QSet<QString>(), true, fresh.size());
        return;
    }

    QSet<QString> loaded, updated, pendingIds;
    QHash<QString, Msg> pendingPreviews;
    QList<Msg> all;
    foreach (const Msg &m, m_all) {
        if (m.pending) {  // pending() makes them again below
            pendingIds.insert(m.id);
            if (pendingUpdates.contains(m.id))
                updated.insert(m.id);
            if (m.preview)
                pendingPreviews.insert(m.id, m);
            if (back.contains(m.id))
                updated.insert(m.id);
            continue;
        }
        loaded.insert(m.id);
        if (!was.contains(m.id))
            all.append(m);
        else if (back.contains(m.id)) {
            // Only a row that changed fills its card again: the list made cards for rows off the screen otherwise.
            Msg &now = back[m.id];
            MessageIndex::retainPreview(m, now);
            all.append(now);
            if (now.kind != m.kind || now.service != m.service || now.ts != m.ts || now.who != m.who
                || !MessageIndex::sameCard(now, m))
                updated.insert(m.id);
        }
    }
    bool incoming = false;
    foreach (const Msg &m, fresh) {
        if (loaded.contains(m.id))
            continue;
        if (older || m_atStart || pendingIds.contains(m.id) || !m_history.before || m.ts > m_history.beforeTs
            || (m.ts == m_history.beforeTs && m.rowid >= m_history.beforeRow)) {
            all.append(m);
            // History pages and jumps are not incoming live messages.
            if (!older && !m.data["out"].toBool())
                incoming = true;
        }
    }
    qStableSort(all.begin(), all.end(), lessThan);
    // A receipt can rebuild the outbox without rebinding the pending card.
    // Preserve its in-flight request, or ask the list to bind a changed source.
    QList<Msg> outgoing = pending(all);
    for (int i = 0; i < outgoing.size(); ++i) {
        Msg &now = outgoing[i];
        const auto previous = pendingPreviews.constFind(now.id);
        if (previous != pendingPreviews.constEnd()) {
            MessageIndex::retainPreview(*previous, now);
            if (previous->preview != now.preview)
                updated.insert(now.id);
        }
    }
    all += outgoing;

    const QStringList old = keys();
    m_all = all;
    refresh(old, updated, older);
    if (incoming)
        emit this->incoming();
}

static bool isSubsequence(const QStringList &a, const QStringList &b)
{
    int i = 0;
    for (int j = 0; j < b.size() && i < a.size(); ++j) {
        if (a[i] == b[j])
            ++i;
    }
    return i == a.size();
}

// itemAdded and itemRemoved never move the rows on screen; an AddRemove did. So when the rows both lists hold
// keep their order, the change is told one by one: removals descending, then insertions ascending. Only a
// reorder is an AddRemove; an album that gains or loses a member, or has one updated, is itemUpdated.
void MessageModel::refresh(const QStringList &old, const QSet<QString> &updated, bool older, int prepended)
{
    QHash<QString, QString> sigs; // the albums as they were: m_entries is still the old list
    foreach (const Entry &e, m_entries) {
        if (!e.sig.isEmpty())
            sigs.insert(e.key, e.sig);
    }
    rebuild(prepended);
    const QStringList now = keys();

    if (old.isEmpty()) {
        if (!now.isEmpty())
            emit itemsChanged(DataModelChangeType::Init);
        return;
    }
    const QSet<QString> there = QSet<QString>::fromList(now);
    QStringList previous = old;
    QSet<int> touched;
    // Only the unit just before the trailing day header can grow into the older page.
    // Follow its original first member when the extended album takes a new key.
    if (older && old.size() >= 2) {
        const int boundary = old.size() - 2;
        const QString key = old.at(boundary);
        if (sigs.contains(key) && !there.contains(key)) {
            const int at = entryOf(key.mid(QString("album:").size()));
            if (at >= 0 && !m_entries.at(at).sig.isEmpty() && !old.contains(now.at(at))) {
                previous[boundary] = now.at(at);
                touched.insert(at);
            }
        }
    }
    QStringList kept;
    foreach (const QString &k, previous) {
        if (there.contains(k))
            kept << k;
    }
    if (isSubsequence(kept, now)) {
        if (!older && !now.isEmpty() && !QSet<QString>::fromList(old).contains(now[0]))
            emit newestComing();
        for (int j = old.size() - 1; j >= 0; --j) {
            if (!there.contains(previous[j]))
                emit itemRemoved(QVariantList() << j); // descending: the others keep their places
        }
        int i = 0;
        for (int j = 0; j < now.size(); ++j) {
            if (i < kept.size() && kept[i] == now[j])
                ++i;
            else
                emit itemAdded(QVariantList() << j);
        }
    } else {
        // ponytail: if a sent message's new server time reorders rows and the list jumps, emit
        // itemMoved.
        Moves *moves = new Moves;
        moves->oldGroups = previous;
        for (int i = 0; i < now.size(); ++i)
            moves->groups.insert(now[i], i);
        emit itemsChanged(DataModelChangeType::AddRemove, QSharedPointer<IndexMapper>(moves));
    }
    foreach (const QString &id, updated)
        touched.insert(entryOf(id));
    for (int j = 0; j < m_entries.size(); ++j) {
        const Entry &e = m_entries[j];
        if (!e.sig.isEmpty() && sigs.contains(e.key) && sigs.value(e.key) != e.sig)
            touched.insert(j);
    }
    touched.remove(-1);
    foreach (int at, touched)
        emit itemUpdated(QVariantList() << at);
}

// Cached per day: the formatter's anchor and the locale are dear to read on each rebuild.
QString MessageModel::dayTitle(const Msg &m)
{
    const QDate today = QDate::currentDate();
    if (m_titlesDay != today.toJulianDay()) {
        m_titlesDay = today.toJulianDay();
        m_dayTitles.clear();
        dayFormatter().applyCurrentTimeAsAnchor();
    }
    QHash<int, QString>::const_iterator it = m_dayTitles.constFind(m.day);
    if (it != m_dayTitles.constEnd())
        return it.value();
    const QDateTime when = QDateTime::fromTime_t(m.ts);
    const QString title = when.date().daysTo(today) < 7 ? dayLabel(when, today, m_locale, dayFormatter())
                                                      : longDay(when.date(), m_locale);
    m_dayTitles.insert(m.day, title);
    return title;
}

void MessageModel::rebuild(int prepended)
{
    const bool wasEmpty = m_entries.isEmpty();
    const bool incremental = prepended > 0 && m_entries.size() >= 2;
    int oldestShown = -1;
    int oldestUnitEnd = -1;
    if (incremental) {
        // The trailing header follows the oldest visible unit; earlier physical rows may be withheld.
        const Entry &oldest = m_entries[m_entries.size() - 2];
        oldestShown = oldest.msg + prepended;
        oldestUnitEnd = (oldest.members.isEmpty() ? oldest.msg : oldest.members.last()) + prepended;
    }
    // A day's header follows its messages, walked backwards; a day with only hidden messages has no header.
    std::vector<Albums::Row> rows;
    QList<int> shown;
    int consumedThrough = -1;
    for (int i = 0; i < m_all.size(); ++i) {
        const Msg &m = m_all[i];
        if (m_hidden.contains(m.id))
            continue;
        Albums::Row r;
        r.ts = m.ts;
        r.day = m.day;
        r.kind = m.kind;
        r.deleted = m.data["deleted"].toBool();
        r.text = !m.data["text"].toString().isEmpty();
        r.spoiler = m.data["spoiler"].toBool();
        r.forwarded = m.data["forwarded"].toInt() > 0;
        r.quote = !m.data["quote"].toString().isEmpty();
        r.out = m.data["out"].toBool();
        r.sender = m.who.toUtf8().constData();
        if (incremental && i > oldestUnitEnd && !rows.empty() && !Albums::joins(rows.back(), r))
            break;
        shown.append(i);
        rows.push_back(r);
        consumedThrough = i;
    }
    if (m_openRun) {
        const int withheld = Albums::leadingRun(rows);
        if (incremental && withheld > 0 && shown[withheld - 1] >= oldestShown) {
            // Withholding reaches the previous display boundary, so rebuild its headers as well.
            rebuild();
            return;
        }
        rows.erase(rows.begin(), rows.begin() + withheld);
        shown.erase(shown.begin(), shown.begin() + withheld);
    }
    if (incremental) {
        m_entries.removeLast(); // The previous oldest day header is regenerated below.
        while (!m_entries.isEmpty()) {
            const Entry &e = m_entries.last();
            if (e.msg < 0 || e.msg + prepended > consumedThrough)
                break;
            m_entries.removeLast();
        }
        for (int i = 0; i < m_entries.size(); ++i) {
            Entry &e = m_entries[i];
            if (e.msg >= 0)
                e.msg += prepended;
            for (int j = 0; j < e.members.size(); ++j)
                e.members[j] += prepended;
        }
    } else {
        m_entries.clear();
    }
    const std::vector<Albums::Run> runs = Albums::find(rows);
    QList<Entry> units;
    int run = 0;
    for (int k = 0; k < shown.size();) {
        Entry e;
        e.key = m_all[shown[k]].id;
        e.msg = shown[k];
        int n = 1;
        if (run < int(runs.size()) && runs[run].start == k) {
            n = runs[run++].count;
            QStringList ids;
            for (int j = k; j < k + n; ++j) {
                e.members << shown[j];
                ids << m_all[shown[j]].id;
            }
            e.key = "album:" + e.key;
            e.sig = ids.join(",");
        }
        k += n;
        units.append(e);
    }
    for (int u = units.size() - 1; u >= 0; --u) {
        const Msg &m = m_all[units[u].msg];
        m_entries.append(units[u]);
        if (u == 0 || m_all[units[u - 1].msg].day != m.day) {
            Entry h;
            h.key = "day:" + QString::number(m.day);
            h.title = dayTitle(m);
            h.msg = -1;
            m_entries.append(h);
        }
    }
    m_index.rebuild(m_all, m_entries);
    if (wasEmpty != m_entries.isEmpty())
        emit emptyChanged();
}
