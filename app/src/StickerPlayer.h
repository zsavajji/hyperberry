#ifndef STICKERPLAYER_H
#define STICKERPLAYER_H

#include <bb/cascades/Image>
#include <bb/cascades/ImageView>
#include <QAtomicInt>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QString>

class QThread;
class StickerWorker;

// Plays an animated sticker, a WebP (libwebp) or a Lottie (rlottie, libtgs.so), in an ImageView, one at a time.
// Drawing a frame takes 4 to 17 ms at 180 px, which would stall scrolling on the UI thread, so a thread of its
// own does it; this side turns the finished frame into an ImageData and sets it on the view. While a view
// plays, the player owns its image; stop() and release() give the still picture back. It pauses while no chat
// page is on top (setCovered).
// ponytail: one sticker plays at a time (the newest shown or tapped); several at once if a dual-core budget allows.
class StickerPlayer : public QObject
{
    Q_OBJECT
public:
    static StickerPlayer *instance();
    ~StickerPlayer();

    // Stops what played before (its view gets its still back); on the view that already plays it starts over.
    void play(bb::cascades::ImageView *view, const bb::cascades::Image &still, const QString &path, bool loop);
    void release(bb::cascades::ImageView *view);
    bool playing(bb::cascades::ImageView *view) const;
    // True while a page other than a chat covers the chats: what plays stops drawing (its view shows the still)
    // and starts again from its first frame when it turns false.
    static void setCovered(bool covered);

public slots:
    // Stops whatever plays; its view gets its still picture back. Also when the app leaves the foreground.
    void stop();

private slots:
    void onFrame(int token, const QImage &frame);
    void onFinished(int token);

private:
    explicit StickerPlayer(QObject *parent);
    void begin();

    QThread *m_thread;
    StickerWorker *m_worker;
    QPointer<bb::cascades::ImageView> m_view;
    bb::cascades::Image m_still;
    int m_token;        // what the worker's frames are tagged with: one that isn't the current is stale
    QString m_path;     // what plays, kept so it can start again after a pause
    bool m_loop;
    QAtomicInt m_latest; // the newest token given out, read by the worker to skip a start that was replaced
    static bool s_covered;
    QAtomicInt m_inFlight; // set by the worker with each frame, cleared when this side has taken it (onFrame)
};

#endif
