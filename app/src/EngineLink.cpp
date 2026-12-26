#include "EngineLink.h"

#include <bb/cascades/Application>
#include <bb/data/JsonDataAccess>
#include <bb/system/InvokeRequest>
#include <bb/system/InvokeTargetReply>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QSettings>

using namespace bb::data;
using namespace bb::system;

// A background app can't invoke, so each refused START doubles the wait; coming back fullscreen retries at once.
static const int RetryMinMs = 500;
static const int RetryMaxMs = 60000;
static const int DrainLineLimit = 32;
static const int DrainTimeLimitMs = 4;

EngineLink::EngineLink(QObject *parent)
    : QObject(parent)
    , m_reading(false)
    , m_lossPending(false)
    , m_retryDelay(RetryMinMs)
    , m_invoker(new InvokeManager(this))
    , m_port(0)
    , m_counter(0)
    , m_connected(false)
    , m_conn("offline")
    , m_fullscreen(true) // the app opens fullscreen
    , m_window(true)
    , m_hubCard(false)
    , m_shown(true)
{
    // Qt 4.8's QElapsedTimer has no constructor: its garbage can read as "a START just went out" forever.
    m_invokedAt.invalidate();
    m_linked = QSettings(QDir::homePath() + "/settings.ini", QSettings::IniFormat).value("linked").toBool();
    m_retry.setSingleShot(true);
    m_drain.setSingleShot(true);
    m_drain.setInterval(0);
    connect(&m_retry, SIGNAL(timeout()), this, SLOT(tryConnect()));
    connect(&m_drain, SIGNAL(timeout()), this, SLOT(readLines()));
    connect(&m_socket, SIGNAL(connected()), this, SLOT(socketConnected()));
    connect(&m_socket, SIGNAL(readyRead()), this, SLOT(readLines()));
    // One loss can fire both; lost() copes.
    connect(&m_socket, SIGNAL(disconnected()), this, SLOT(lost()));
    connect(&m_socket, SIGNAL(error(QAbstractSocket::SocketError)), this, SLOT(lost()));
}

// The socket is a member: its destructor aborts a live connection and emits disconnected(),
// which would reach lost() after m_retry is already gone.
EngineLink::~EngineLink()
{
    m_socket.disconnect(this);
}

bool EngineLink::connected() const { return m_connected; }
QVariantMap EngineLink::link() const { return m_link; }
QString EngineLink::conn() const { return m_conn; }
bool EngineLink::linked() const { return m_linked; }
QVariantMap EngineLink::failure() const { return m_failure; }
QVariantMap EngineLink::call() const { return m_call; }

bool EngineLink::fullscreen() const { return m_fullscreen; }
QString EngineLink::openChat() const { return m_openChat; }

void EngineLink::setHubCard()
{
    m_hubCard = true;
    m_shown = false;
    m_fullscreen = false;
}

// Whether a card's window gets the Application signals is undocumented: invoking it is what puts it on screen.
void EngineLink::setHubCardShown(bool on)
{
    m_shown = on;
    if (on)
        m_window = true;
    applyFullscreen();
}

void EngineLink::start()
{
    // Each of these can fire twice for one change; setFullscreen acts only on a change.
    bb::cascades::Application *app = bb::cascades::Application::instance();
    connect(app, SIGNAL(fullscreen()), this, SLOT(onFullscreen()));
    connect(app, SIGNAL(thumbnail()), this, SLOT(onNotFullscreen()));
    connect(app, SIGNAL(invisible()), this, SLOT(onNotFullscreen()));
    tryConnect();
}

void EngineLink::onFullscreen()
{
    setFullscreen(true);
    m_retryDelay = RetryMinMs;
    if (m_retry.isActive()) {
        m_retry.stop();
        tryConnect();
    }
}

void EngineLink::onNotFullscreen() { setFullscreen(false); }

void EngineLink::setFullscreen(bool on)
{
    m_window = on;
    applyFullscreen();
}

void EngineLink::applyFullscreen()
{
    const bool on = m_window && (!m_hubCard || m_shown);
    if (on == m_fullscreen)
        return;
    m_fullscreen = on;
    sendUiState();
    emit fullscreenChanged();
}

void EngineLink::setOpenChat(const QString &jid)
{
    if (jid == m_openChat)
        return;
    m_openChat = jid;
    sendUiState();
}

