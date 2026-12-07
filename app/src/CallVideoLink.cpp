#include "CallVideo.h"

#include "EngineLink.h"
#include "LinkIo.h"

#include <bb/cascades/Application>
#include <bb/cascades/Window>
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

// A record is a 16-byte little-endian header and the payload; a longer one ends the link.
static const int HeaderBytes = 16;
static const quint32 MaxRecord = 1 << 20;

static void putLe(char *p, quint64 v, int bytes)
{
    for (int i = 0; i < bytes; i++)
        p[i] = char(v >> (8 * i));
}

static quint64 getLe(const char *p, int bytes)
{
    quint64 v = 0;
    for (int i = bytes - 1; i >= 0; i--)
        v = (v << 8) | (unsigned char)p[i];
    return v;
}

// m_fd is set before connecting so stop() can shut it down while we wait (the reply also times out in 3 s).
bool CallVideo::openLink()
{
    const int port = m_engine->port();
    if (port <= 0) {
        qWarning("call video: the engine's port is unknown");
        return false;
    }
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        qWarning("call video: socket failed, errno %d", errno);
        return false;
    }
    {
        QMutexLocker lock(&m_fdLock);
        m_fd = fd;
    }
    if (m_stopping)
        return false;
    if (!LinkIo::connectLoopback(fd, port)) {
        qWarning("call video: connect failed, errno %d", errno);
        return false;
    }
    return LinkIo::hello(fd, m_engine->token(), "v", "video", m_callId, "call video");
}

void CallVideo::closeLink()
{
    {
        QMutexLocker lock(&m_fdLock);
        if (m_fd >= 0)
            ::shutdown(m_fd, SHUT_RDWR); // a send that is under way fails now, and lets go of m_sendLock
    }
    QMutexLocker send(&m_sendLock);
    m_linked = 0;
    QMutexLocker lock(&m_fdLock);
    if (m_fd >= 0)
        ::close(m_fd);
    m_fd = -1;
}

void CallVideo::readLoop()
{
    if (openLink()) {
        {
            QMutexLocker lock(&m_sendLock);
            m_linked = 1;
        }
        QMetaObject::invokeMethod(this, "setRunning", Qt::QueuedConnection, Q_ARG(bool, true));
        openTile(0, false);
        char head[HeaderBytes];
        QByteArray payload;
        while (!m_stopping && LinkIo::recvAll(m_fd, head, HeaderBytes)) { // false: the engine closed it, or stop()
            const quint32 length = quint32(getLe(head, 4));
            if (length > MaxRecord) {
                qWarning("call video: a record of %u bytes; closing the link", unsigned(length));
                break;
            }
            payload.resize(int(length));
            if (length && !LinkIo::recvAll(m_fd, payload.data(), int(length)))
                break;
            m_recordsIn.ref();
            const int type = (unsigned char)head[4];
            if (type == 1) {
                const int tile = int(getLe(head + 6, 2) >> 8);
                if (tile >= Tiles || !m_tile[tile].hasWindow)
                    continue;
                Tile &t = m_tile[tile];
                // WhatsApp counts quarter turns anticlockwise, the window clockwise. The decoder holds a
                // few frames, so a change shows a few pictures late.
                t.window.setRotation((4 - (unsigned char)head[5]) & 3);
                if (t.state == Tile::Idle) {
                    openTile(tile, true); // the first record of a tile after 0
                } else if (t.state == Tile::Decoding && t.decoder.broken()) {
                    qWarning("call video: the decoder of tile %d stalled; opening it again", tile);
                    openTile(tile, true);
                }
                if (t.state == Tile::Decoding && !t.decoder.feed(payload, qint64(getLe(head + 8, 8))))
                    t.refused.ref(); // no free input buffer: this picture is lost, the next IDR mends it
            } else if (type == 2) {
                m_keyframeWanted = 1; // passed to the encoder by the camera thread, which owns its handle
            } else if (type == 3 && length >= 4) {
                // The peer's allowance (u32, bit/s). 0 means "none yet" there, so an allowance of 0 is 1: below every floor.
                const quint32 bps = quint32(getLe(payload.constData(), 4));
                m_target = int(qBound<quint32>(1, bps, 100000000));
            }
        }
    }
    closeLink();
    for (int i = 0; i < Tiles; i++)
        m_tile[i].decoder.close();
    QMetaObject::invokeMethod(this, "setRunning", Qt::QueuedConnection, Q_ARG(bool, false));
}

// From the camera library's thread or the reader's.
void CallVideo::sendRecord(int type, int orientation, int flags, qint64 tsUs, const QByteArray &payload)
{
    if (!m_linked || quint32(payload.size()) > MaxRecord)
        return;
    QByteArray record(HeaderBytes + payload.size(), 0);
    char *p = record.data();
    putLe(p, quint32(payload.size()), 4);
    p[4] = char(type);
    p[5] = char(orientation);
    putLe(p + 6, flags, 2);
    putLe(p + 8, quint64(tsUs), 8);
    memcpy(p + HeaderBytes, payload.constData(), payload.size());
    QMutexLocker lock(&m_sendLock);
    if (!m_linked) // closeLink() got in first: the descriptor may be gone
        return;
    if (!LinkIo::sendAll(m_fd, record.constData(), record.size())) {
        // The reader sees the link end by itself; until then nothing more goes out.
        qWarning("call video: a send failed, errno %d; no more video out", errno);
        m_linked = 0;
    }
}
