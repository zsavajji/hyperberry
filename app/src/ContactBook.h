#ifndef CONTACTBOOK_H
#define CONTACTBOOK_H

#include <QObject>
#include <QVariant>

class EngineLink;
class QThread;
class QTimer;
namespace bb { namespace pim { namespace contacts { class ContactService; } } }

// Reads the phone's address book on its own thread, since ContactService::contacts() blocks. The ContactService is made in
// start(), on that thread, because it belongs to the thread that made it.
class BookReader : public QObject
{
    Q_OBJECT
public:
    BookReader(); // no parent: it moves to a thread

public slots:
    void start();
    // The first read, ms from now: asked once the scene is set, so it doesn't compete with the app's start.
    void readIn(int ms);

signals:
    // The book as [{number, name, photo}], one entry per number of each contact; photo, a path, only when there is one.
    void ready(const QVariantList &entries);

private slots:
    // Any change to the address book: read again 2 s after the last one, since a sync fires in bursts. Not before
    // the first read, which takes the whole book anyway.
    void changed();
    void read();

private:
    bb::pim::contacts::ContactService *m_service;
    QTimer *m_timer;
    bool m_first;
};

// The phone's address book, handed to the engine (contacts.book) so a person saved on the phone shows under that name, and
// with that picture when WhatsApp has none. The
// engine can't read it: only the UI has the permission. The book goes only to our own engine, over the loopback link, and is
// kept in memory only. Sent when read, on every (re)connect of the engine link, and when the address book changes.
class ContactBook : public QObject
{
    Q_OBJECT
public:
    explicit ContactBook(EngineLink *engine, QObject *parent = 0);
    ~ContactBook();
    void readAfter(int ms);

private slots:
    void onRead(const QVariantList &entries);
    void send();

private:
    EngineLink *m_engine;
    QThread *m_thread;
    BookReader *m_reader;
    QVariantList m_entries;
};

#endif
