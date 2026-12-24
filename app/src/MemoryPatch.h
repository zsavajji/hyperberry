#ifndef MEMORYPATCH_H
#define MEMORYPATCH_H

#include <QObject>
#include <QProcess>
#include <QString>

// Installs our root addons: headless-mem raises authman's _sys_headless_xlarge from 30 MiB to 128 MiB, camera-log switches off
// the camera service's encrypted debug log (../rlimit-patch, ../camlog-patch).
// AutoRoot's helper runs /bin/ksh on its stdin until EOF and always exits 0, so a run is judged by a
// marker line in its output.
class MemoryPatch : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // AutoRoot creates the helper only while its use.root flag is on.
    Q_PROPERTY(bool rootAvailable READ rootAvailable CONSTANT)
    // The addon is in /var/addons. Not the same as patched: after a boot it patches authman about 4 minutes in.
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    // This phone has a Qualcomm chip, whose camera service camera-log is for, and the addon isn't there.
    Q_PROPERTY(bool cameraOffered READ cameraOffered NOTIFY changed)
    // The last run's result in words; without root, set from the start.
    Q_PROPERTY(QString headline READ headline NOTIFY changed)

public:
    explicit MemoryPatch(QObject *parent = 0);

    bool busy() const { return m_busy; }
    bool rootAvailable() const { return !m_helper.isEmpty(); }
    bool installed() const { return m_installed; }
    bool cameraOffered() const { return m_cameraOffered; }
    QString headline() const { return m_headline; }

    // One root run for both.
    Q_INVOKABLE void install(bool memory, bool camera);
    // After an install of the memory addon: ends the engine and this UI, so the next launch gets the new limit.
    Q_INVOKABLE void closeAll();

signals:
    void changed();
    // A run ended: ok if its output had the success marker; false also when it could not start.
    void finished(bool ok);

private slots:
    void processFinished(int exitCode, QProcess::ExitStatus status);
    void processError(QProcess::ProcessError error);

private:
    void look();
    void runRoot(const QString &commands);
    void fail(const QString &headline);

    QString m_helper;
    QString m_headline;
    bool m_installed;
    bool m_cameraOffered;
    bool m_memoryAsked;
    int m_asked; // addons in this run
    bool m_busy;
    QProcess m_process;
};

#endif /* MEMORYPATCH_H */
