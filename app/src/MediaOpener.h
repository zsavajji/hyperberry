#ifndef MEDIAOPENER_H
#define MEDIAOPENER_H

#include <bb/system/CardDoneMessage>
#include <bb/system/InvokeManager>
#include <bb/system/LocaleHandler>
#include <QObject>
#include <QPointer>
#include <QSharedPointer>
#include <QString>
#include <QVariantMap>

class EngineLink;

// Fetches a received file and opens it, made by QML in the chat page's attachedObjects: the request's owner dies with the
// page, so no connection to the engine outlives it.
class MediaOpener : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject *link READ link WRITE setLink)
    Q_PROPERTY(QString loadingId READ loadingId NOTIFY loadingIdChanged)
    // How much of that message's file is here, 0 to 1: 0 until bytes arrive; progressText is "1.2 MB / 23 MB", "" until then.
    Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString progressText READ progressText NOTIFY progressChanged)
public:
    explicit MediaOpener(QObject *parent = 0);
    ~MediaOpener();

    QObject *link() const;
    void setLink(QObject *link);
    QString loadingId() const;
    qreal progress() const;
    QString progressText() const;

    // A failure shows in the engine's failure. A newer get replaces an older one, whose reply is dropped.
    Q_INVOKABLE void get(const QString &chat, const QString &id, const QString &kind);
    // Stops the fetch of loadingId (media.cancel); its get() ends with a "cancelled" failure that nobody shows.
    Q_INVOKABLE void cancel();
    // False when the system gave no reply. Whether an app opens it is not known.
    Q_INVOKABLE bool openFile(const QString &path);
    // Opens the system's picture editor card (sys.pictureeditor.cardeditor, bb.action.EDIT) on a .jpg, .png, .gif or
    // .bmp, its video editor card (sys.video_editor.card: trim, crop) on a .mp4, .3gp or .mov; pictureEdited() follows
    // when it hands an edited file back, openFailed() when the system gave no reply.
    Q_INVOKABLE void editPicture(const QString &path);
    Q_INVOKABLE void importContact(const QString &vcard);
    Q_INVOKABLE QString saveToPictures(const QString &path);
    // What media.send is given with a photo, since the engine decodes no picture: for a .jpg or .jpeg Qt can read, {thumb: base64
    // of a JPEG of at most 96 px and 16 KB, width, height} (the original's size); thumb is missing when no quality made it small
    // enough. Empty for any other file or on failure.
    Q_INVOKABLE QVariantMap photoInfo(const QString &path);
    // A picture as a JPEG the engine can send as a photo (it decodes nothing): a .jpg or .jpeg is itself; a .png
    // is read by Qt, put on black where it is transparent, its long side held to 2048 px, and saved in
    // data/cache/convert/ at quality 90: that path. "" for anything else or on failure.
    Q_INVOKABLE QString asJpeg(const QString &path);
    // A picture to look at on the new-story screen: the file scaled down to fit 720 x 720 (Qt reads a JPEG straight
    // to the smaller size), saved in data/cache/previews/ as compose-<hash>.jpg at quality 90: that path. "" when Qt
    // can't read it. photoInfo's 96 px thumbnail is for the message, not for looking at.
    Q_INVOKABLE QString composePreview(const QString &path);
    // The thumbnail a video goes out with, as base64 of a small JPEG: a play mark on grey, so the phones that get
    // a video see one and not a grey box. "" on failure.
    Q_INVOKABLE QString videoPoster();
    // What the staged bar shows for a file picked to send: {name, sizeText, picture (a photo or a video: its caption rides in the
    // message), image (a .jpg's thumbnail, as an Image; missing for the rest)}. Empty when the file can't be read.
    Q_INVOKABLE QVariantMap fileInfo(const QString &path);
    Q_INVOKABLE QVariantMap stageAttachment(const QString &path);
    Q_INVOKABLE void cancelAttachment();
    Q_INVOKABLE void keepAttachment(const QString &path);

signals:
    void loadingIdChanged();
    void progressChanged();
    void ready(const QString &id, const QString &kind, const QString &path);
    // The system found no app to open a file, or the app refused it.
    void openFailed();
    void attachmentPrepared(const QString &path, const QVariantMap &info);
    void pictureEditFinished();
    void pictureEdited(const QString &path);

private slots:
    void onLinkedChanged();
    void onReplied(const QString &id, const QString &cmd, const QVariant &result);
    void onFailure();
    void onProgress(const QString &chat, const QString &id, qint64 done, qint64 size);
    void onInvoked();
    void onCardDone(const bb::system::CardDoneMessage &done);

private:
    friend class AttachmentTask;
    QVariantMap attachmentFileInfo(const QString &path) const;
    void finishAttachment(const QString &path, const QString &converted, const QVariantMap &photo);
    QSharedPointer<int> m_attachmentGeneration;
    QString m_attachmentConverted;
    void setLoadingId(const QString &id);

    QPointer<EngineLink> m_engine;
    bb::system::InvokeManager m_invoker;
    QString m_loadingId;
    QString m_chat;
    qreal m_progress;
    QString m_progressText;
    QString m_kind;
    QString m_reqId;
    bool m_editing; // the picture editor card is open: its done is ours, not an OPEN's or the contact import's
    bb::system::LocaleHandler m_region;
};

#endif
