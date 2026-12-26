#ifndef SETTINGS_H
#define SETTINGS_H

#include <bb/system/LocaleHandler>
#include <QObject>
#include <QSettings>
#include <QVariantList>

class EngineLink;

// In settings.ini, which EngineLink reads with its own QSettings: each write is synced at once.
class Settings : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int theme READ theme WRITE setTheme NOTIFY themeChanged)             // 0 Dark, 1 Bright
    Q_PROPERTY(bool enterSends READ enterSends WRITE setEnterSends NOTIFY enterSendsChanged)
    Q_PROPERTY(bool notifyPreview READ notifyPreview WRITE setNotifyPreview NOTIFY notifyPreviewChanged)
    Q_PROPERTY(bool startAtBoot READ startAtBoot WRITE setStartAtBoot NOTIFY startAtBootChanged)
    Q_PROPERTY(bool mediaOnMobile READ mediaOnMobile WRITE setMediaOnMobile NOTIFY mediaOnMobileChanged)
    // What downloads by itself when it arrives (the engine's prefs, on top of mediaOnMobile): one signal for the four.
    Q_PROPERTY(bool autoPhoto READ autoPhoto WRITE setAutoPhoto NOTIFY autoDownloadChanged)
    Q_PROPERTY(bool autoAudio READ autoAudio WRITE setAutoAudio NOTIFY autoDownloadChanged) // voice notes and audio files
    Q_PROPERTY(bool autoVideo READ autoVideo WRITE setAutoVideo NOTIFY autoDownloadChanged)
    Q_PROPERTY(bool autoDoc READ autoDoc WRITE setAutoDoc NOTIFY autoDownloadChanged)
    // The engine's lookups through Cloudflare (1.1.1.1, 1.0.0.1) instead of the network's DNS; off by default.
    Q_PROPERTY(bool cloudflareDns READ cloudflareDns WRITE setCloudflareDns NOTIFY cloudflareDnsChanged)
    Q_PROPERTY(bool hubDeleteChat READ hubDeleteChat WRITE setHubDeleteChat NOTIFY hubDeleteChatChanged)
    // Calls' ringtone, a file's path; "" is the phone's own.
    Q_PROPERTY(QString ringtone READ ringtone WRITE setRingtone NOTIFY ringtoneChanged)
    // Off for a phone whose proximity sensor misreads: voice notes stay on the speaker, the call screen never blanks.
    Q_PROPERTY(bool earSensor READ earSensor WRITE setEarSensor NOTIFY earSensorChanged)
    Q_PROPERTY(int cacheLimit READ cacheLimit WRITE setCacheLimit NOTIFY cacheLimitChanged)         // MB
    Q_PROPERTY(int textSize READ textSize WRITE setTextSize NOTIFY textSizeChanged) // 0..2
    Q_PROPERTY(qreal textScale READ textScale NOTIFY textSizeChanged)
    // Normal (false) has the chat rows' bigger pictures and padding, Compact the old rows.
    Q_PROPERTY(bool compact READ compact WRITE setCompact NOTIFY compactChanged)
    // The Dark theme's page background: pure black (false) or #181818, like Android's. The Bright theme has no such choice.
    Q_PROPERTY(bool darkGrey READ darkGrey WRITE setDarkGrey NOTIFY darkGreyChanged)
    // How many group calls showed the people drawer's first-time hint (CallDrawer.qml shows it in the first 2).
    Q_PROPERTY(int callHints READ callHints WRITE setCallHints NOTIFY callHintsChanged)
    // Animated stickers in the chat: 0 Loop (default), 1 Play once, 2 Off, which keeps the still.
    Q_PROPERTY(int stickerPlay READ stickerPlay WRITE setStickerPlay NOTIFY stickerPlayChanged)
    // Video calls, the max camera resolution: 0 is 1280x720, 1 is 640x480 (default), 2 is 320x240 (CallVideo's quality).
    Q_PROPERTY(int videoQuality READ videoQuality WRITE setVideoQuality NOTIFY videoQualityChanged)
    // Video calls, the camera's aspect ratio: false is the camera's own, true crops it to 9:16 (CallVideo's crop).
    // The camera patch was offered ahead of the first video call: only Settings offers it from then on.
    Q_PROPERTY(bool cameraPatchAsked READ cameraPatchAsked WRITE setCameraPatchAsked NOTIFY cameraPatchAskedChanged)
    // The same for the rows in the phone's Contacts, offered the first time New chat is opened.
    Q_PROPERTY(bool rowsPatchAsked READ rowsPatchAsked WRITE setRowsPatchAsked NOTIFY rowsPatchAskedChanged)
    Q_PROPERTY(bool cameraCrop READ cameraCrop WRITE setCameraCrop NOTIFY cameraCropChanged)
    // Translation (the engine's prefs): the service ("google", "deepl", "libre") and what it needs. One signal for the four.
    Q_PROPERTY(QString translateProvider READ translateProvider WRITE setTranslateProvider NOTIFY translateChanged)
    Q_PROPERTY(QString googleKey READ googleKey WRITE setGoogleKey NOTIFY translateChanged)
    Q_PROPERTY(QString deeplKey READ deeplKey WRITE setDeeplKey NOTIFY translateChanged)
    Q_PROPERTY(QString libreURL READ libreURL WRITE setLibreURL NOTIFY translateChanged)
    Q_PROPERTY(QString libreKey READ libreKey WRITE setLibreKey NOTIFY translateChanged)

