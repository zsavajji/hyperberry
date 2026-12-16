#include <bb/cascades/AbstractPane>
#include <bb/cascades/Application>
#include <bb/cascades/QmlDocument>
#include <bb/platform/NotificationDefaultApplicationSettings>
#include <bb/system/ApplicationStartupMode>
#include <bb/system/LocaleHandler>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextCodec>
#include <QTimer>
#include <QTranslator>
#include <QtDeclarative>
#include <cstdio>
#include <devctl.h>
#include <fcntl.h>
#include <sys/procfs.h>
#include <sys/slog2.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "ChatController.h"
#include "CardStyle.h"
#include "ChatRows.h"
#include "CallAudio.h"
#include <bb/ApplicationInfo>
#include <bb/device/DisplayInfo>
#include <QDeclarativeContext>
#include "CallVideo.h"
#include "CallsModel.h"
#include "StoriesModel.h"
#include "ChatListModel.h"
#include "ContactBook.h"
#include "ContactInfo.h"
#include "ContactPicker.h"
#include "EmojiModel.h"
#include "EngineLink.h"
#include "HubCard.h"
#include "Invites.h"
#include "MapChooser.h"
#include "MediaOpener.h"
#include "MessageCards.h"
#include "OpenRequests.h"
#include "Outbox.h"
#include "Profile.h"
#include "Proximity.h"
#include "QrImage.h"
#include "MemoryPatch.h"
#include "Settings.h"
#include "StickerGrid.h"
#include "TextMenu.h"
#include "TypingProbe.h"

using namespace bb::cascades;

// qDebug and qWarning, QML's errors included, go to slog2 (`slog2info -b hyperberry`) and to data/logs/ui.log,
// which outlives the process: the system recycles a closed app's slog2 buffer within minutes.
static slog2_buffer_t logBuffer;
static bool toSlog = false;
// A start whose scene is set later than this (ms) is slow; the address book's first read then waits SlowBookWaitMs.
static const int SlowStartMs = 2000;
static const int SlowBookWaitMs = 15000;
static FILE *logFile = 0;

static void writeLog(QtMsgType type, const char *msg)
{
    if (toSlog)
        slog2c(logBuffer, 0, type == QtDebugMsg ? SLOG2_INFO : SLOG2_WARNING, msg);
    if (!logFile)
        return;
    timeval now;
    gettimeofday(&now, 0);
    tm local;
    localtime_r(&now.tv_sec, &local);
    char stamp[32];
    strftime(stamp, sizeof stamp, "%b %d %H:%M:%S", &local); // slog2info's form, phone time
    fprintf(logFile, "%s.%03d %s\n", stamp, int(now.tv_usec / 1000), msg);
    fflush(logFile); // with the OS at once: a freeze or a kill keeps every line before it
}

static void startLog()
{
    slog2_buffer_set_config_t config = {};
    config.num_buffers = 1;
    config.buffer_set_name = "hyperberry";
    config.verbosity_level = SLOG2_INFO;
    config.buffer_config[0].buffer_name = "ui";
    config.buffer_config[0].num_pages = 4;
    toSlog = slog2_register(&config, &logBuffer, 0) == 0;
    const QString path = QDir::homePath() + "/logs/ui.log";
    QDir().mkpath(QFileInfo(path).path());
    // ponytail: rotated at start only, so one long run can pass 256 KB; rotate on write if that matters.
    if (QFileInfo(path).size() > 256 * 1024) {
        QFile::remove(path + ".1");
        QFile::rename(path, path + ".1");
    }
    logFile = fopen(QFile::encodeName(path).constData(), "a");
    qInstallMsgHandler(writeLog);
    qDebug("UI started, pid %d", int(getpid()));
}

// Milliseconds since the system started this process, -1 when it won't say.
static int sinceLaunch()
{
    procfs_info info;
    const int fd = open("/proc/self/as", O_RDONLY);
    if (fd < 0)
        return -1;
    const int rc = devctl(fd, DCMD_PROC_INFO, &info, sizeof info, 0);
    close(fd);
    if (rc != EOK)
        return -1;
    timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    return int((qint64(now.tv_sec) * 1000000000LL + now.tv_nsec - qint64(info.start_time)) / 1000000);
}

