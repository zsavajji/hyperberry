#ifndef MESSAGEINDEX_H
#define MESSAGEINDEX_H

#include "MediaPreview.h"
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QVariantMap>

// Structural changes rebuild the two lookups together. Ordinary receipt and
// reaction batches can then touch just their own rows and visible entries.
class MessageIndex
{
public:
    struct Msg
    {
        qint64 ts;
        qint64 rowid;
        int day;  // a julian day in local time
        QString id;
        int kind;
        QString who;  // the sender Albums compares
        bool service;
        bool pending;  // an outbox row: last in m_all
        QByteArray thumb, quoteThumb; // encoded sources for the opaque Cascades images
        QSharedPointer<MediaPreview::Source> preview;
        bool previewRequested = false;
        QString previewFile;
        qint64 previewCheckAfter = 0;
        QVariantMap data;
    };
    struct Entry
    {
        QString key;       // the message id, "album:" and the first member's id, or "day:" and the julian day
        QString title;
        int msg;  // index into m_all; -1 for a header
        QList<int> members;
        QString sig;  // an album's member ids joined: refresh tells a changed album by it
    };

    void rebuild(const QList<Msg> &rows, const QList<Entry> &entries);
    int rowOf(const QString &id) const { return m_rows.value(id, -1); }
    int entryOf(const QString &id) const { return m_entries.value(id, -1); }
    bool replace(QList<Msg> &rows, const QStringList &asked, const QList<Msg> &fresh,
                 QSet<int> &touched, QList<int> &changed) const;

    static QString itemType(const Msg &m, bool album);
    static bool sameCard(const Msg &a, const Msg &b);
    static void retainPreview(const Msg &previous, Msg &now);

private:
    QHash<QString, int> m_rows, m_entries;
};

#endif
