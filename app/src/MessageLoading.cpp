#include "MessageModel.h"

#include "EngineLink.h"
#include "MessagePage.h"
#include "Outbox.h"

#include <QDebug>

// A single request owns the model's read slot until its last UI slice has
// committed. Later notifications accumulate independently of that snapshot.
void MessageModel::schedule()
{
    if (!m_stopped && !m_token && !m_dispatch.isActive())
        m_dispatch.start(0);
}

void MessageModel::stopReading()
{
    if (m_stopped)
        return;
    m_stopped = true;
    m_token.clear();
    m_pendingRows.clear();
    invalidatePreviews();
    m_answer = MessageRead();
    m_prepared.clear();
    m_delay.stop();
    m_dispatch.stop();
    m_backoff.stop();
    m_older.stop();
    m_retry.stop();
    m_trSoon.stop();
    m_jump.clear();
}

void MessageModel::accountChanged()
{
    if (!m_engine || !m_engine->linked())
        stopReading();
    else
        schedule();
}

void MessageModel::requestPins()
{
    m_pins = true;
    schedule();
}

void MessageModel::queueIds(const QStringList &ids)
{
    // One store batch fits. Beyond that, scan the loaded range from its
    // newest edge instead of retaining an unbounded history of sync events.
    if (m_overflow)
        return;
    foreach (const QString &id, ids) {
        if (!m_dirty.contains(id)) {
            if (m_dirty.size() >= 500) {
                m_dirty.clear();
                m_dirtyIds.clear();
                m_overflow = m_refresh = true;
                break;
            }
            m_dirty.insert(id);
            m_dirtyIds.append(id);
        }
    }
    schedule();
}

// Keep the old pending row until a *successful* post-removal lookup can
// replace it with its committed version, or confirm that it was taken back.
void MessageModel::onOutbox(const QString &chat)
{
    if (m_stopped || chat != m_chat || !m_outbox)
        return;
    QHash<QString, QVariantMap> current;
    foreach (const QVariant &entry, m_outbox->entries(m_chat)) {
        const QVariantMap values = entry.toMap();
        const QString id = values.value("id").toString();
        current.insert(id, values);
        if (!m_outgoing.contains(id) && !m_handoff.remove(id))
            m_order.append(id);
        if (m_outgoing.value(id) != values && !m_prepare.contains(id))
            m_prepare.append(id);
    }
    QStringList gone;
    for (auto it = m_outgoing.constBegin(); it != m_outgoing.constEnd(); ++it) {
        if (!current.contains(it.key())) {
            gone << it.key();
            m_handoff.insert(it.key());
            m_prepare.removeAll(it.key());
        }
    }
    m_outgoing.swap(current);
    queueIds(gone);
}

QList<MessageModel::Msg> MessageModel::pending(const QList<Msg> &db)
{
    QList<Msg> rows;
    if (m_pendingRows.isEmpty())
        return rows;
    QSet<QString> committed;
    foreach (const Msg &row, db)
        committed.insert(row.id);
    foreach (const QString &id, m_order) {
        if (!committed.contains(id) && m_pendingRows.contains(id))
            rows.append(m_pendingRows.value(id));
    }
    return rows;
}

