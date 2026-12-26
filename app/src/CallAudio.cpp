#include "CallAudio.h"

#include "CallPlayout.h"
#include "EngineLink.h"
#include "LinkIo.h"

#include <audio/audio_manager_device.h>
#include <audio/audio_manager_routing.h>
#include <sys/asoundlib.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <QDebug>
#include <QElapsedTimer>
#include <QMetaObject>

// AUDIO_TYPE_VOICE routes to the earpiece and the voice microphone path; AUDIO_TYPE_VIDEO_CHAT is
// the alternative if the loudspeaker echoes.
static const audio_manager_audio_type_t CallAudioType = AUDIO_TYPE_VOICE;

// The audio link's frame: 960 samples of 16 kHz mono s16le, 60 ms.
static const int FrameBytes = 1920;
static const int SampleRate = 16000;
// The device grants its own fragment size (1024 bytes on the Q10); block mode reads and writes a
// granted fragment at a time. Up to 8 queued (256 ms) absorb a burst of late packets.
static const int FragAsk = 1024;
static const int FragsMax = 8;
// More than this waiting and the oldest go, so the delay can't grow through a call.
static const int Keep = 6 * FrameBytes;
// A PCM that fails this many reads/writes in a row, or won't start again, is closed and opened anew, this many times a call.
static const int MaxErrors = 50;
static const int MaxReopens = 20;
static const int ReopenMs = 200;
static const int BytesPerMs = SampleRate * 2 / 1000;
// Both audio threads run above the rest of us (10) in a video call that leaves the processor little time. The system gives an app
// 19 at most, whatever it asks for (Passport, 2026-12-24); the voice driver's own thread is at 23, the camera service at 24.
static const int AudioPriority = 19;

CallAudio::CallAudio(EngineLink *engine, QObject *parent)
    : QObject(parent)
    , m_engine(engine)
    , m_play(this, false)
    , m_cap(this, true)
    , m_fd(-1)
    , m_capHandle(0)
    , m_playHandle(0)
    , m_muted(false)
    , m_out(Earpiece)
    , m_btThere(false)
    , m_running(false)
{
    m_btWatch.setInterval(1000);
    connect(&m_btWatch, SIGNAL(timeout()), this, SLOT(watchBluetooth()));
}

CallAudio::~CallAudio()
{
    stop();
}

void CallAudio::Worker::run()
{
    sched_param p;
    memset(&p, 0, sizeof p);
    p.sched_priority = AudioPriority;
    const int rc = pthread_setschedparam(pthread_self(), SCHED_RR, &p);
    int policy = 0;
    pthread_getschedparam(pthread_self(), &policy, &p);
    qDebug("call audio: %s thread at priority %d%s", m_capture ? "capture" : "playback", p.sched_priority, rc ? " (refused)" : "");
    if (m_capture)
        m_owner->captureLoop();
    else
        m_owner->session();
}

void CallAudio::setMuted(bool on)
{
    if (m_muted == on)
        return;
    m_muted = on;
    emit mutedChanged();
}

void CallAudio::setSpeaker(bool on)
{
    if (speaker() != on)
        setOut(on ? Speaker : Earpiece, m_btThere);
}

void CallAudio::setBluetooth(bool on)
{
    if (bluetooth() != on && (m_btThere || !on))
        setOut(on ? Bluetooth : Earpiece, m_btThere);
}

static bool connected(audio_manager_device_t device)
{
    bool on = false;
    return audio_manager_is_device_connected(device, &on) == 0 && on;
}

void CallAudio::defaultRoute(bool video)
{
    const bool there = connected(AUDIO_DEVICE_BT_SCO);
    setOut(there ? Bluetooth : video ? Speaker : Earpiece, there);
}

void CallAudio::watchBluetooth()
{
    const bool there = connected(AUDIO_DEVICE_BT_SCO);
    if (there != m_btThere)
        setOut(there ? Bluetooth : bluetooth() ? Earpiece : m_out, there);
}

void CallAudio::setOut(Out out, bool btThere)
{
    if (out == m_out && btThere == m_btThere)
        return;
    {
        QMutexLocker lock(&m_route);
        m_out = out;
        m_btThere = btThere;
        applyRoute(m_capHandle);
        applyRoute(m_playHandle);
    }
    emit routeChanged();
}