// openChat counts only while fullscreen, so the notifier speaks for a minimised chat. Skipped before
// linking: the engine refuses it and that failure would hide the linking page's own.
void EngineLink::sendUiState()
{
    if (!m_connected || !m_linked)
        return;
    QVariantMap args;
    args["fullscreen"] = m_fullscreen;
    if (m_hubCard)
        args["ui"] = "card"; // the engine keeps one state per UI
    args["openChat"] = m_fullscreen ? m_openChat : QString();
    request("ui.state", args);
}

void EngineLink::tryConnect()
{
    m_socket.abort();
    int port = 0;
    QFile file(QDir::homePath() + "/engine.json");
    if (file.open(QIODevice::ReadOnly)) {
        JsonDataAccess json;
        const QVariant doc = json.loadFromBuffer(file.readAll());
        if (!json.hasError() && doc.type() == QVariant::Map) {
            const QVariantMap map = doc.toMap();
            port = map["port"].toInt();
            m_token = map["token"].toString();
        }
    }
    m_port = port;
    if (port == 0) {
        startEngine();
        m_retry.start(m_retryDelay);
        return;
    }
    m_socket.connectToHost(QHostAddress(QHostAddress::LocalHost), port);
}

void EngineLink::socketConnected()
{
    m_socket.setSocketOption(QAbstractSocket::LowDelayOption, 1); // else a request can wait 200 ms for the last one's ACK
    m_helloId = QString::number(++m_counter);
    QVariantMap hello;
    hello["@"] = m_helloId;
    hello["cmd"] = "hello";
    hello["token"] = m_token;
    hello["proto"] = 1;
    send(hello);
}

void EngineLink::startEngine()
{
    // A START that reaches an engine still exiting (about 0.5 s) is lost, so another may follow; a spare is harmless.
    if (m_invokedAt.isValid() && m_invokedAt.elapsed() < 1000)
        return;
    InvokeRequest request;
    request.setTarget("com.zsavajji.hyperberry.service");
    request.setAction("com.zsavajji.hyperberry.START");
    InvokeTargetReply *reply = m_invoker->invoke(request);
    m_invokedAt.start();
    qDebug() << "engine: START sent";
    if (!reply) {
        qWarning() << "engine: no reply from the system to START";
        return;
    }
    reply->setParent(this);
    connect(reply, SIGNAL(finished()), this, SLOT(invokeFinished()));
}

void EngineLink::invokeFinished()
{
    InvokeTargetReply *reply = qobject_cast<InvokeTargetReply *>(sender());
    if (!reply)
        return;
    if (reply->error() != InvokeReplyError::None) {
        qWarning() << "engine: START failed, error" << reply->error();
        m_retryDelay = qMin(m_retryDelay * 2, RetryMaxMs);
    }
    reply->deleteLater();
}

