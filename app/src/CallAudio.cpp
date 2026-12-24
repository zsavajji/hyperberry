#include "CallAudio.h"

#include "EngineLink.h"
#include "LinkIo.h"

#include <audio/audio_manager_device.h>
#include <audio/audio_manager_routing.h>
#include <sys/asoundlib.h>
#include <errno.h>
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
// Playback starts, and starts again after it ran dry, with this much silence ahead of the first frame (120 ms): what a
// packet may then be late by. Waiting for two frames instead left nothing in a video call, whose packets carry two or
// three frames each: a hole at the start of every spurt of speech.
static const int Lead = 2 * FrameBytes;
// A hole in speech adds a frame to the lead, up to 240 ms; CalmMs without one takes a frame off again.
static const int LeadMost = 4 * FrameBytes;
static const int CalmMs = 10000;
// More than this waiting and the oldest go, so the delay can't grow through a call.
static const int Keep = 6 * FrameBytes;
// Dry with the last frame this recent, it was a hole in speech; longer, the peer was silent and sent nothing.
static const int HoleMs = 400;
// A PCM that fails this many reads/writes in a row is given up on, ending that side's audio.
static const int MaxErrors = 50;

CallAudio::CallAudio(EngineLink *engine, QObject *parent)
    : QObject(parent)
    , m_engine(engine)
    , m_play(this, false)
    , m_cap(this, true)
    , m_fd(-1)
    , m_capHandle(0)
    , m_playHandle(0)
    , m_muted(false)
    , m_speaker(false)
    , m_running(false)
{
}

CallAudio::~CallAudio()
{
    stop();
}

void CallAudio::Worker::run()
{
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
    if (m_speaker == on)
        return;
    m_speaker = on;
    {
        QMutexLocker lock(&m_route);
        applyRoute(m_capHandle);
        applyRoute(m_playHandle);
    }
    emit speakerChanged();
}

// Call with m_route held. Voice defaults to the handset; the loudspeaker is a preference on top.
void CallAudio::applyRoute(unsigned int handle)
{
    if (!handle)
        return;
    const int rc = audio_manager_set_handle_type(handle, CallAudioType,
                                                 m_speaker ? AUDIO_DEVICE_SPEAKER : AUDIO_DEVICE_DEFAULT,
                                                 AUDIO_DEVICE_DEFAULT);
    if (rc != 0)
        qWarning("call audio: route failed, rc %d", rc);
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
}

void CallAudio::stop()
{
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
    params.start_mode = SND_PCM_START_DATA; // playback starts at the first write, after we've two frames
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
    int errors = 0, shorts = 0, overruns = 0;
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
            if (errors > MaxErrors || !ok)
                break;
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
        bool primed = false;
        int errors = 0, underruns = 0, holes = 0, dropped = 0;
        int lead = Lead, leadTop = Lead;
        QElapsedTimer last, calm; // since the frame before this one; since the last hole or change of lead
        last.start();
        calm.start();
        while (!m_stopping && LinkIo::recvAll(m_fd, frame, FrameBytes)) { // false: the engine closed it, or stop()
            const qint64 waited = last.restart();
            acc.append(frame, FrameBytes);
            if (acc.size() > Keep) {
                dropped += acc.size() - Lead;
                acc.remove(0, acc.size() - Lead);
            }
            if (!primed)
                acc.prepend(QByteArray(lead, 0));
            primed = true;
            while (acc.size() >= frag && !m_stopping) {
                const ssize_t n = snd_pcm_plugin_write(h, acc.constData(), frag);
                if (n == frag) {
                    acc.remove(0, frag);
                    errors = 0;
                    continue;
                }
                // Ran dry or the device changed: start again at once, keeping what hasn't played.
                int what = 0;
                const bool ok = recover(h, SND_PCM_CHANNEL_PLAYBACK, &what);
                underruns++;
                if (errors++ == 0)
                    qWarning("call audio: playback write gave %d of %d, status %d, errno %d", int(n), frag, what, errno);
                if (errors > MaxErrors || !ok)
                    goto done;
                if (errors > 1) { // not just dry: try again with the next frame
                    primed = false;
                    break;
                }
                if (waited < HoleMs) {
                    holes++;
                    lead = qMin(lead + FrameBytes, LeadMost);
                    leadTop = qMax(leadTop, lead);
                    calm.restart();
                } else if (lead > Lead && calm.elapsed() > CalmMs) {
                    lead -= FrameBytes;
                    calm.restart();
                }
                acc.prepend(QByteArray(lead, 0));
            }
        }
done:
        qDebug("call audio: playback ran dry %d times, %d of them in speech, lead up to %d ms; %d bytes dropped to keep the delay down",
               underruns, holes, leadTop / 32, dropped);
    }
    m_stopping = 1;
    ::shutdown(m_fd, SHUT_RDWR); // wakes the capture thread's send/read
    m_cap.wait();
    closePcm(false, &pcm, &m_playHandle);
    closeLink();
    QMetaObject::invokeMethod(this, "setRunning", Qt::QueuedConnection, Q_ARG(bool, false));
}