// Call with m_route held. Without Bluetooth, voice defaults to the handset (or a wired headset) and the loudspeaker is a preference on
// top. With it the system's default would be Bluetooth, so the other routes are named, the microphone too.
// ponytail: a wired headset plugged in while Bluetooth is connected is taken at the next change of route only.
void CallAudio::applyRoute(unsigned int handle)
{
    if (!handle)
        return;
    audio_manager_device_t out = m_out == Speaker ? AUDIO_DEVICE_SPEAKER : AUDIO_DEVICE_DEFAULT;
    audio_manager_device_t in = AUDIO_DEVICE_DEFAULT;
    if (m_out == Bluetooth) {
        out = in = AUDIO_DEVICE_BT_SCO;
    } else if (m_btThere) {
        in = connected(AUDIO_DEVICE_HEADSET) ? AUDIO_DEVICE_HEADSET : AUDIO_DEVICE_HANDSET;
        if (m_out == Earpiece)
            out = connected(AUDIO_DEVICE_HEADPHONE) ? AUDIO_DEVICE_HEADPHONE : in;
    }
    int rc = audio_manager_set_handle_type(handle, CallAudioType, out, in);
    if (rc != 0 && in != AUDIO_DEVICE_DEFAULT) {
        qWarning("call audio: microphone route %d refused, rc %d; the system's instead", int(in), rc);
        rc = audio_manager_set_handle_type(handle, CallAudioType, out, AUDIO_DEVICE_DEFAULT);
    }
    if (rc != 0)
        qWarning("call audio: route %d failed, rc %d", int(out), rc);
    else
        qDebug("call audio: route out %d, in %d, Bluetooth %s", int(out), int(in), m_btThere ? "connected" : "not connected");
}

void CallAudio::setRunning(bool on)
{
    if (m_running == on)
        return;
    m_running = on;
    emit runningChanged();
}

void CallAudio::start(const QString &callId)
{
    stop();
    signal(SIGPIPE, SIG_IGN); // a send to a closed link must fail, not kill the app
    m_callId = callId;
    m_stopping = 0;
    m_play.start();
    watchBluetooth();
    m_btWatch.start();
}

void CallAudio::stop()
{
    m_btWatch.stop();
    m_stopping = 1;
    // The socket's shutdown wakes whichever thread waits on it; the PCM calls return within a frame.
    {
        QMutexLocker lock(&m_fdLock);
        if (m_fd >= 0)
            ::shutdown(m_fd, SHUT_RDWR);
    }
    m_play.wait(); // session() joins the capture thread itself
    m_cap.wait();
    setRunning(false);
}

void CallAudio::closeLink()
{
    QMutexLocker lock(&m_fdLock);
    if (m_fd >= 0)
        ::close(m_fd);
    m_fd = -1;
}

// m_fd is set before connecting so stop() can shut it down while we wait (the reply also times out in 3 s).
bool CallAudio::openLink()
{
    const int port = m_engine->port();
    if (port <= 0) {
        qWarning("call audio: the engine's port is unknown");
        return false;
    }
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        qWarning("call audio: socket failed, errno %d", errno);
        return false;
    }
    {
        QMutexLocker lock(&m_fdLock);
        m_fd = fd;
    }
    if (m_stopping)
        return false;
    if (!LinkIo::connectLoopback(fd, port)) {
        qWarning("call audio: connect failed, errno %d", errno);
        return false;
    }
    return LinkIo::hello(fd, m_engine->token(), "a", "audio", m_callId, "call audio");
}

