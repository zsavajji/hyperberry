#include "CallVideo.h"

#include "EngineLink.h"
#include "LinkIo.h"

#include <bb/cascades/Application>
#include <bb/cascades/Window>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <time.h>
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QEvent>
#include <QMetaObject>
#include <QMutexLocker>

// The decoder's and window's size; the decoder follows the peer's size by itself, but a size or frame
// rate it isn't told right costs a 270 ms output reconfiguration.
static const int Width = 640, Height = 480;
static const int Fps = 15;               // the peer's, for the decoder
// 15 fps at the low step, where 30 would halve each frame's bits; the camera lists 30 down to 5.
static const int CameraFps = 30, LowStepFps = 15;
// Our IDR interval, also the longest a lost frame shows when the peer doesn't ask for one; at
// 128 kbit/s an IDR every 2 s takes most of the budget.
static const int KeyframeSeconds = 4;
static const int MaxUnit = 256 * 1024;  // sizes the decoder's input buffers: a 640x480 IDR is a few tens of KB

static const int PollMs = 20;           // how often the camera thread looks at what is wanted
static const int RetryMs = 3000;        // a camera that would not open is not tried again sooner
static const int TickMs = 500;          // picture size check

// Our camera follows the peer's allowance (WhatsApp's RTCP PRST, about every 5 s) in steps of size.
// floorBps: below it for StepDownMs, go down a step. enterBps: needed for StepUpMs to come up into this
// step from the one below. capBps: the most the camera is set to at this step.
struct Step
{
    int width, height;
    int capBps, floorBps, enterBps;
};
static const Step Steps[] = {
    { 1280, 720, 1000000, 700000, 850000 },
    { 640, 480, 450000, 250000, 400000 }, // at 600000 the peer lost 12 to 14 % of our voice packets, up to 300000 1 to 5 % (three calls, 2026-12-24)
    { 320, 240, 300000, 0, 0 },
};
static const int StepCount = 3;
static const int PortraitWidth = 352, PortraitHeight = 640; // the camera's own 9:16 size
// The smallest first, up when the peer allows it: at 640x480 the first 15 s of two calls lost 20 and more of our voice packets,
// next to none once at 320x240 (Classic, 2026-12-22).
static const int StartStep = 2;
static const int StepDownMs = 2000;     // the allowance below the floor this long
// Android's allowance starts low and ramps up about 35 % every 5 s, so no step down in the first
// WarmupMs after the call's first allowance (the bit rate follows it all the same).
static const int WarmupMs = 10000;
static const int StepUpMs = 4000;       // the allowance at the entry this long
static const int StepHoldMs = 8000;     // between two changes of size; the first change after a start isn't held
static const int MinBitrate = 100000;
// Until the first allowance, about 7 s in: what Android's first one was. 400 kbit/s, 2/3 of the step's cap, lost packets of
// the video and, it seems, of the voice beside it (Classic, 2026-12-22).
static const int StartBitrate = 160000;
static const int KeyframeEveryMs = 1000; // the peer asks again until one arrives: 22 IDRs in 10 s, each a burst
static const int RateEveryMs = 2000;    // the camera's bit rate is changed at most this often,
static const int RatePercent = 15;      // and only when the allowance moved it this much
// The camera starts a size at CameraFps and drops to LowStepFps, for the rest of the call, once the phone has had less than
// IdleLeast % of its cores idle for LoadTimes looks in a row. On the Classic 640x480@30 left 13 to 17 %, kernel included, against
// ~45 % at 320x240@15, and the voice driver ran late (2026-12-24). Its clock is at full speed from ~70 % busy, so the share is real.
// 12 % for 4 s, while the phone checked its mail, did no harm in a later call: 20 % twice was too eager.
static const int LoadMs = 2000, LoadTimes = 3, IdleLeast = 10;
static const int SummaryTicks = 20;     // one `call video:` line per 10 s

CallVideo::CallVideo(EngineLink *engine, QObject *parent)
    : QObject(parent)
    , m_engine(engine)
    , m_encoder(this)
    , m_reader(this, false)
    , m_camera(this, true)
    , m_timer(this)
    , m_fd(-1)
    , m_running(false)
    , m_wide(false)
    , m_cropped(false)
    , m_picW(0)
    , m_picH(0)
    , m_tileMask(0)
    , m_ticks(0)
{
    m_front = 1;
    m_quality = 1;
    m_target = 0;
    m_step = StartStep;
    m_cameraBps = 0;
    m_crop = 0;
    m_timer.setInterval(TickMs);
    connect(&m_timer, SIGNAL(timeout()), SLOT(tick()));
}

CallVideo::~CallVideo()
{
    stop();
}

