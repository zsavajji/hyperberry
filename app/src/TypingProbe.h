#ifndef TYPINGPROBE_H
#define TYPINGPROBE_H

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QtDebug>

// Measures slow typing in the composer, for ui.log: one line a burst (a second without a key ends it), times and counts only, never the text.
//   key to text: from the key's arrival at the page to the field's textChanging, the trip through the input server and the field
//   handler: our own work on a change
//   UI late: how far a 20 ms timer ran behind, the UI thread being busy with anything
class TypingProbe : public QObject
{
    Q_OBJECT

public:
    explicit TypingProbe(QObject *parent = 0) : QObject(parent)
    {
        m_beat.setInterval(20);
        connect(&m_beat, SIGNAL(timeout()), this, SLOT(beat()));
        m_clock.start();
        clear();
    }

    Q_INVOKABLE void key()
    {
        touch();
        ++m_keys;
        if (m_keyAt < 0)
            m_keyAt = m_last;
    }
    Q_INVOKABLE void changing(int length)
    {
        touch();
        if (m_changes++)
            m_gapMax = qMax(m_gapMax, m_last - m_changeAt);
        m_changeAt = m_last;
        m_length = length;
        if (m_keyAt >= 0) {
            const qint64 trip = m_last - m_keyAt;
            m_tripSum += trip;
            m_tripMax = qMax(m_tripMax, trip);
            ++m_trips;
            m_keyAt = -1;
        }
    }
    Q_INVOKABLE void handled()
    {
        const qint64 spent = m_clock.elapsed() - m_changeAt;
        m_handlerSum += spent;
        m_handlerMax = qMax(m_handlerMax, spent);
    }

private slots:
    void beat()
    {
        const qint64 now = m_clock.elapsed();
        m_lateMax = qMax(m_lateMax, now - m_beatAt - 20);
        m_beatAt = now;
        if (now - m_last < 1000)
            return;
        m_beat.stop();
        if (m_changes > 3)
            qDebug("typing: %d keys, %d changes, %d characters; key to text %d ms, most %d; handler %d ms, most %d; "
                   "between changes most %d ms; UI late most %d ms",
                   m_keys, m_changes, m_length, m_trips ? int(m_tripSum / m_trips) : -1, int(m_tripMax),
                   int(m_handlerSum / m_changes), int(m_handlerMax), int(m_gapMax), int(m_lateMax));
        clear();
    }

private:
    void touch()
    {
        m_last = m_clock.elapsed();
        if (!m_beat.isActive()) {
            m_beatAt = m_last;
            m_beat.start();
        }
    }
    void clear()
    {
        m_keys = m_changes = m_trips = m_length = 0;
        m_tripSum = m_tripMax = m_handlerSum = m_handlerMax = m_gapMax = m_lateMax = 0;
        m_last = m_changeAt = m_beatAt = 0;
        m_keyAt = -1;
    }

    QElapsedTimer m_clock;
    QTimer m_beat;
    int m_keys, m_changes, m_trips, m_length;
    qint64 m_tripSum, m_tripMax, m_handlerSum, m_handlerMax, m_gapMax, m_lateMax;
    qint64 m_last, m_changeAt, m_beatAt, m_keyAt;
};

#endif /* TYPINGPROBE_H */
