#ifndef MESSAGEREADER_H
#define MESSAGEREADER_H

#include <QObject>
#include <QThread>

#include "MessageRead.h"

class MessageReader : public QObject
{
    Q_OBJECT

public:
    // Called from the UI thread after the application has been created.
    static MessageReader *instance();

public slots:
    void read(const MessageRequest &request);
    void reset();

signals:
    void done(const MessageRead &result);

private:
    MessageReader() {}
};

class MessageReaderThread : public QThread
{
    Q_OBJECT

public:
    explicit MessageReaderThread(MessageReader *reader);
    ~MessageReaderThread();

private slots:
    void stop();

protected:
    void run();

private:
    MessageReader *m_reader;
};

#endif
