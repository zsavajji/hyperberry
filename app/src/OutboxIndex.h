#ifndef OUTBOXINDEX_H
#define OUTBOXINDEX_H

#include <QHash>
#include <QVariant>

class OutboxIndex
{
public:
    void rebuild(const QVariantList &entries)
    {
        m_byId.clear();
        m_byChat.clear();
        for (int i = 0; i < entries.size(); ++i)
            append(entries.at(i).toMap(), i);
    }

    void append(const QVariantMap &entry, int position)
    {
        const QString id = entry.value("id").toString();
        if (!m_byId.contains(id))
            m_byId.insert(id, position);
        m_byChat[entry.value("chat").toString()].append(position);
    }

    int position(const QString &id) const { return m_byId.value(id, -1); }

    QVariantList entries(const QVariantList &ordered, const QString &chat) const
    {
        QVariantList result;
        const QList<int> positions = m_byChat.value(chat);
        result.reserve(positions.size());
        foreach (int i, positions)
            result.append(ordered.at(i));
        return result;
    }

    QVariantMap latest(const QVariantList &ordered, const QString &chat) const
    {
        const auto it = m_byChat.constFind(chat);
        return it == m_byChat.constEnd() ? QVariantMap() : ordered.at(it.value().last()).toMap();
    }

private:
    QHash<QString, int> m_byId;
    QHash<QString, QList<int> > m_byChat;
};

#endif