public:
    explicit Settings(EngineLink *engine, QObject *parent = 0);
    int theme() const;
    bool enterSends() const;
    bool notifyPreview() const;
    bool startAtBoot() const;
    bool mediaOnMobile() const;
    bool autoPhoto() const;
    bool autoAudio() const;
    bool autoVideo() const;
    bool autoDoc() const;
    bool earSensor() const;
    bool cloudflareDns() const;
    bool hubDeleteChat() const;
    QString ringtone() const;
    int cacheLimit() const;
    int textSize() const;
    qreal textScale() const;
    bool compact() const;
    bool darkGrey() const;
    int callHints() const;
    int stickerPlay() const;
    int videoQuality() const;
    bool cameraCrop() const;
    bool cameraPatchAsked() const;
    void setCameraPatchAsked(bool on);
    bool rowsPatchAsked() const;
    void setRowsPatchAsked(bool on);
    QString translateProvider() const;
    QString googleKey() const;
    QString deeplKey() const;
    QString libreURL() const;
    QString libreKey() const;
    void setTheme(int theme);
    void setEnterSends(bool on);
    void setNotifyPreview(bool on);
    void setStartAtBoot(bool on);
    void setMediaOnMobile(bool on);
    void setAutoPhoto(bool on);
    void setAutoAudio(bool on);
    void setAutoVideo(bool on);
    void setAutoDoc(bool on);
    void setCloudflareDns(bool on);
    void setHubDeleteChat(bool on);
    void setRingtone(const QString &path);
    void setEarSensor(bool on);
    void setCacheLimit(int mb);
    void setTextSize(int size);
    void setCompact(bool on);
    void setDarkGrey(bool on);
    void setCallHints(int count);
    void setStickerPlay(int mode);
    void setVideoQuality(int quality);
    void setCameraCrop(bool on);
    void setTranslateProvider(const QString &value);
    void setGoogleKey(const QString &value);
    void setDeeplKey(const QString &value);
    void setLibreURL(const QString &value);
    void setLibreKey(const QString &value);
    static int stickerPlayMode() { return s_stickerPlay; }
    // main.qml: true while a page other than a chat is on top, so the animated stickers stop drawing.
    Q_INVOKABLE void coverStickers(bool covered);
    // The Hub card: a pooled process outlives changes made in the app, so each open reads the file again.
    Q_INVOKABLE void reload();
    // [{title, path}] by title: the system's tones of a folder of notification-tones ("phone", "classic_other"), or for "own" the
    // user's: what is in shared/ringtones and shared/BlackBerry/ringtones, and a file chosen elsewhere.
    Q_INVOKABLE QVariantList ringtones(const QString &group) const;
    Q_INVOKABLE QString ringtoneName(const QString &path) const;
    // The file of the phone's own ringtone, "" when it names none.
    Q_INVOKABLE QString phoneRingtone() const;
    Q_INVOKABLE QString cacheSize();
    Q_INVOKABLE QString clearCache();

signals:
    void themeChanged();
    void enterSendsChanged();
    void notifyPreviewChanged();
    void startAtBootChanged();
    void mediaOnMobileChanged();
    void cloudflareDnsChanged();
    void hubDeleteChatChanged();
    void ringtoneChanged();
    void autoDownloadChanged();
    void earSensorChanged();
    void cacheLimitChanged();
    void textSizeChanged();
    void compactChanged();
    void darkGreyChanged();
    void callHintsChanged();
    void stickerPlayChanged();
    void videoQualityChanged(int quality);
    void cameraCropChanged(bool on);
    void cameraPatchAskedChanged();
    void rowsPatchAskedChanged();
    void translateChanged();

private slots:
    void bootTimerReplied();

private:
    void applyTheme();
    void applyBootTimer(bool on);
    void store(const char *key, const QVariant &value);
    void storePref(const char *key, const QVariant &value);
    void setTranslate(const char *key, const QString &value);
    static int s_stickerPlay;
    QSettings m_file;
    EngineLink *m_engine;
    bb::system::LocaleHandler m_region;
};

#endif
