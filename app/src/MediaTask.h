#ifndef MEDIATASK_H
#define MEDIATASK_H

// Chat previews and attachment preparation share a single decode slot per process.
// The queue owns each task. Only run() executes off the UI thread.
class MediaTask
{
public:
    virtual ~MediaTask() {}
    virtual bool wanted() const = 0;
    virtual void run() = 0;
    virtual void finish() = 0;
    static void submit(MediaTask *task, bool urgent = false);
};

#endif