bool CallAudio::openPcm(bool capture, void **pcm, unsigned int *handle, int *frag)
{
    const char *dir = capture ? "capture" : "playback";
    // "voice" is the voice path (/dev/snd/voicec, voicep); "pcmPreferred", the default device, is the
    // fallback in case the voice path refuses an app.
    char names[2][16] = { "voice", "pcmPreferred" };
    snd_pcm_t *h = 0;
    unsigned int am = 0;
    int rc = -1;
    for (int i = 0; i < 2 && rc != 0; i++) {
        rc = audio_manager_snd_pcm_open_name(CallAudioType, &h, &am, names[i],
                                             capture ? SND_PCM_OPEN_CAPTURE : SND_PCM_OPEN_PLAYBACK);
        if (rc != 0)
            qWarning("call audio: %s open of %s failed, rc %d", dir, names[i], rc);
        else
            qDebug("call audio: %s opened %s", dir, names[i]);
    }
    if (rc != 0)
        return false;
    const int channel = capture ? SND_PCM_CHANNEL_CAPTURE : SND_PCM_CHANNEL_PLAYBACK;
    snd_pcm_channel_params_t params;
    memset(&params, 0, sizeof params);
    params.channel = channel;
    params.mode = SND_PCM_MODE_BLOCK;
    params.start_mode = SND_PCM_START_DATA; // playback starts at the first write
    params.stop_mode = SND_PCM_STOP_STOP;   // an underrun stops it; session() prepares it again
    params.format.interleave = 1;
    params.format.format = SND_PCM_SFMT_S16_LE;
    params.format.rate = SampleRate;
    params.format.voices = 1;
    params.buf.block.frag_size = FragAsk;
    params.buf.block.frags_min = 1;
    params.buf.block.frags_max = FragsMax;
    rc = snd_pcm_plugin_params(h, &params);
    if (rc != 0) {
        qWarning("call audio: %s params failed, rc %d, why %u", dir, rc, params.why_failed);
    } else {
        snd_pcm_channel_setup_t setup;
        memset(&setup, 0, sizeof setup);
        setup.channel = channel;
        rc = snd_pcm_plugin_setup(h, &setup);
        if (rc != 0)
            qWarning("call audio: %s setup failed, rc %d", dir, rc);
        else
            qDebug("call audio: %s open, %d Hz, %d voice, fragment %d bytes x %d", dir, setup.format.rate,
                   setup.format.voices, setup.buf.block.frag_size, setup.buf.block.frags);
        *frag = rc == 0 && setup.buf.block.frag_size > 0 ? setup.buf.block.frag_size : FragAsk;
    }
    if (rc == 0) {
        rc = snd_pcm_plugin_prepare(h, channel);
        if (rc != 0)
            qWarning("call audio: %s prepare failed, rc %d", dir, rc);
    }
    if (rc != 0) {
        snd_pcm_close(h);
        audio_manager_free_handle(am);
        return false;
    }
    {
        QMutexLocker lock(&m_route);
        *pcm = h;
        *handle = am;
        applyRoute(am);
    }
    return true;
}

void CallAudio::closePcm(bool capture, void **pcm, unsigned int *handle)
{
    Q_UNUSED(capture);
    QMutexLocker lock(&m_route); // setSpeaker() never sees a handle that's being freed
    if (*pcm)
        snd_pcm_close(static_cast<snd_pcm_t *>(*pcm));
    if (*handle)
        audio_manager_free_handle(*handle);
    *pcm = 0;
    *handle = 0;
}

// Restarts a channel stopped by underrun, overrun or device change; *what gets SND_PCM_STATUS_* for the log.
static bool recover(snd_pcm_t *pcm, int channel, int *what)
{
    snd_pcm_channel_status_t status;
    memset(&status, 0, sizeof status);
    status.channel = channel;
    snd_pcm_plugin_status(pcm, &status);
    *what = status.status;
    return snd_pcm_plugin_prepare(pcm, channel) == 0;
}

// The voice driver can hang under load: both directions block for 10 s and then answer EBUSY (Classic, 2026-12-24; the call was
// hung up over it). It lets go once both are closed. False: the call is over, or it was tried often enough.
bool CallAudio::reopenPcm(bool capture, void **pcm, unsigned int *handle, int *frag, int *reopens)
{
    closePcm(capture, pcm, handle);
    while (!m_stopping && (*reopens)++ < MaxReopens) {
        usleep(ReopenMs * 1000);
        qWarning("call audio: opening %s again, try %d", capture ? "capture" : "playback", *reopens);
        if (!m_stopping && openPcm(capture, pcm, handle, frag))
            return true;
    }
    return false;
}

// Waits for the link to have something to read: 1, 0 after ms without, -1 when it is gone.
static int waitReadable(int fd, int ms)
{
    pollfd p = { fd, POLLIN, 0 };
    const int n = ::poll(&p, 1, ms);
    return n < 0 && errno == EINTR ? 0 : n;
}

