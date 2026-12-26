#ifndef CALLAUDIO_H
#define CALLAUDIO_H

#include <QAtomicInt>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThread>
#include <QTimer>

class EngineLink;

// Mic and speaker live in the UI process, the codec in the engine: two threads move raw PCM (16 kHz
// mono s16le, 60 ms frames of 1920 bytes) between a second loopback link and libasound.
// Only stop() blocks the UI thread, for at most about one frame.
class CallAudio : public QObject
{
    Q_OBJECT
    // While true the microphone's frames are still sent, as zeros.
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)
    // Where the call plays: the loudspeaker, a Bluetooth headset, or with both off the earpiece (a wired headset when one is in).
    Q_PROPERTY(bool speaker READ speaker WRITE setSpeaker NOTIFY routeChanged)
    Q_PROPERTY(bool bluetooth READ bluetooth WRITE setBluetooth NOTIFY routeChanged)
    // A Bluetooth headset or car that takes calls is connected.
    Q_PROPERTY(bool bluetoothThere READ bluetoothThere NOTIFY routeChanged)
    // True from the engine's hello reply until both threads have ended.
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString callId READ callId NOTIFY runningChanged)
public:
    explicit CallAudio(EngineLink *engine, QObject *parent = 0);
    ~CallAudio();

    bool muted() const { return m_muted; }
    bool speaker() const { return m_out == Speaker; }
    bool bluetooth() const { return m_out == Bluetooth; }
    bool bluetoothThere() const { return m_btThere; }
    bool running() const { return m_running; }
    QString callId() const { return m_running ? m_callId : QString(); }
    void setMuted(bool on);
    void setSpeaker(bool on);
    void setBluetooth(bool on);

    // A new call's: Bluetooth when connected, else the loudspeaker for video and the earpiece for voice.
    Q_INVOKABLE void defaultRoute(bool video);

    // Replaces any earlier audio; returns at once, the link and the devices open on the thread.
    Q_INVOKABLE void start(const QString &callId);
    // Safe to call twice, and when nothing runs.
    Q_INVOKABLE void stop();

signals:
    void mutedChanged();
    void routeChanged();
    void runningChanged();

private slots:
    void setRunning(bool on);
    // Each second of a call: one that connects takes the call, one that goes gives it to the earpiece.
    void watchBluetooth();

private:
    enum Out { Earpiece, Speaker, Bluetooth };
    class Worker : public QThread
    {
    public:
        Worker(CallAudio *owner, bool capture) : m_owner(owner), m_capture(capture) {}
    protected:
        void run();
    private:
        CallAudio *m_owner;
        bool m_capture;
    };
    friend class Worker;

    void session();       // the playback thread: connects, then plays; ends the capture thread too
    void captureLoop();
    bool openLink();
    void closeLink();
    // Logs why on failure; *frag gets the granted fragment size in bytes.
    bool openPcm(bool capture, void **pcm, unsigned int *handle, int *frag);
    void closePcm(bool capture, void **pcm, unsigned int *handle);
    bool reopenPcm(bool capture, void **pcm, unsigned int *handle, int *frag, int *reopens);
    void setOut(Out out, bool btThere);
    void applyRoute(unsigned int handle);

    EngineLink *m_engine;
    Worker m_play;
    Worker m_cap;
    QString m_callId;
    int m_fd;                 // the audio link; -1 when none
    QAtomicInt m_stopping;
    QMutex m_fdLock;          // so stop()'s shutdown never meets a closed, reused descriptor
    QMutex m_route;           // guards the handles and the route below against setOut() on the UI thread
    unsigned int m_capHandle;
    unsigned int m_playHandle;
    bool m_muted;
    Out m_out;
    bool m_btThere;
    QTimer m_btWatch;
    bool m_running;
};

#endif
