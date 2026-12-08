#include "MemoryPatch.h"

#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QStringList>

#include <fcntl.h>
#include <unistd.h>

static const char *kResultFile = "/accounts/1000/shared/documents/hyperberry-memory-patch.txt";
static const char *kAddonStart = "/var/addons/headless-mem/init/start.sh";
static const char *kMarker = "Installation completed successfully.";

MemoryPatch::MemoryPatch(QObject *parent)
    : QObject(parent), m_installed(QFile::exists(kAddonStart)), m_busy(false)
{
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

void MemoryPatch::fail(const QString &headline)
{
    m_headline = headline;
    emit changed();
    emit finished(false);
}

void MemoryPatch::install()
{
    if (m_busy)
        return;
    if (m_helper.isEmpty()) {
        fail(m_headline); // the constructor's no-root text
        return;
    }
    // The bar's app/native/ is the folder the app runs from.
    const QString zip = QDir::currentPath() + "/app/native/headless-mem.zip";
    if (!QFile::exists(zip)) {
        fail(tr("The memory addon (headless-mem.zip) is missing from this app."));
        return;
    }
    /* The installer returns before start.sh has patched authman: wait for a new [HMEM] line, at most 20 s.
     * The navigator keeps the 30 MB limit until every process of the app has ended, this UI included,
     * so the engine is not ended here; closeAll() ends both. */
    runRoot("L=/var/log/installer.log; n0=$(grep -c HMEM $L 2>/dev/null); "
            "/var/rootdata/installer \"$HB_ZIP\" </dev/null; "
            "i=0; while [ $i -lt 20 ] && [ \"$(grep -c HMEM $L 2>/dev/null)\" = \"${n0:-0}\" ]; do sleep 1; i=$((i+1)); done; "
            "grep HMEM $L 2>/dev/null; true",
            zip);
}

/* Once no process of the app is left, the next launch reads the patched limit. The 1 s lets this call
 * return before the UI goes. */
void MemoryPatch::closeAll()
{
    if (m_busy || m_helper.isEmpty())
        return;
    runRoot("sleep 1; slay -f hyperberryd 2>/dev/null; slay -f hyperberry 2>/dev/null; true", QString());
}

void MemoryPatch::runRoot(const QString &commands, const QString &zip)
{
    const QString patcher = QDir::currentPath() + "/app/native/hb-install-patcher";
    if (!QFile::exists(patcher)) {
        fail(tr("The helper hb-install-patcher is missing from this app."));
        return;
    }

    /* The app's environment (relative LD_LIBRARY_PATH, sandbox HOME and TMPDIR) must not leak into the
     * root shell. The zip path and the commands travel only in variables, so no quoting is needed. */
    QProcessEnvironment env;
    env.insert("PATH", "/proc/boot:/bin:/usr/bin:/sbin:/usr/sbin:/base/bin");
    env.insert("HOME", "/root");
    env.insert("HB_ZIP", zip);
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
    const bool ok = text.contains(kMarker);

    // Readable in Documents (needs access_shared).
    QFile file(kResultFile);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(data);
    file.close();

    if (text.trimmed().isEmpty())
        m_headline = tr("The root helper gave no output. Is root enabled in AutoRoot (/var/rootdata/use.root)?");
    else if (ok)
        m_headline = tr("Installed. HyperBerry has to close once to use the new memory limit: open it again afterwards.");
    else
        m_headline = tr("The install did not finish. The output is in Documents, hyperberry-memory-patch.txt.");

    m_installed = QFile::exists(kAddonStart);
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
