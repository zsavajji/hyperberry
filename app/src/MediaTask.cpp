#include "MediaTask.h"

#include <QCoreApplication>
#include <QFutureWatcher>
#include <QList>
#include <QSharedPointer>
#include <QtConcurrentRun>

typedef QSharedPointer<MediaTask> Task;

static void execute(Task task)
{
    task->run();
}

// Keep the backlog on the UI side. A closed page drops its requests without
// waiting for a decode, and a new attachment goes ahead of cached list items.
class MediaQueue : public QObject
{
    Q_OBJECT
public:
    explicit MediaQueue(QObject *parent) : QObject(parent)
    {
        connect(&m_watcher, SIGNAL(finished()), this, SLOT(done()));
    }

    void add(MediaTask *task, bool urgent)
    {
        (urgent ? m_staged : m_rows).append(Task(task));
        if (!m_running)
            next();
    }

private slots:
    void done()
    {
        if (m_running->wanted())
            m_running->finish();
        m_running.clear();
        next();
    }

private:
    void next()
    {
        // Most recently bound rows first, so a fling doesn't leave the visible
        // pictures behind all the rows already scrolled past.
        while (!m_staged.isEmpty() || !m_rows.isEmpty()) {
            Task task = m_staged.isEmpty() ? m_rows.takeLast() : m_staged.takeLast();
            if (!task->wanted())
                continue;
            m_running = task;
            m_watcher.setFuture(QtConcurrent::run(execute, task));
            break;
        }
    }

    QFutureWatcher<void> m_watcher;
    Task m_running;
    QList<Task> m_staged, m_rows;
};

void MediaTask::submit(MediaTask *task, bool urgent)
{
    static MediaQueue *queue = new MediaQueue(QCoreApplication::instance());
    queue->add(task, urgent);
}

#include "MediaTask.moc"
