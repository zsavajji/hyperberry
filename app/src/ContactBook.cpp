#include "ContactBook.h"

#include <bb/pim/contacts/Contact>
#include <bb/pim/contacts/ContactAttribute>
#include <bb/pim/contacts/ContactListFilters>
#include <bb/pim/contacts/ContactService>
#include <QDebug>
#include <QThread>
#include <QTimer>

#include "EngineLink.h"

using namespace bb::pim::contacts;

// ContactService's own advice: no more than 200 contacts a page.
static const int PageSize = 200;
// ponytail: the engine's reader takes lines of at most 1 MiB, and past it the connection drops (and the UI would send the book
// again on the reconnect). An entry is about 110 bytes, 200 with a long non-ASCII name (JsonDataAccess keeps its indentation):
// 4000 fit, and numbers past them keep WhatsApp's name. Chunk the book if one is ever that large.
static const int MaxEntries = 4000;
// A picture's path adds about 90 bytes to an entry: past this many the rest go without.
static const int MaxPhotos = 2000;

BookReader::BookReader()
    : m_service(0),
      m_timer(new QTimer(this)),
      m_first(true)
{
    m_timer->setSingleShot(true);
    connect(m_timer, SIGNAL(timeout()), this, SLOT(read()));
}

void BookReader::start()
{
    m_service = new ContactService(this);
    connect(m_service, SIGNAL(contactsAdded(QList<int>)), this, SLOT(changed()));
    connect(m_service, SIGNAL(contactsChanged(QList<int>)), this, SLOT(changed()));
    connect(m_service, SIGNAL(contactsDeleted(QList<int>)), this, SLOT(changed()));
    connect(m_service, SIGNAL(contactsReset()), this, SLOT(changed()));
}

void BookReader::readIn(int ms)
{
    m_timer->start(ms);
}

void BookReader::changed()
{
    // The first read takes the whole book, and must not come sooner than readIn() asked.
    if (m_first)
        return;
    m_timer->start(2000); // restarts a running timer
}

void BookReader::read()
{
    m_first = false;
    QVariantList entries;
    int contacts = 0, photos = 0;
    ContactListFilters options;
    options.setLimit(PageSize);
    options.setHasAttribute(AttributeKind::Phone);
    options.setIncludeAttribute(AttributeKind::Phone);
    ContactId anchor = -1;
    for (;;) {
        const QList<Contact> page = m_service->contacts(options);
        if (page.isEmpty())
            break;
        foreach (const Contact &listed, page) {
            if (entries.size() >= MaxEntries)
                break;
            // The list gives partial contacts: one that comes without its numbers or its name is asked for whole.
            // ponytail: one extra call per such contact.
            Contact c = listed;
            if (c.phoneNumbers().isEmpty() || c.displayName().isEmpty())
                c = m_service->contactDetails(listed.id());
            ++contacts;
            const QString name = c.displayName();
            const QString photo = c.smallPhotoFilepath();
            foreach (const ContactAttribute &phone, c.phoneNumbers()) {
                if (name.isEmpty() || phone.value().isEmpty() || entries.size() >= MaxEntries)
                    break;
                QVariantMap entry;
                entry["number"] = phone.value();
                entry["name"] = name;
                if (!photo.isEmpty() && photos < MaxPhotos) {
                    entry["photo"] = photo;
                    ++photos;
                }
                entries << entry;
            }
        }
        if (page.size() < PageSize || entries.size() >= MaxEntries || page.last().id() == anchor)
            break;
        anchor = page.last().id();
        options.setAnchorId(anchor);
    }
    qDebug() << "contact book:" << contacts << "contacts," << entries.size() << "numbers," << photos << "with a picture";
    emit ready(entries);
}

ContactBook::ContactBook(EngineLink *engine, QObject *parent)
    : QObject(parent),
      m_engine(engine),
      m_thread(new QThread),
      m_reader(new BookReader)
{
    BookReader *reader = m_reader;
    reader->moveToThread(m_thread);
    connect(m_thread, SIGNAL(started()), reader, SLOT(start()));
    connect(reader, SIGNAL(ready(QVariantList)), this, SLOT(onRead(QVariantList)), Qt::QueuedConnection);
    connect(m_engine, SIGNAL(connectedChanged()), this, SLOT(send()));
    m_thread->start(QThread::LowPriority);
}

ContactBook::~ContactBook()
{
    m_thread->quit();
    m_thread->wait(2000);
    // The thread (and the reader on it) is deliberately not deleted: a QThread destroyed while it still runs aborts the
    // process, as it would if the reader is in a long read, and this object lasts as long as the app does.
}

void ContactBook::readAfter(int ms)
{
    QMetaObject::invokeMethod(m_reader, "readIn", Qt::QueuedConnection, Q_ARG(int, ms));
}

void ContactBook::onRead(const QVariantList &entries)
{
    // ponytail: an empty read changes nothing: a refused permission or a PIM service that isn't up yet looks like an empty
    // book, and sending it would rename everyone back. So deleting every contact keeps the old names; send an empty list if
    // that ever matters.
    if (entries.isEmpty()) {
        qDebug() << "contact book: empty read, kept as it was";
        return;
    }
    m_entries = entries;
    send();
}

// Also on every connect, for an engine that restarted or lost data/book.json: a book that hasn't
// changed costs it nothing.
void ContactBook::send()
{
    if (!m_engine->connected() || m_entries.isEmpty())
        return;
    QVariantMap args;
    args["entries"] = m_entries;
    m_engine->requestQuiet("contacts.book", args);
}
