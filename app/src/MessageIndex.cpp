#include "MessageIndex.h"

using MediaPreview::Source;

void MessageIndex::rebuild(const QList<Msg> &rows, const QList<Entry> &entries)
{
    m_rows.clear();
    m_entries.clear();
    m_rows.reserve(rows.size());
    m_entries.reserve(rows.size());
    for (int i = 0; i < rows.size(); ++i)
        m_rows.insert(rows.at(i).id, i);
    for (int i = 0; i < entries.size(); ++i) {
        const Entry &e = entries.at(i);
        m_entries.insert(e.key, i);
        foreach (int j, e.members)
            m_entries.insert(rows.at(j).id, i);
    }
}

QString MessageIndex::itemType(const Msg &m, bool album)
{
    if (m.service)
        return "service";
    const QString media = m.data["media"].toString();
    if (!album && (media == "photo" || media == "video"
                   || (media == "location" && m.data["hasThumb"].toBool())))
        return "picture";
    return !album && m.kind == 0 && m.data["linkTitle"].toString().isEmpty() ? "text" : "msg";
}

// Receipts and reactions can re-read the same message while its preview is
// queued. Keep its request and image only if the preview inputs still agree.
void MessageIndex::retainPreview(const Msg &previous, Msg &now)
{
    if (!previous.preview || !now.preview)
        return;
    const Source &a = *previous.preview, &b = *now.preview;
    if (a.chat != b.chat || a.id != b.id || a.kind != b.kind || a.covered != b.covered
        || a.path != b.path || a.size != b.size || a.thumb != b.thumb)
        return;
    now.preview = previous.preview;
    if (!previous.previewRequested)
        return;
    now.previewRequested = true;
    now.previewFile = previous.previewFile;
    now.previewCheckAfter = previous.previewCheckAfter;
    now.data["thumb"] = previous.data.value("thumb");
    now.data["hasThumb"] = previous.data.value("hasThumb");
    now.data["animated"] = previous.data.value("animated");
    if (!previous.previewFile.isEmpty())
        now.data["ratio"] = previous.data.value("ratio");
}

// Compare encoded sources and the retained preview identity. The wave's
// original bars are already compared in waveData.
bool MessageIndex::sameCard(const Msg &left, const Msg &right)
{
    const QVariantMap &a = left.data, &b = right.data;
    if (a.size() != b.size() || left.thumb != right.thumb || left.quoteThumb != right.quoteThumb
        || left.preview != right.preview)
        return false;
    QVariantMap::const_iterator i = a.constBegin(), j = b.constBegin();
    for (; i != a.constEnd(); ++i, ++j) {
        const QString &key = i.key();
        if (key != j.key())
            return false;
        if (key == "thumb" || key == "linkThumb" || key == "quoteThumb" || key == "wave")
            continue;
        if (i.value() != j.value())
            return false;
    }
    return true;
}

static bool sameStructure(const MessageIndex::Msg &a, const MessageIndex::Msg &b)
{
    // Match the ordering, card type and every input used by Albums::joins.
    return !a.pending && !b.pending && a.ts == b.ts && a.rowid == b.rowid && a.day == b.day
        && a.kind == b.kind && a.service == b.service && a.who == b.who
        && a.data.value("out").toBool() == b.data.value("out").toBool()
        && a.data.value("deleted").toBool() == b.data.value("deleted").toBool()
        && a.data.value("spoiler").toBool() == b.data.value("spoiler").toBool()
        && (a.data.value("forwarded").toInt() > 0) == (b.data.value("forwarded").toInt() > 0)
        && a.data.value("text").toString().isEmpty() == b.data.value("text").toString().isEmpty()
        && a.data.value("quote").toString().isEmpty() == b.data.value("quote").toString().isEmpty()
        && MessageIndex::itemType(a, false) == MessageIndex::itemType(b, false);
}

bool MessageIndex::replace(QList<Msg> &rows, const QStringList &asked, const QList<Msg> &fresh,
                           QSet<int> &touched, QList<int> &changed) const
{
    // Validate the entire batch before writing a row. A missing result can
    // mean deletion and must go through the structural merge.
    if (asked.isEmpty() || asked.size() != fresh.size())
        return false;
    QSet<QString> remaining;
    foreach (const QString &id, asked)
        remaining.insert(id);
    foreach (const Msg &now, fresh) {
        const int row = rowOf(now.id);
        if (!remaining.remove(now.id) || row < 0 || !sameStructure(rows.at(row), now))
            return false;
    }
    foreach (Msg now, fresh) {
        const int row = rowOf(now.id);
        Msg &previous = rows[row];
        retainPreview(previous, now);
        if (sameCard(previous, now))
            continue;
        previous = now;
        const int at = entryOf(now.id);
        if (at >= 0) {
            touched.insert(at);
            changed.append(row);
        }
    }
    return true;
}