// Device fragments are gathered into the link's 60 ms frames; a short read keeps what it got.
void CallAudio::captureLoop()
{
    void *pcm = 0;
    int frag = FragAsk;
    // Without a microphone the call still plays the other side; the engine sends silence for us.
    if (!openPcm(true, &pcm, &m_capHandle, &frag))
        return;
    snd_pcm_t *h = static_cast<snd_pcm_t *>(pcm);
    QByteArray chunk(frag, 0), acc;
    int errors = 0, shorts = 0, overruns = 0, reopens = 0;
    while (!m_stopping) {
        const ssize_t n = snd_pcm_plugin_read(h, chunk.data(), frag);
        if (n > 0)
            acc.append(chunk.constData(), int(n));
        if (n != frag) {
            if (m_stopping)
                break;
            int what = 0;
            const bool ok = recover(h, SND_PCM_CHANNEL_CAPTURE, &what);
            if (n > 0)
                shorts++;
            else
                overruns++;
            if (errors++ == 0)
                qWarning("call audio: capture read gave %d of %d, status %d, errno %d", int(n), frag, what, errno);
            if (errors > MaxErrors || !ok) {
                if (!reopenPcm(true, &pcm, &m_capHandle, &frag, &reopens))
                    break;
                h = static_cast<snd_pcm_t *>(pcm);
                chunk.resize(frag);
                errors = 0;
            }
            continue;
        }
        errors = 0;
        while (acc.size() >= FrameBytes) {
            if (m_muted)
                memset(acc.data(), 0, FrameBytes);
            if (!LinkIo::sendAll(m_fd, acc.constData(), FrameBytes))
                goto done; // the link is gone: the playback side sees it too
            acc.remove(0, FrameBytes);
        }
    }
done:
    if (shorts || overruns)
        qDebug("call audio: capture had %d short reads and %d failed ones", shorts, overruns);
    closePcm(true, &pcm, &m_capHandle);
}

void CallAudio::session()
{
    const bool linked = openLink();
    if (!linked) {
        closeLink();
        QMetaObject::invokeMethod(this, "setRunning", Qt::QueuedConnection, Q_ARG(bool, false));
        return;
    }
    QMetaObject::invokeMethod(this, "setRunning", Qt::QueuedConnection, Q_ARG(bool, true));
    m_cap.start();
    void *pcm = 0;
    int frag = FragAsk;
    if (openPcm(false, &pcm, &m_playHandle, &frag)) {
        snd_pcm_t *h = static_cast<snd_pcm_t *>(pcm);
        char frame[FrameBytes];
        QByteArray acc;
        CallPlayout playout;
        int errors = 0, underruns = 0, dropped = 0, reopens = 0;
        QElapsedTimer clock;
        clock.start();
        while (!m_stopping) {
            const int ready = waitReadable(m_fd, playout.waitMs(clock.elapsed()));
            if (ready < 0)
                break;
            if (ready == 0) { // nothing came in time: silence, after the end of the last frame
                acc.append(QByteArray(frag - acc.size() % frag, 0));
                playout.filled();
            } else {
                if (!LinkIo::recvAll(m_fd, frame, FrameBytes)) // the engine closed it, or stop()
                    break;
                acc.append(QByteArray(playout.frame(clock.elapsed()) * BytesPerMs, 0));
                acc.append(frame, FrameBytes);
                if (acc.size() > Keep) {
                    dropped += acc.size() - CallPlayout::Lead * BytesPerMs;
                    acc.remove(0, acc.size() - CallPlayout::Lead * BytesPerMs);
                }
            }
            while (acc.size() >= frag && !m_stopping) {
                const ssize_t n = snd_pcm_plugin_write(h, acc.constData(), frag);
                if (n == frag) {
                    acc.remove(0, frag);
                    playout.wrote(clock.elapsed(), frag / BytesPerMs);
                    errors = 0;
                    continue;
                }
                // Ran dry or the device changed: start again at once, keeping what hasn't played.
                int what = 0;
                const int err = errno;
                const bool ok = recover(h, SND_PCM_CHANNEL_PLAYBACK, &what);
                underruns++;
                playout.dried(clock.elapsed());
                if (errors++ == 0)
                    qWarning("call audio: playback write gave %d of %d, status %d, errno %d", int(n), frag, what, err);
                if (errors > MaxErrors || !ok) {
                    if (!reopenPcm(false, &pcm, &m_playHandle, &frag, &reopens))
                        goto done;
                    h = static_cast<snd_pcm_t *>(pcm);
                    acc.clear(); // seconds old by now
                    errors = 0;
                } else if (errors > 1) {
                    usleep(20 * 1000);
                }
            }
        }
done:
        qDebug("call audio: playback ran dry %d times, %d holes in speech, lead up to %d ms; %d bytes dropped to keep the delay down",
               underruns, playout.holes(), playout.leadTop(), dropped);
    }
    m_stopping = 1;
    ::shutdown(m_fd, SHUT_RDWR); // wakes the capture thread's send/read
    m_cap.wait();
    closePcm(false, &pcm, &m_playHandle);
    closeLink();
    QMetaObject::invokeMethod(this, "setRunning", Qt::QueuedConnection, Q_ARG(bool, false));
}
