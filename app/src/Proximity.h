#ifndef PROXIMITY_H
#define PROXIMITY_H

#include <bb/AbstractBpsEventHandler>
#include <QObject>
#include <QSet>

// At the ear the call screen goes black and takes no touch. Holders are counted; while held the screen
// also stays awake, as an idle lock would minimise the app and drop the audio. UI thread, where BPS delivers.
// The black cover the pages draw at the ear blocks touches inside the page only. guard() turns on the system's Screen Input
// Guard, which switches the display and the touchscreen off when a face is near, and not when the phone lies face up. The
// cover stays for when the guard doesn't act.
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
    // The Screen Input Guard, on while any holder asks: a page asks while the ear is where its sound goes (a voice note
    // playing, a call not on the speaker, Settings' ear sensor on). A destroyed holder stops asking.
    Q_INVOKABLE void guard(QObject *holder, bool on);
    // An audio_manager handle routed to the handset, for a MediaPlayer's audioManagerHandle at the ear; 0 if audio_manager
    // refused. While it exists the phone's sound goes to the handset: dropEar() frees it once the player is back on its own.
    Q_INVOKABLE unsigned int earHandle();
    Q_INVOKABLE void dropEar();

    void event(bps_event_t *event);

signals:
    void nearChanged();

private slots:
    void holderGone(QObject *holder);
    void guardGone(QObject *holder);

private:
    void setNear(bool on);
    void drop();

    int m_users;
    QSet<QObject *> m_holders;
    QSet<QObject *> m_guards;
    bool m_near; // the sensor reads close, or the Screen Input Guard says a face is at the screen
    bool m_sensorNear;
    bool m_guardNear;
    unsigned int m_ear;
};

#endif
