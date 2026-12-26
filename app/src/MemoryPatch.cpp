#include "MemoryPatch.h"

#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QStringList>

#include <fcntl.h>
#include <sys/utsname.h>
#include <string.h>
#include <unistd.h>

static const char *kResultFile = "/accounts/1000/shared/documents/hyperberry-memory-patch.txt";
static const char *kMemoryStart = "/var/addons/headless-mem/init/start.sh";
static const char *kCameraStart = "/var/addons/camera-log/init/start.sh";
static const char *kRowsStart = "/var/addons/contact-rows/init/start.sh";
static const char *kMarker = "Installation completed successfully.";

MemoryPatch::MemoryPatch(QObject *parent)
    : QObject(parent), m_memoryAsked(false), m_rowsAsked(false), m_asked(0), m_busy(false)
{
    look();
    // AutoRoot v4 ships __root (setuid and setgid root); older setups have only u_root.
    if (QFile::exists("/base/bin/__root"))
        m_helper = "/base/bin/__root";
    else if (QFile::exists("/base/bin/u_root"))
        m_helper = "/base/bin/u_root";
    else
        m_headline = tr("Root is not available: HyperBerry needs AutoRoot v4 with root enabled (/var/rootdata/use.root).");

    m_process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_process, SIGNAL(finished(int,QProcess::ExitStatus)),
            this, SLOT(processFinished(int,QProcess::ExitStatus)));
    connect(&m_process, SIGNAL(error(QProcess::ProcessError)),
            this, SLOT(processError(QProcess::ProcessError)));
}

void MemoryPatch::look()
{
    // "MSM8960_V3.2.1.1_N_CLASSICROW_Rev:11", the Passport "MSM8974AA_…": camera-log knows the camera libraries of both, the only two in
    // the system image. The first Z10 has no Qualcomm chip.
    utsname u;
    const bool known = uname(&u) >= 0 && strncmp(u.machine, "MSM", 3) == 0;
    m_installed = QFile::exists(kMemoryStart);
    m_cameraOffered = known && !QFile::exists(kCameraStart);
}

bool MemoryPatch::rowsOffered() const
{
    return !QFile::exists(kRowsStart);
}

void MemoryPatch::fail(const QString &headline)
{
    m_headline = headline;
    emit changed();
    emit finished(false);
}

void MemoryPatch::install(bool memory, bool camera, bool rows)
{
    if (m_busy)
        return;
    if (m_helper.isEmpty()) {
        fail(m_headline); // the constructor's no-root text
        return;
    }
    // The bar's app/native/ is the folder the app runs from.
    QString commands = "L=/var/log/installer.log; ";
    m_asked = 0;
    m_memoryAsked = memory;
    m_rowsAsked = rows;
    const bool asked[] = { memory, camera, rows };
    // Each addon's zip and what starts its lines in the installer's log.
    const char *const zips[] = { "headless-mem.zip", "camera-log.zip", "contact-rows.zip" };
    const char *const tags[] = { "HMEM", "CAMLOG", "CONTACTROWS" };
    for (int i = 0; i < 3; ++i) {
        if (!asked[i])
            continue;
        const QString zip = zips[i];
        if (!QFile::exists(QDir::currentPath() + "/app/native/" + zip)) {
            fail(tr("The addon %1 is missing from this app.").arg(zip));
            return;
        }
        m_asked++;
        /* The installer returns before start.sh has done its work: wait for its new line in the log, at most 20 s.
         * The navigator keeps the 30 MB limit until every process of the app has ended, this UI included,
         * so the engine is not ended here; closeAll() ends both. */
        commands += QString("n0=$(grep -c %1 $L 2>/dev/null); "
                            "/var/rootdata/installer \"$HB_NATIVE/%2\" </dev/null; "
                            "i=0; while [ $i -lt 20 ] && [ \"$(grep -c %1 $L 2>/dev/null)\" = \"${n0:-0}\" ]; do sleep 1; i=$((i+1)); done; "
                            "grep %1 $L 2>/dev/null; ").arg(tags[i], zip);
    }
    if (m_asked > 0)
        runRoot(commands + "true");
}

/* Once no process of the app is left, the next launch reads the patched limit. The 1 s lets this call
 * return before the UI goes. */
void MemoryPatch::closeAll()
{
    if (m_busy || m_helper.isEmpty())
        return;
    m_asked = 0;
    runRoot("sleep 1; slay -f hyperberryd 2>/dev/null; slay -f hyperberry 2>/dev/null; true");
}