void CallVideo::Worker::run()
{
    if (m_camera)
        m_owner->cameraLoop();
    else
        m_owner->readLoop();
}

void CallVideo::setSending(bool on)
{
    if (sending() == on)
        return;
    m_sending = on ? 1 : 0;
    emit sendingChanged();
}

void CallVideo::setFront(bool on)
{
    if (front() == on)
        return;
    m_front = on ? 1 : 0;
    emit frontChanged();
}

void CallVideo::setQuality(int quality)
{
    m_quality = qBound(0, quality, 2);
}

// Queued from the camera thread at each camera start: the self-view's shape is the running step's, not the setting's.
void CallVideo::setWide(bool on)
{
    if (m_wide == on)
        return;
    m_wide = on;
    emit wideChanged();
}

void CallVideo::setCrop(bool on)
{
    m_crop = on ? 1 : 0;
    if (m_cropped == on)
        return;
    m_cropped = on;
    emit croppedChanged();
}

void CallVideo::setRunning(bool on)
{
    if (m_running == on)
        return;
    m_running = on;
    if (on) {
        m_ticks = 0;
        m_recordsIn = 0;
        for (int i = 0; i < Tiles; i++)
            m_tile[i].refused = 0;
        m_timer.start();
    } else {
        m_timer.stop();
    }
    emit runningChanged();
}

void CallVideo::start(const QString &callId, const QStringList &remoteWindowIds, const QString &viewfinderWindowId)
{
    stop();
    signal(SIGPIPE, SIG_IGN); // a send to a closed link must fail, not kill the app
    const bb::cascades::Window *main = bb::cascades::Application::instance()->mainWindow();
    // Without tile 0's window there is no video; another tile without a window drops its records.
    for (int i = 0; i < Tiles; i++) {
        Tile &t = m_tile[i];
        t.state = Tile::Idle;
        t.hasWindow = main && i < remoteWindowIds.size() && t.window.create(remoteWindowIds.at(i), Width, Height, false, false);
        if (!t.hasWindow && i > 0)
            qWarning("call video: the window for tile %d could not be made", i);
    }
    if (!m_tile[0].hasWindow) {
        qWarning("call video: the window for the peer's picture could not be made");
        stop(); // the windows of the other tiles
        return;
    }
    m_group = main->groupId().toUtf8();
    m_viewfinderId = viewfinderWindowId.toUtf8();
    m_callId = callId;
    m_stopping = 0;
    m_linked = 0;
    m_keyframeWanted = 0;
    m_target = 0; // none yet in this call
    setWide(false); // a call's camera starts at 640x480 or 320x240, never 16:9
    m_reader.start();
    m_camera.start();
}

void CallVideo::stop()
{
    m_stopping = 1;
    // The socket's shutdown wakes the reader, or a send in the encoder's callback.
    {
        QMutexLocker lock(&m_fdLock);
        if (m_fd >= 0)
            ::shutdown(m_fd, SHUT_RDWR);
    }
    m_reader.wait();  // it closes the link and the decoders before it ends
    m_camera.wait();  // and this one the camera
    for (int i = 0; i < Tiles; i++) {
        m_tile[i].decoder.close();
        m_tile[i].window.destroy();
        m_tile[i].hasWindow = false;
    }
    // What the threads queued before they ended: a stale "running" must not arrive after this.
    QCoreApplication::removePostedEvents(this, QEvent::MetaCall);
    setRunning(false);
    if (m_picW || m_picH || m_tileMask) {
        m_picW = m_picH = m_tileMask = 0;
        emit pictureChanged();
    }
}

void CallVideo::logWindows(const QString &why)
{
    for (int i = 0; i < Tiles; i++) {
        if (m_tile[i].hasWindow)
            m_tile[i].window.logPosition(qPrintable(QString("tile %1, %2").arg(i).arg(why)));
    }
}

void CallVideo::setTileViewSize(int tile, int w, int h)
{
    if (tile >= 0 && tile < Tiles)
        m_tile[tile].window.setViewSize(w, h);
}

void CallVideo::tick()
{
    int w = 0, h = 0, mask = 0;
    for (int i = 0; i < Tiles; i++) {
        int tw = 0, th = 0;
        m_tile[i].window.pictureSize(&tw, &th);
        if (tw > 0)
            mask |= 1 << i;
        if (i == 0) {
            w = tw;
            h = th;
        }
    }
    if (w != m_picW || h != m_picH || mask != m_tileMask) {
        m_picW = w;
        m_picH = h;
        m_tileMask = mask;
        emit pictureChanged();
    }
    if (++m_ticks % SummaryTicks == 0)
        summarize();
}

