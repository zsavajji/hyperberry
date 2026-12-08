#ifndef LINKIO_H
#define LINKIO_H

#include <QString>

// Blocking helpers for the call media links; each owner keeps its descriptor where stop() can shut it down.
namespace LinkIo {

// All of the bytes, or false (the other side closed, an error, or a receive timeout).
bool sendAll(int fd, const char *data, int size);
bool recvAll(int fd, char *data, int size);

// errno says why when false.
bool connectLoopback(int fd, int port);

// Sends {"@":marker,"cmd":"hello","token":…,"proto":1,key:callId}, then reads the ok line (3 s at most)
// a byte at a time so nothing behind it is swallowed. Logs why on failure, prefixed with `prefix`.
bool hello(int fd, const QString &token, const char *marker, const char *key, const QString &callId,
           const char *prefix);

}

#endif