void EngineLink::readLines()
{
    if (m_reading || m_drain.isActive() || m_retry.isActive())
        return;

    m_reading = true;
    QElapsedTimer elapsed;
    elapsed.start();
    int lines = 0;
    bool helloRefused = false;
    while (m_socket.canReadLine() && lines < DrainLineLimit
           && (lines == 0 || elapsed.elapsed() < DrainTimeLimitMs)) {
        const QByteArray line = m_socket.readLine();
        ++lines;
        JsonDataAccess json;
        const QVariant doc = json.loadFromBuffer(line);
        if (json.hasError() || doc.type() != QVariant::Map)
            continue;
        const QVariantMap map = doc.toMap();
        if (map.contains("@")) {
            const QString id = map["@"].toString();
            const bool ok = map["ok"].toBool();
            const QVariantMap error = map["error"].toMap();
            if (id == m_helloId) {
                if (ok) {
                    m_connected = true;
                    m_invokedAt.invalidate();
                    m_retryDelay = RetryMinMs;
                    setLink(map["result"].toMap());
                    emit connectedChanged();
                    sendUiState(); // a restart loses this device's availability
                    // The engine notifies while the UI is closed, so it keeps this itself.
                    QVariantMap prefs;
                    QSettings file(QDir::homePath() + "/settings.ini", QSettings::IniFormat);
                    prefs["notifyPreview"] = file.value("notifyPreview", true).toBool();
                    prefs["mediaOnMobile"] = file.value("mediaOnMobile", true).toBool();
                    prefs["autoPhoto"] = file.value("autoPhoto", true).toBool();
                    prefs["autoAudio"] = file.value("autoAudio", true).toBool();
                    prefs["autoVideo"] = file.value("autoVideo", false).toBool();
                    prefs["autoDoc"] = file.value("autoDoc", false).toBool();
                    prefs["cloudflareDNS"] = file.value("cloudflareDNS", false).toBool();
                    prefs["hubDeleteChat"] = file.value("hubDeleteChat", false).toBool();
                    prefs["ringtone"] = file.value("ringtone").toString();
                    prefs["language"] = m_language;
                    prefs["translateProvider"] = file.value("translateProvider", "google").toString();
                    prefs["googleKey"] = file.value("googleKey").toString();
                    prefs["deeplKey"] = file.value("deeplKey").toString();
                    prefs["libreURL"] = file.value("libreURL").toString();
                    prefs["libreKey"] = file.value("libreKey").toString();
                    prefs["cacheMB"] = qBound(64, file.value("cacheLimit", 64).toInt(), 512);
                    request("prefs.set", prefs);
                    qDebug() << "engine: connected, link" << m_link["state"].toString()
                             << ", conn" << m_conn;
                } else {
                    qWarning() << "engine: hello refused:" << error["code"].toString()
                               << error["message"].toString();
                    helloRefused = true;
                    break;
                }
            } else {
                const QString cmd = m_pending.take(id);
                bool quiet = m_quiet.remove(id);
                if (cmd == "call.start") {
                    if (m_starting.answered(id, ok))
                        quiet = true;
                    else if (!ok && m_call["id"].toString().isEmpty())
                        endCall(error["code"].toString() == "offline" ? "offline" : "failed");
                }
                if (!ok)
                    emit failed(id, cmd, error["code"].toString());
                if (!ok && quiet)
                    qWarning() << "engine:" << cmd << "failed:" << error["code"].toString()
                               << error["message"].toString();
                else if (!ok)
                    fail(cmd, error["code"].toString(), error["message"].toString());
                else
                    emit replied(id, cmd, map["result"]);
            }
        } else if (map.contains("ev")) {
            const QString ev = map["ev"].toString();
            if (ev == "link")
                setLink(map);
            else if (ev == "conn")
                setConn(map["state"].toString());
            else if (ev == "chats")
                emit chatsChanged(map["jids"].toStringList());
            else if (ev == "msgs")
                emit msgsChanged(map["chat"].toString(), map["ids"].toStringList());
            else if (ev == "stories")
                emit storiesChanged();
            else if (ev == "storyviews")
                emit storyViewsChanged();
            else if (ev == "storyop")
                emit storyOp(map["cmd"].toString(), map["id"].toString(), map["ok"].toBool());
            else if (ev == "typing")
                emit typing(map["chat"].toString(), map["who"].toString(), map["on"].toBool(),
                            map["voice"].toBool());
            else if (ev == "call") {
                const StartingCall::Event todo = m_starting.event(map);
                if (todo == StartingCall::HangUp) {
                    QVariantMap args;
                    args["id"] = map["id"];
                    requestQuiet("call.hangup", args);
                } else if (todo == StartingCall::Show) {
                    m_call = map;
                    m_call.remove("ev");
                    emit callChanged();
                }
            } else if (ev == "presence")
                emit presence(map["chat"].toString(), map["online"].toBool(),
                              map["lastSeen"].toLongLong());
            else if (ev == "photo")
                emit photo(map["jid"].toString(), map["photo"].toString());
            else if (ev == "media.progress")
                emit mediaProgress(map["chat"].toString(), map["id"].toString(), map["done"].toLongLong(),
                                   map["size"].toLongLong());
        }
    }
#ifdef HB_LIVE_TIMINGS
    if (lines > 0)
        qDebug() << "engine: read slice" << lines << "lines in" << elapsed.elapsed() << "ms";
#endif
    if (helloRefused) {
        m_lossPending = true;
        m_socket.abort();
        finishLoss();
    } else if (m_socket.canReadLine()) {
        m_drain.start();
    } else if (m_lossPending) {
        finishLoss();
    }
    m_reading = false;
}

void EngineLink::setLink(const QVariantMap &link)
{
    m_link = link;
    const bool linked = link["state"].toString() == "ready";
    if (linked != m_linked) {
        m_linked = linked;
        QSettings settings(QDir::homePath() + "/settings.ini", QSettings::IniFormat);
        settings.setValue("linked", linked);
        settings.sync();
        emit linkedChanged();
        sendUiState();
    }
    emit linkChanged();
    setConn(link["conn"].toString());
}

void EngineLink::setConn(const QString &conn)
{
    if (conn == m_conn)
        return;
    m_conn = conn;
    emit connChanged();
}

void EngineLink::lost()
{
    // The socket's disconnected() and error() can both fire for one loss.
    if (m_retry.isActive() || m_lossPending)
        return;
    m_lossPending = true;
    if (m_reading || m_drain.isActive())
        return;
    if (m_socket.canReadLine()) {
        m_drain.start();
        return;
    }
    readLines();
}