// One line per open decoder; tile 0's always.
void CallVideo::summarize()
{
    CameraEncoder::Stats e;
    memset(&e, 0, sizeof e);
    if (m_encoder.isRunning())
        e = m_encoder.stats();
    for (int i = 0; i < Tiles; i++) {
        VideoDecoder &decoder = m_tile[i].decoder;
        if (i > 0 && !decoder.isOpen())
            continue;
        VideoDecoder::Stats d;
        memset(&d, 0, sizeof d);
        if (decoder.isOpen()) {
            d = decoder.stats();
            decoder.resetStats();
        }
        qDebug("call video: encoder %.1f fps %.0f kbit/s %d keyframes (step %d, target %d kbit/s, camera set %d kbit/s) "
               "| link in %d records | tile %d decoder in %d out %d "
               "(%d refused), latency mean %.1f max %.1f ms | cpu %.0f%% of a core (whole process)",
               e.wallMs > 0 ? e.frames * 1000.0 / e.wallMs : 0, e.wallMs > 0 ? e.bytes * 8 / e.wallMs : 0, e.keyframes,
               int(m_step), int(m_target) / 1000, int(m_cameraBps) / 1000, int(m_recordsIn), i, d.framesIn, d.framesOut,
               int(m_tile[i].refused), d.latencyMeanMs, d.latencyMaxMs,
               d.wallMs > 0 ? 100 * d.cpuMs / d.wallMs : 0);
        m_tile[i].refused = 0;
    }
    if (m_encoder.isRunning())
        m_encoder.resetStats();
    m_recordsIn = 0;
}

// Reader thread. midStream asks the engine for the tile's next keyframe (flags' high byte = the tile, no payload).
bool CallVideo::openTile(int tile, bool midStream)
{
    Tile &t = m_tile[tile];
    if (!t.decoder.open(Width, Height, Fps, MaxUnit)) {
        qWarning("call video: the hardware decoder did not open for tile %d; no picture from there", tile);
        t.state = Tile::Dropped;
        return false;
    }
    t.state = Tile::Decoding;
    if (midStream)
        sendRecord(2, 0, tile << 8, 0, QByteArray());
    return true;
}

static int bitrateFor(int step, int target)
{
    const int cap = Steps[step].capBps;
    if (target <= 0)
        return StartBitrate;
    return qMax(MinBitrate, qMin(target, cap));
}

static int widthFor(int step, bool crop) { return crop ? PortraitWidth : Steps[step].width; }
static int heightFor(int step, bool crop) { return crop ? PortraitHeight : Steps[step].height; }
static int fpsFor(int step, bool slow) { return slow || step == StepCount - 1 ? LowStepFps : CameraFps; }

// How long the cores have been idle since the phone started, all together, in ms: procnto's first threads, one a core. -1: not told.
static double idleMs()
{
    double ms = 0;
    for (int i = 1; i <= _syspage_ptr->num_cpu; i++) {
        timespec t;
        if (clock_gettime(ClockId(1, i), &t) != 0)
            return -1;
        ms += t.tv_sec * 1e3 + t.tv_nsec / 1e6;
    }
    return ms;
}

