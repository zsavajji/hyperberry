#include "MessageModel.h"

#include "EngineLink.h"
#include "MediaData.h"
#include "MessageRead.h"
#include "Sticker.h"
#include "Waveform.h"
#include "dates.h"

#include <bb/cascades/Image>
#include <bb/utility/i18n/Formatting>
#include <QDateTime>

using namespace bb::utility::i18n;

MessageModel::Msg MessageModel::read(MessageRow &row)
{
    Msg m;
    m.pending = row.data.value("outbox").toBool();
    m.rowid = row.rowid;
    m.id = row.id;
    m.ts = row.ts;
    m.day = row.day;
    m.kind = row.kind;
    m.who = row.who;
    m.service = row.service;
    // The queued signal has returned. Take the worker's map without copying
    // every key when adding the images below.
    m.data.swap(row.data);
    if (m.service)
        return m;

    const QVariantList &q = row.columns;
    m.thumb = q.value(19).toByteArray();
    m.quoteThumb = row.storyThumb;
    const int kind = m.kind;
    const QString text = q.value(8).toString();
    const bool deleted = m.data.value("deleted").toBool();
    if (kind == 5 && !deleted && q.value(17).toInt() == 1)
        Sticker::fetch(m_engine, m_chat, m.id, m_asked);
    const bool covered = m.data["spoiler"].toBool() && !deleted && !m_revealed.contains(m.id);
    m.data["spoiler"] = covered;
    MediaData::fill(m.data, deleted ? 0 : kind, text, q.value(19).toByteArray(),
                    q.value(20).toInt(), q.value(21).toInt(), q.value(22).toLongLong(),
                    q.value(15).toInt(), q.value(17).toInt(), q.value(23).toString(), m_locale,
                    covered);
    const bool downloaded = q.value(17).toInt() == 2 && !q.value(23).toString().isEmpty();
    if (!deleted && (covered || (downloaded && (kind == 1 || kind == 5)))) {
        // The row owns its request. No work starts until the list asks for the row.
        m.preview = QSharedPointer<MediaPreview::Source>(new MediaPreview::Source);
        m.preview->chat = m_chat;
        m.preview->id = m.id;
        m.preview->kind = kind;
        m.preview->path = downloaded ? q.value(23).toString() : QString();
        m.preview->thumb = q.value(19).toByteArray();
        m.preview->covered = covered;
        m.preview->size = q.value(22).toLongLong();
    }
    if (m.data.value("voice").toBool())
        m.data["wave"] = Waveform::image(q.value(16).toByteArray());

    // An Image even when empty, so a recycled card never keeps another row's.
    m.data["quoteThumb"] = QVariant::fromValue(row.storyThumb.isEmpty() ? bb::cascades::Image()
                                                                       : bb::cascades::Image(row.storyThumb));
    return m;
}

// Only what is drawn is asked for, and the queue goes out 200 ms later: a whole page at once kept the service busy.
void MessageModel::wantTranslation(const Msg &m)
{
    if (m_stopped || !m.data.value("wantTr").toBool() || m_askedTr.contains(m.id) || m_toTranslate.contains(m.id))
        return;
    m_toTranslate << m.id;
    if (!m_trSoon.isActive())
        m_trSoon.start(200);
}

// What wantTranslation queued goes to the engine in requests of at most 200 ids. The engine's msgs event for
// each translation reads the row again, now with its tr_lang: nothing is queued twice.
void MessageModel::askTranslate()
{
    QStringList ids = m_toTranslate;
    m_toTranslate.clear();
    while (!ids.isEmpty() && m_engine) {
        const QStringList part = ids.mid(0, 200);
        ids = ids.mid(part.size());
        QVariantMap args;
        args["chat"] = m_chat;
        QVariantList list;
        foreach (const QString &id, part)
            list << id;
        args["ids"] = list;
        args["to"] = m_translate;
        const QString request = m_engine->requestQuiet("msg.translate", args);
        if (request.isEmpty())
            return; // not connected: the link coming back reads the rows again
        m_translating.insert(request, part);
        if (m_translating.size() == 1)
            emit translatingChanged();
        foreach (const QString &id, part)
            m_askedTr.insert(id);
    }
}

QString MessageModel::longDay(const QDate &date, const QLocale &locale)
{
    const int day = date.toJulianDay();
    QHash<int, QString>::const_iterator it = m_longDays.constFind(day);
    if (it != m_longDays.constEnd())
        return it.value();
    const QString label = capitalized(locale.toString(date, QLocale::LongFormat));
    m_longDays.insert(day, label);
    return label;
}

void MessageModel::tick()
{
    m_locale = m_region.locale();
    m_clock = timeFormat(m_locale, DateFormat::Short);
    m_now = QDateTime::currentDateTime().toTime_t();
}
