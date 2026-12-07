#ifndef PROXIMITY_H
#define PROXIMITY_H

#include <bb/AbstractBpsEventHandler>
#include <QObject>
#include <QSet>

// At the ear the call screen goes black and takes no touch. Holders are counted; while held the screen
// also stays awake, as an idle lock would minimise the app and drop the audio. UI thread, where BPS delivers.
class Proximity : public QObject, public bb::AbstractBpsEventHandler
{
    Q_OBJECT
    // True while an object is close to the sensor; false when released or the sensor is far.
    Q_PROPERTY(bool near READ isNear NOTIFY nearChanged)
public:
    explicit Proximity(QObject *parent = 0);
    ~Proximity();

    bool isNear() const { return m_near; }
    // A holder destroyed while holding is released by itself: Cascades QML has no Component.onDestruction.
    // Twice by one holder counts once. No default argument: moc's per-arity clones are a Qt 4 trap.
    Q_INVOKABLE void acquire(QObject *holder);
    Q_INVOKABLE void release(QObject *holder);
    // An audio_manager handle routed to the handset, kept for the app's run, for a MediaPlayer's
    // audioManagerHandle; 0 if audio_manager refused.
    Q_INVOKABLE unsigned int earHandle();

    void event(bps_event_t *event);

signals:
    void nearChanged();

private slots:
    void holderGone(QObject *holder);

private:
    void setNear(bool on);
    void drop();

    int m_users;
    QSet<QObject *> m_holders;
    bool m_near;
    unsigned int m_ear;
};

#endif