// Opening the camera takes seconds, so it runs here, not on the UI thread; the encoder's callbacks come
// on the camera library's own thread. A step that changes the size restarts the camera.
void CallVideo::cameraLoop()
{
    QElapsedTimer clock;
    clock.start();
    bool front = true;
    bool crop = false;                  // the crop the running camera was started with
    int step = qMax(StartStep, int(m_quality)); // the step the camera runs at, or ran at last
    int runW = 0, runH = 0, runFps = 0; // of the last start; 0 before the first
    int cameraBps = 0;
    bool midEncodeRefused = false;      // the phone won't take a bit rate while encoding: not tried again this call
    qint64 lowSince = -1, highSince = -1; // since when the allowance is below the floor / at the entry; -1: it isn't
    qint64 firstTargetAt = -1;
    qint64 changedAt = -StepHoldMs, rateAt = 0, keyframeAt = -KeyframeEveryMs;
    bool slow = false;                  // the phone was too busy for CameraFps: LowStepFps for the rest of this call
    qint64 loadAt = -1;                 // the last look at the idle time; -1: none since the camera started
    double idleAt = 0;
    int busyTimes = 0, looks = 0;
    int cooldown = 0; // polls left before another try after a failure
    while (!m_stopping) {
        const qint64 now = clock.elapsed();
        const bool want = m_sending && m_linked;
        const bool wantFront = m_front;
        const bool wantCrop = m_crop != 0;
        const int target = m_target;    // 0: none yet
        const int cap = m_quality;
        if (target <= 0)
            firstTargetAt = -1;         // a new call
        else if (firstTargetAt < 0)
            firstTargetAt = now;
        const bool warmingUp = firstTargetAt >= 0 && now - firstTargetAt < WarmupMs;
        if (m_encoder.isRunning() && (loadAt < 0 || now - loadAt >= LoadMs)) {
            const double idle = idleMs();
            if (loadAt >= 0 && idle >= 0 && idleAt >= 0) {
                const int share = int(100 * (idle - idleAt) / (now - loadAt) / _syspage_ptr->num_cpu);
                busyTimes = share < IdleLeast ? busyTimes + 1 : 0;
                if (busyTimes == LoadTimes && runFps == CameraFps) {
                    slow = true;
                    qDebug("call video: %d%% idle at %dx%d@%d, going to %d fps", share, runW, runH, runFps, LowStepFps);
                } else if (looks++ % 5 == 0) {
                    qDebug("call video: %d%% idle at %dx%d@%d", share, runW, runH, runFps);
                }
            }
            loadAt = now;
            idleAt = idle;
        }
        int wantStep = step;
        if (m_encoder.isRunning() && target > 0) {
            const bool low = step < StepCount - 1 && target < Steps[step].floorBps;
            const bool high = step > cap && target >= Steps[step - 1].enterBps;
            lowSince = low ? (lowSince < 0 ? now : lowSince) : -1;
            highSince = high ? (highSince < 0 ? now : highSince) : -1;
            if (now - changedAt >= StepHoldMs) {
                if (lowSince >= 0 && now - lowSince >= StepDownMs && !warmingUp)
                    wantStep = step + 1;
                else if (highSince >= 0 && now - highSince >= StepUpMs)
                    wantStep = step - 1;
            }
        } else {
            lowSince = highSince = -1;
        }
        wantStep = qMax(wantStep, cap);
        const int wantW = widthFor(wantStep, wantCrop), wantH = heightFor(wantStep, wantCrop);
        const bool sameSize = wantW == runW && wantH == runH && fpsFor(wantStep, slow) == runFps; // the same camera mode
        if (m_encoder.isRunning() && wantStep != step) {
            qDebug("call video: step %d -> %d (%dx%d@%d)%s, target %d kbit/s", step, wantStep, wantW, wantH, fpsFor(wantStep, slow),
                   sameSize ? " (bit rate only)" : "", target / 1000);
            if (sameSize) { // the camera runs on; the bit rate below follows the new step's cap
                step = wantStep;
                m_step = step;
            }
        }
        if (m_encoder.isRunning() && (!want || wantFront != front || wantCrop != crop || !sameSize))
            m_encoder.stop();
        if (!m_encoder.isRunning() && want && cooldown == 0) {
            front = wantFront;
            crop = wantCrop;
            step = wantStep;
            const int w = widthFor(step, crop), h = heightFor(step, crop);
            const int bps = bitrateFor(step, target);
            const int fps = fpsFor(step, slow);
            if (m_encoder.start(front, w, h, fps, bps, KeyframeSeconds, m_group, m_viewfinderId)) {
                cameraBps = bps;
                m_cameraBps = bps;
                m_step = step;
                QMetaObject::invokeMethod(this, "setWide", Qt::QueuedConnection, Q_ARG(bool, w * 9 == h * 16));
                rateAt = clock.elapsed(); // the start took seconds
                loadAt = -1;
                busyTimes = 0;
                if (runW != 0 && (w != runW || h != runH || fps != runFps))
                    changedAt = rateAt;
                runW = w;
                runFps = fps;
                runH = h;
            } else {
                cooldown = RetryMs / PollMs;
            }
        }
        if (cooldown > 0)
            cooldown--;
        if (m_encoder.isRunning() && !midEncodeRefused && now - rateAt >= RateEveryMs) {
            const int bps = bitrateFor(step, target);
            if (qAbs(bps - cameraBps) * 100 >= RatePercent * cameraBps) {
                rateAt = now;
                if (m_encoder.setBitrate(bps)) {
                    cameraBps = bps;
                    m_cameraBps = bps;
                } else {
                    midEncodeRefused = true;
                    qWarning("call video: the camera won't change its bit rate while encoding; it follows the allowance "
                             "at the next start");
                }
            }
        }
        if (now - keyframeAt >= KeyframeEveryMs && m_keyframeWanted.fetchAndStoreOrdered(0) && m_encoder.isRunning()) {
            keyframeAt = now;
            m_encoder.requestKeyframe();
        }
        usleep(PollMs * 1000);
    }
    m_encoder.stop(); // returns once no callback runs
}

// On the camera library's thread.
void CallVideo::accessUnit(const QByteArray &annexB, qint64 tsUs, bool keyframe, int orientation)
{
    sendRecord(1, orientation, keyframe ? 1 : 0, tsUs, annexB);
}