// A QML error otherwise quits the app at start with nothing to show: written to shared/misc, else the data folder.
static bool loaded(QmlDocument *document, const char *name)
{
    if (!document->hasErrors())
        return true;
    QFileInfo misc("/accounts/1000/shared/misc");
    QFile log((misc.isDir() && misc.isWritable() ? misc.filePath() : QDir::homePath())
              + "/hyperberry-qml-errors.log");
    if (log.open(QIODevice::WriteOnly | QIODevice::Append)) {
        foreach (const QDeclarativeError &error, document->errors())
            log.write(QString("%1: %2\n").arg(name, error.toString()).toUtf8());
    }
    return false;
}

Q_DECL_EXPORT int main(int argc, char **argv)
{
    Application app(argc, argv);
    startLog();
    // The sources are UTF-8; Qt 4 reads tr() and C-string literals as Latin-1 unless told.
    QTextCodec::setCodecForTr(QTextCodec::codecForName("UTF-8"));
    QTextCodec::setCodecForCStrings(QTextCodec::codecForName("UTF-8"));
    // Once at start, before the QML loads; English, the source text, has no .qm. Not applicationDirPath():
    // that is the launcher's /bin; the bar's folder is app/native under the working directory.
    QTranslator translator;
    const QString language = bb::system::LocaleHandler(bb::system::LocaleType::Messages).locale().name().section('_', 0, 0);
    if (translator.load("hyperberry_" + language, QDir::currentPath() + "/app/native/assets/translations"))
        app.installTranslator(&translator);
    EngineLink engine(&app);
    engine.setLanguage(language); // before engine.start(): the hello sends it
    // The Hub's chat card is this UI's entry point started a second time, beside or instead of the app.
    const bool asHubCard = engine.invoker()->startupMode() == bb::system::ApplicationStartupMode::InvokeCard;
    qDebug("started as %s", asHubCard ? "a card" : "an app");
    if (asHubCard)
        engine.setHubCard();
    app.setMenuEnabled(!asHubCard); // a card has no application menu
    // Nothing else starts the engine. First of all, so it comes up while the models and the QML load.
    engine.start();
    Outbox outbox(&engine, &app, !asHubCard);
    // The address book is the app's to read and send.
    ContactBook *book = asHubCard ? 0 : new ContactBook(&engine, &app);
    ChatListModel chats(&engine, &outbox, ChatListModel::Chats, &app);
    ChatListModel archivedChats(&engine, &outbox, ChatListModel::Archived, &app);
    ChatListModel allChats(&engine, &outbox, ChatListModel::All, &app);
    ChatListModel channelChats(&engine, &outbox, ChatListModel::Channels, &app);
    CallsModel callList(&engine, &app);
    StoriesModel storyList(&engine, &outbox, &app);
    // A call's audio and video links have one owner, the app.
    CallAudio *callAudio = 0;
    CallVideo *callVideo = 0;
    Proximity proximity(&app);
    // One for the run: the picker's table is built once, not per chat.
    EmojiModel emojis(&app);
    QrImage qr(&app);
    Settings settings(&engine, &app);
    MemoryPatch memPatch(&app);
    TextMenu textMenu(&app);
    textMenu.hook();
    TypingProbe typingProbe(&app);
    if (!asHubCard) {
        callAudio = new CallAudio(&engine, &app);
        callVideo = new CallVideo(&engine, &app);
        // The camera's size and aspect follow the settings, also during a call.
        callVideo->setQuality(settings.videoQuality());
        QObject::connect(&settings, SIGNAL(videoQualityChanged(int)), callVideo, SLOT(setQuality(int)));
        callVideo->setCrop(settings.cameraCrop());
        QObject::connect(&settings, SIGNAL(cameraCropChanged(bool)), callVideo, SLOT(setCrop(bool)));
    }
    // BB10 starts instant previews and the LED off: both on by default. apply() leaves alone what was
    // changed in Settings -> Notifications.
    bb::platform::NotificationDefaultApplicationSettings notifyDefaults;
    notifyDefaults.setPreview(bb::platform::NotificationPriorityPolicy::Allow);
    notifyDefaults.setLed(bb::platform::NotificationPolicy::Allow);
    if (notifyDefaults.apply() != bb::platform::NotificationSettingsError::None)
        qWarning() << "notification defaults refused";
    // Before OpenRequests, so an invocation shows the card (ui.state) before it opens the chat, as the app is fullscreen before its page.
    HubCard *hubCard = asHubCard ? new HubCard(&engine, &app) : 0;
    OpenRequests openRequests(engine.invoker(), &app);
    Invites invites(&engine, &app);

    // bb.cascades has no Timer.
    qmlRegisterType<QTimer>("hyperberry", 1, 0, "Timer");
    qmlRegisterType<ChatController>("hyperberry", 1, 0, "ChatController");
    qmlRegisterType<ChatRows>("hyperberry", 1, 0, "ChatRows");
    qmlRegisterType<ContactInfo>("hyperberry", 1, 0, "ContactInfo");
    qmlRegisterType<ContactPicker>("hyperberry", 1, 0, "ContactPicker");
    qmlRegisterType<MapChooser>("hyperberry", 1, 0, "MapChooser");
    qmlRegisterType<MediaOpener>("hyperberry", 1, 0, "MediaOpener");
    qmlRegisterType<MessageCards>("hyperberry", 1, 0, "MessageCards");
    qmlRegisterType<Profile>("hyperberry", 1, 0, "Profile");
    qmlRegisterType<StickerGrid>("hyperberry", 1, 0, "StickerGrid");
    const char *rootQml = asHubCard ? "HubChat.qml" : "main.qml";
    QmlDocument *document = QmlDocument::create(QString("asset:///") + rootQml).parent(&app);
    if (!loaded(document, rootQml))
        return 1;
    document->setContextProperty("engine", &engine);
    document->setContextProperty("outbox", &outbox);
    document->setContextProperty("chats", &chats);
    document->setContextProperty("archivedChats", &archivedChats);
    document->setContextProperty("allChats", &allChats);
    document->setContextProperty("channelChats", &channelChats);
    document->setContextProperty("callList", &callList);
    document->setContextProperty("storyList", &storyList);
    if (asHubCard)
        document->setContextProperty("hubCard", hubCard);
    else {
        document->setContextProperty("callAudio", callAudio);
        document->setContextProperty("callVideo", callVideo);
    }
    // About shows it where a profile shows the number: versionNumber.buildId, from the .bar.
    document->documentContext()->setContextProperty("appVersion", bb::ApplicationInfo().version());
    // The call screen's px(): its 720 px stage scaled to the screen's width.
    document->documentContext()->setContextProperty("screenWidth", bb::device::DisplayInfo().pixelSize().width());
    // How far a tall screen (the Z10's 1280) runs above that stage: the caller's picture fills it.
    document->documentContext()->setContextProperty("screenHeight", bb::device::DisplayInfo().pixelSize().height());
    // The Passport's fifth bigger: every ui.du and font percentage takes zoom, every ui.px from 3 px pxZoom.
    document->documentContext()->setContextProperty("zoom", Card::zoom());
    document->documentContext()->setContextProperty("pxZoom", Card::pxZoom());
    document->setContextProperty("proximity", &proximity);
    document->setContextProperty("emojis", &emojis);
    document->setContextProperty("qr", &qr);
    document->setContextProperty("settings", &settings);
    document->setContextProperty("memPatch", &memPatch);
    document->setContextProperty("textMenu", &textMenu);
    document->setContextProperty("typingProbe", &typingProbe);
    document->setContextProperty("openRequests", &openRequests);
    document->setContextProperty("invites", &invites);
    // The phone's region and language ("IT", "it"): the linking page's first country, and the
    // language of country names.
    QVariantMap phoneLocale;
    phoneLocale["region"] = bb::system::LocaleHandler(bb::system::LocaleType::Region).locale().name().section('_', 1, 1);
    phoneLocale["language"] = bb::system::LocaleHandler(bb::system::LocaleType::Messages).locale().name().section('_', 0, 0);
    document->documentContext()->setContextProperty("phoneLocale", phoneLocale);
    AbstractPane *root = document->createRootObject<AbstractPane>();
    if (!root)
        return 1;
    app.setScene(root);
    const int sceneAt = sinceLaunch();
    // The address book's first read runs the contacts service above the UI thread's priority and stalls an
    // already slow start for over a second, so such a start reads it once things have settled.
    // ponytail: SlowStartMs is a guess; retune it from sceneAt if a "stalled" line follows a start it let through.
    const bool slow = sceneAt > SlowStartMs;
    if (slow)
        qDebug("ui: a slow start, the contact book waits %d s", SlowBookWaitMs / 1000);
    if (book)
        book->readAfter(slow ? SlowBookWaitMs : 2000);
    const int status = Application::exec();
    // As the stack objects they were: gone before the engine link they use.
    delete hubCard;
    delete callVideo;
    delete callAudio;
    delete book;
    return status;
}