void MessageModel::dispatch()
{
    if (m_token || m_stopped || !m_engine || !m_engine->linked())
        return;

    MessageRequest r;
    if (m_first && !m_backoff.isActive()) {
        r.kind = MessageRequest::Page;
    } else if (!m_prepare.isEmpty() && (!m_backoff.isActive() || !m_pendingRetry)) {
        r.kind = MessageRequest::Pending;
        while (!m_prepare.isEmpty() && r.outgoing.size() < MessagePage::kMaximum)
            r.outgoing.append(m_outgoing.value(m_prepare.takeFirst()));
    } else if (m_backoff.isActive()) {
        return;
    } else if (m_pins) {
        r.kind = MessageRequest::Pins;
        m_pins = false;
    } else if (!m_jump.isEmpty() && !m_targetKnown) {
        r.kind = MessageRequest::Target;
        r.ids << m_jump;
    } else if ((m_page || (!m_jump.isEmpty() && m_dirtyIds.isEmpty() && !m_overflow)) && !m_atStart) {
        r = m_history;
        m_page = true;
        m_older.stop();
    } else if (!m_dirtyIds.isEmpty() || (!m_overflow && !m_handoff.isEmpty())) {
        r.kind = MessageRequest::Ids;
        while (!m_dirtyIds.isEmpty() && r.ids.size() < MessagePage::kMaximum) {
            const QString id = m_dirtyIds.takeFirst();
            m_dirty.remove(id);
            r.ids << id;
        }
        // Overflow can discard a notification, never an outbox handoff.
        // These IDs stay here until a successful post-removal read.
        if (r.ids.isEmpty()) {
            foreach (const QString &id, m_handoff) {
                r.ids << id;
                if (r.ids.size() == MessagePage::kMaximum)
                    break;
            }
        }
    } else if (m_meta) {
        m_meta = false;
        r.kind = MessageRequest::Meta;
    } else if (m_refresh || m_scanning) {
        m_overflow = false;
        if (m_refresh && !oldest()) {
            // A previously empty chat may have received a full history sync.
            // Start at the newest edge with a single bounded page.
            m_refresh = m_scanning = m_atStart = false;
            m_history = MessageRequest();
            m_first = m_page = true;
            m_verify.clear();
            schedule();
            return;
        }
        if (m_refresh) {
            m_refresh = false;
            m_scanning = true;
            m_range = MessageRequest();
            m_range.kind = MessageRequest::Range;
            m_range.floor = !m_atStart && m_history.before;
            m_range.floorTs = m_history.beforeTs;
            m_range.floorRow = m_history.beforeRow;
            m_verify.clear();
            foreach (const Msg &m, m_all) {
                if (!m.pending)
                    m_verify.insert(m.id);
            }
        }
        r = m_range;
    } else if (!m_verify.isEmpty()) {
        // A missing row may have moved across a range boundary. Check it
        // explicitly, even when a mass deletion exceeds the dirty budget.
        r.kind = MessageRequest::Ids;
        while (!m_verify.isEmpty() && r.ids.size() < MessagePage::kMaximum) {
            r.ids << *m_verify.constBegin();
            m_verify.remove(r.ids.last());
        }
    } else {
        return;
    }

    tick();
    r.locale = m_locale;
    r.now = m_now;
    r.clock = m_clock;
    r.chat = m_chat;
    r.group = m_group;
    r.translate = m_translate;
    // The unique handle covers the account, page instance, generation and
    // requested cursor. Issuing another request never reuses a live handle.
    m_token = QSharedPointer<int>(new int(0));
    r.token = m_token;
#ifdef HB_PAGE_TIMINGS
    m_readTime.start();
#endif
    emit readWanted(r);
}

void MessageModel::onRead(const MessageRead &result)
{
    if (!m_token || result.request.chat != m_chat || result.request.token.toStrongRef() != m_token)
        return;
    m_answer = result;
    if (!m_delay.isActive())
        QTimer::singleShot(0, this, SLOT(applyRows()));
}

void MessageModel::applyRows()
{
    if (!m_token || m_answer.request.token.toStrongRef() != m_token || !m_engine || !m_engine->linked())
        return;
    // Materialize the UI-only fields in short turns. The model still gets
    // one coherent diff, so a partially prepared album is never visible.
    QElapsedTimer slice;
    slice.start();
    if (m_answer.request.kind != MessageRequest::Target) {
        while (m_prepared.size() < m_answer.rows.size()) {
            m_prepared.append(read(m_answer.rows[m_prepared.size()]));
            if (slice.elapsed() >= 4 && m_prepared.size() < m_answer.rows.size()) {
                QTimer::singleShot(0, this, SLOT(applyRows()));
                return;
            }
        }
    }
    finishRead();
#ifdef HB_PAGE_TIMINGS
    qDebug() << "messages: read kind" << int(m_answer.request.kind) << "ok" << m_answer.ok
             << "rows" << m_prepared.size() << "loaded" << m_all.size() << "total ms" << m_readTime.elapsed();
#endif
    m_prepared.clear();
    m_answer = MessageRead();
    m_token.clear();
    schedule();
}

void MessageModel::metadata(const MessageRead &result)
{
    if (m_translate != result.translate) {
        m_translate = result.translate;
        clearTranslations();
        emit translateChanged();
        if (!m_first)
            reload();
    }
    if (result.unread)
        emit unreadFound();
}

void MessageModel::retryRead(const MessageRequest &request)
{
    // A failed query is never evidence of deletion. Keep both the cursor and
    // pending rows until a successful retry. The timer avoids a busy loop.
    switch (request.kind) {
    case MessageRequest::Pins:
        m_pins = true;
        break;
    case MessageRequest::Ids:
        queueIds(request.ids);
        break;
    case MessageRequest::Meta:
        m_meta = true;
        break;
    case MessageRequest::Pending:
        foreach (const QVariant &entry, request.outgoing) {
            const QString id = entry.toMap().value("id").toString();
            if (m_outgoing.contains(id) && !m_prepare.contains(id))
                m_prepare << id;
        }
        m_pendingRetry = true;
        break;
    case MessageRequest::Target:
    case MessageRequest::Page:
        if (!m_jump.isEmpty() && (request.kind == MessageRequest::Page || request.ids.contains(m_jump))) {
            const QString id = m_jump;
            m_jump.clear();
            emit jumpReady(id, -1);
        }
        break;
    case MessageRequest::Range:
        break; // m_range still points to this chunk
    }
    m_backoff.start(m_retryMs);
    m_retryMs = qMin(5000, m_retryMs * 2);
}