void EngineLink::finishLoss()
{
    m_helloId.clear();
    if (m_connected) {
        m_connected = false;
        emit connectedChanged();
        qDebug() << "engine: link lost";
        // The engine hangs a call up when its link goes; no `ended` event can follow.
        endCall("offline");
    }
    m_starting.reset();
    const QHash<QString, QString> pending = m_pending;
    m_pending.clear();
    for (QHash<QString, QString>::const_iterator it = pending.begin(); it != pending.end(); ++it) {
        emit failed(it.key(), it.value(), "no_engine");
        if (!m_quiet.contains(it.key()))
            fail(it.value(), "no_engine", tr("The engine isn't running."));
    }
    m_quiet.clear();
    setConn("offline");
    // The m_link stays as it was: the next hello replaces it, so the UI doesn't flash back to
    // the linking page during a restart.
    startEngine();
    m_retry.start(m_retryDelay);
    m_lossPending = false;
}

void EngineLink::fail(const QString &cmd, const QString &code, const QString &message)
{
    qWarning() << "engine:" << cmd << "failed:" << code << message;
    m_failure.clear();
    m_failure["cmd"] = cmd;
    m_failure["code"] = code;
    m_failure["message"] = message;
    emit failureChanged();
}

QString EngineLink::request(const QString &cmd, const QVariantMap &args)
{
    if (m_failure.value("cmd").toString() == cmd) {
        m_failure.clear();
        emit failureChanged();
    }
    if (!m_connected) {
        fail(cmd, "no_engine", tr("The engine isn't running."));
        return QString();
    }
    if (cmd == "call.hangup" && args["id"].toString().isEmpty()) {
        m_starting.drop();
        endCall("hangup");
        return QString();
    }
    if (cmd == "call.start" && m_starting.dropped()) {
        fail(cmd, "busy", "the call hung up last is still being placed");
        return QString();
    }
    const QString id = post(cmd, args);
    if (cmd == "call.start" && (m_call.isEmpty() || m_call["state"].toString() == "ended")) {
        m_call = m_starting.begin(id, args);
        emit callChanged();
    }
    return id;
}

// Shows the call as over, before or without the engine's word.
void EngineLink::endCall(const QString &reason)
{
    if (m_call.isEmpty() || m_call["state"].toString() == "ended")
        return;
    m_call["state"] = "ended";
    m_call["reason"] = reason;
    emit callChanged();
}

void EngineLink::endKey()
{
    const QString state = m_call["state"].toString();
    if (state.isEmpty() || state == "ended")
        return;
    QVariantMap args;
    args["id"] = m_call["id"];
    request(state == "ringing" ? "call.reject" : "call.hangup", args);
}

QString EngineLink::requestQuiet(const QString &cmd, const QVariantMap &args)
{
    if (!m_connected)
        return QString();
    const QString id = post(cmd, args);
    m_quiet.insert(id);
    return id;
}

QString EngineLink::post(const QString &cmd, const QVariantMap &args)
{
    QVariantMap map = args;
    const QString id = QString::number(++m_counter);
    map["@"] = id;
    map["cmd"] = cmd;
    m_pending.insert(id, cmd);
    send(map);
    return id;
}

QVariant wholeNumbers(const QVariant &v)
{
    if (v.type() == QVariant::Double) {
        const double d = v.toDouble();
        if (qAbs(d) < 9e15 && d == double(qlonglong(d)))
            return QVariant(qlonglong(d));
    } else if (v.type() == QVariant::Map) {
        QVariantMap m = v.toMap();
        for (QVariantMap::iterator it = m.begin(); it != m.end(); ++it)
            it.value() = wholeNumbers(it.value());
        return m;
    } else if (v.type() == QVariant::List) {
        QVariantList l = v.toList();
        for (int i = 0; i < l.size(); ++i)
            l[i] = wholeNumbers(l[i]);
        return l;
    }
    return v;
}

void EngineLink::send(const QVariantMap &map)
{
    QByteArray buf;
    JsonDataAccess json;
    json.saveToBuffer(wholeNumbers(map), &buf);
    // JsonDataAccess may write indented JSON. JSON escapes newlines inside strings, so a raw one
    // can only be layout: dropping them keeps one object per line, as the engine's framing needs.
    buf.replace('\n', "");
    buf.replace('\r', "");
    buf.append('\n');
    m_socket.write(buf);
}

// Qt writes the socket only back in the event loop: a send doesn't wait for the page to draw it.
void EngineLink::pushOut()
{
    m_socket.flush();
}