void MemoryPatch::runRoot(const QString &commands)
{
    const QString patcher = QDir::currentPath() + "/app/native/hb-install-patcher";
    if (!QFile::exists(patcher)) {
        fail(tr("The helper hb-install-patcher is missing from this app."));
        return;
    }

    /* The app's environment (relative LD_LIBRARY_PATH, sandbox HOME and TMPDIR) must not leak into the
     * root shell. The folder and the commands travel only in variables, so no quoting is needed. */
    QProcessEnvironment env;
    env.insert("PATH", "/proc/boot:/bin:/usr/bin:/sbin:/usr/sbin:/base/bin");
    env.insert("HOME", "/root");
    env.insert("HB_NATIVE", QDir::currentPath() + "/app/native");
    env.insert("HB_CMD", commands);
    /* The system ends every process carrying the app's id when it exits, and children inherit it, so
     * hb-install-patcher gives the commands a new id and session; their output goes to a file. */
    env.insert("HB_PATCHER", patcher);
    m_process.setProcessEnvironment(env);

    m_headline.clear();
    /* Busy before start(): a start that fails at once calls processError() inside start(). */
    m_busy = true;
    emit changed();

    /* Cascades leaves its navigator, GPU, screen, input and PPS descriptors open across exec, and the
     * system ends every process holding them when the app exits. QProcess's pipes come after this. */
    for (long fd = 3, max = sysconf(_SC_OPEN_MAX); fd < max; ++fd)
        fcntl((int)fd, F_SETFD, FD_CLOEXEC);

    m_process.start(m_helper, QStringList());
    if (!m_busy)
        return;
    /* Closing the channel gives the root shell its EOF, so it exits after the commands. */
    m_process.write(
        "cd /\n"
        "export HB_OUT=/var/tmp/hb-patch.$$\n"
        "H=/var/tmp/hb-install-patcher.$$\n"
        "cp \"$HB_PATCHER\" \"$H\" && chmod 755 \"$H\" && /proc/boot/pathtrust \"!$H\" >/dev/null 2>&1\n"
        "if ! \"$H\" sh -c 'sh -c \"$HB_CMD\" </dev/null >\"$HB_OUT\" 2>&1; "
        "mv \"$HB_OUT\" \"$HB_OUT.done\"' </dev/null >/dev/null 2>&1; then\n"
        "echo \"Could not start the commands as a new application (hb-install-patcher).\"\n"
        "rm -f \"$H\"\n"
        "exit\n"
        "fi\n"
        "rm -f \"$H\"\n"
        "while [ ! -f \"$HB_OUT.done\" ]; do sleep 1; done\n"
        "cat \"$HB_OUT.done\"\n"
        "rm -f \"$HB_OUT.done\"\n");
    m_process.closeWriteChannel();
}

void MemoryPatch::processFinished(int exitCode, QProcess::ExitStatus status)
{
    Q_UNUSED(exitCode);
    Q_UNUSED(status);
    if (!m_busy)
        return;

    /* The helper always exits 0, so only the output tells success from failure. */
    const QByteArray data = m_process.readAll();
    const QString text = QString::fromUtf8(data);
    const bool ok = m_asked > 0 && text.count(kMarker) >= m_asked;

    // Readable in Documents (needs access_shared).
    QFile file(kResultFile);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(data);
    file.close();

    if (text.trimmed().isEmpty())
        m_headline = tr("The root helper gave no output. Is root enabled in AutoRoot (/var/rootdata/use.root)?");
    else if (ok && m_rowsAsked)
        m_headline = tr("Installed. HyperBerry is now on your contacts' pages in Contacts.");
    else if (ok && !m_memoryAsked)
        m_headline = tr("Installed. The camera patch is on, and comes back on each time the phone starts.");
    else if (ok)
        m_headline = tr("Installed. HyperBerry has to close once to use the new memory limit: open it again afterwards.");
    else
        m_headline = tr("The install did not finish. The output is in Documents, hyperberry-memory-patch.txt.");

    look();
    m_busy = false;
    emit changed();
    emit finished(ok);
}

/* Only a failed start needs handling here: after any other error finished() still follows. */
void MemoryPatch::processError(QProcess::ProcessError error)
{
    if (error != QProcess::FailedToStart || !m_busy)
        return;
    m_busy = false;
    fail(tr("Could not start the root helper %1.").arg(m_helper));
}