void MessageModel::checkJump()
{
    if (m_jump.isEmpty())
        return;
    if (m_overflow || m_dirty.contains(m_jump) || (!m_scanning && m_verify.contains(m_jump)))
        return;
    const int at = entryOf(m_jump);
    if (at < 0 && !m_atStart) {
        if (!m_targetKnown || !m_history.before)
            return;
        // A withheld album may need another page even after passing the
        // target. A removed target must not cause a scan to the start.
        if (m_targetTs < m_history.beforeTs ||
            (m_targetTs == m_history.beforeTs && m_targetRow < m_history.beforeRow))
            return;
        if (m_openRun) {
            foreach (const Msg &row, m_all) {
                if (row.id == m_jump && !m_hidden.contains(row.id))
                    return;
            }
        }
    }
    const QString id = m_jump;
    m_jump.clear();
    emit jumpReady(id, at);
}

void MessageModel::finishRead()
{
    const MessageRequest &r = m_answer.request;
    if (!m_answer.ok) {
        retryRead(r);
    } else {
        m_retryMs = 250;
        switch (r.kind) {
        case MessageRequest::Pins:
            emit pinsReady(m_answer.pins);
            break;
        case MessageRequest::Meta:
            metadata(m_answer);
            break;
        case MessageRequest::Target:
            if (r.ids.first() == m_jump) {
                if (m_answer.rows.isEmpty()) {
                    m_jump.clear();
                    emit jumpReady(r.ids.first(), -1);
                } else {
                    m_targetKnown = true;
                    m_targetTs = m_answer.rows.first().ts;
                    m_targetRow = m_answer.rows.first().rowid;
                }
            }
            break;
        case MessageRequest::Pending: {
            m_pendingRetry = false;
            QStringList updated;
            for (int i = 0; i < m_prepared.size(); ++i) {
                const Msg &m = m_prepared.at(i);
                if (m_outgoing.value(m.id) == r.outgoing.at(i).toMap()) {
                    m_pendingRows.insert(m.id, m);
                    updated << m.id;
                }
            }
            if (!updated.isEmpty())
                merge(QStringList(), QList<Msg>(), false, updated);
            break;
        }
        case MessageRequest::Page:
        case MessageRequest::Range:
        case MessageRequest::Ids: {
            const bool page = r.kind == MessageRequest::Page;
            const bool range = r.kind == MessageRequest::Range;
            // We no longer know which IDs changed after dispatch. The
            // replacement scan and retained handoffs own their next read.
            if (m_overflow && !page)
                break;
            if (page) {
                if (m_first)
                    metadata(m_answer);
                m_first = false;
                m_page = false;
                m_atStart = !m_answer.more;
                m_openRun = m_answer.openRun;
            }
            if ((page || range) && !m_prepared.isEmpty()) {
                MessageRequest &cursor = page ? m_history : m_range;
                cursor.before = true;
                cursor.beforeTs = m_prepared.first().ts;
                cursor.beforeRow = m_prepared.first().rowid;
            }
            // An event received after dispatch has its own queued lookup. Do
            // not publish this older version, or remove it as a missing ID.
            QStringList asked;
            QList<Msg> fresh;
            foreach (const Msg &m, m_prepared) {
                if (range)
                    m_verify.remove(m.id);
                if (!m_dirty.contains(m.id)) {
                    fresh.append(m);
                    if (range)
                        asked << m.id;
                }
            }
            if (r.kind == MessageRequest::Ids) {
                foreach (const QString &id, r.ids) {
                    if (m_dirty.contains(id))
                        continue;
                    asked << id;
                    if (m_handoff.remove(id)) {
                        m_order.removeAll(id);
                        m_pendingRows.remove(id);
                    }
                }
            }
            if (page || !asked.isEmpty())
                merge(asked, fresh, page);
            if (range && !m_answer.more)
                m_scanning = false;
            if (page && !m_atStart && m_firstVisible >= m_entries.size() - kNearTop)
                m_older.start();
            break;
        }
        }
        checkJump();
    }
    if (m_loading && (!m_entries.isEmpty() || (!m_first && !m_older.isActive()) || !m_answer.ok)) {
        m_loading = false;
        emit loadingChanged();
    }
}
