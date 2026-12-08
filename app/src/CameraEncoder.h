#ifndef CAMERAENCODER_H
#define CAMERAENCODER_H

#include <QByteArray>
#include <QMutex>
#include <camera/camera_api.h>

// The camera as a hardware H.264 encoder. CAMERA_VIDEOCODEC_H264 is Annex-B (AVC1 would be
// length-prefixed); units reach the Sink with SPS and PPS in front of every keyframe.
class CameraEncoder
{
public:
    class Sink
    {
    public:
        virtual ~Sink() {}
        // On the camera library's thread, in order; keep it short. tsUs counts from the first frame.
        // orientation: quarter turns clockwise (0 to 3) that make the picture upright, fixed for a run.
        virtual void accessUnit(const QByteArray &annexB, qint64 tsUs, bool keyframe, int orientation) = 0;
    };

    struct Stats
    {
        int frames, keyframes, dropped;   // dropped: FRAME_DROPPED statuses
        double bytes;
        double maxFrameBytes;
        double wallMs;                    // since start() or resetStats()
        double intervalMeanMs, intervalMaxMs;   // between two callbacks
        double ageMeanMs, ageMaxMs;       // the camera's timestamp to the callback
        int width, height;                // what the camera reports it encodes
    };

    explicit CameraEncoder(Sink *sink);
    ~CameraEncoder();

    // Blocks for seconds: never on the UI thread. The library makes the viewfinder window in `group`
    // with id `vfId`, for a ForeignWindowControl to adopt. On failure logs why and closes the camera.
    bool start(bool front, int width, int height, int fps, int bitrate, int keyframeSeconds,
               const QByteArray &group, const QByteArray &vfId);
    // Returns whether the camera took a change mid-encode (the SDK documents setting it before encoding).
    // Only from the thread that starts and stops.
    bool setBitrate(int bitsPerSecond);
    // Safe to call twice. Returns once no callback is running.
    void stop();
    bool isRunning() const { return m_handle != CAMERA_HANDLE_INVALID; }
    // Not while another thread may be in start() or stop(): the handle is not guarded.
    void requestKeyframe();

    Stats stats() const;
    void resetStats();

private:
    static void onVideo(camera_handle_t, camera_buffer_t *buf, void *arg);
    static void onStatus(camera_handle_t, camera_devstatus_t status, uint16_t extra, void *arg);
    void video(camera_buffer_t *buf);
    void logCapabilities();
    void fail(const char *what, camera_error_t error);

    Sink *m_sink;
    camera_handle_t m_handle;
    bool m_viewfinder, m_encoding;
    int m_orientation;                      // set by start() before the first callback
    // Callback thread only.
    QByteArray m_sps, m_pps;
    qint64 m_firstUs;
    int m_logged;
    double m_lastMs;

    mutable QMutex m_mu;
    Stats m_stats;
    double m_t0;
    double m_ageSum, m_intervalSum;
};

#endif
