#ifndef STORIESMODEL_H
#define STORIESMODEL_H

#include <bb/cascades/DataModel>
#include <bb/system/LocaleHandler>
#include <bb/utility/i18n/RelativeDateFormatter>
#include <QHash>
#include <QList>
#include <QSet>
#include <QStringList>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>

class EngineLink;
class Outbox;

// The Stories tab: one row per poster with a story under 24 h old, the ones with something unseen first, then
// by the newest story. A flat list of maps: poster, name, initials, color, photo (the chat's picture, "" when
// none), count, unseen, muted (the phone muted the poster's updates, the engine's story_muted: below the
// others, greyed, and not in the badge), time, and the tile: kind (0 text, 1 photo, 2 video), tile (a small
// JPEG's path, "" when none), bg and fg (a text story's colours) and text. The tile is the first story not
// yet seen, else the newest. A photo's tile is its thumbnail until the sharp one is made, on a worker thread
// when Cascades first asks for the row (the row has tileId and tileSrc, the story and its photo, till then),
// and then the row is updated. Read-only on chats.db; the list reloads only while `active` (the tab is
// shown), but `unseen` (the tab's badge) is kept up to date always. Our own stories (poster "me") are one
// row, "My story", always first, with `own` true and nothing unseen.
class StoriesModel : public bb::cascades::DataModel
{
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(bool empty READ empty NOTIFY emptyChanged)
    Q_PROPERTY(int unseen READ unseen NOTIFY unseenChanged)
    // The names of the posters with unseen, unmuted stories, newest first, ", " between, ten at most.
    Q_PROPERTY(QString unseenNames READ unseenNames NOTIFY unseenChanged)
public:
    StoriesModel(EngineLink *engine, Outbox *outbox, QObject *parent = 0);

    int childCount(const QVariantList &indexPath);
    bool hasChildren(const QVariantList &indexPath);
    QString itemType(const QVariantList &indexPath);
    QVariant data(const QVariantList &indexPath);
    bool active() const { return m_active; }
    void setActive(bool on);
    bool empty() const { return m_rows.isEmpty(); }
    int unseen() const { return m_unseen; }
    QString unseenNames() const { return m_unseenNames; }

    Q_INVOKABLE QVariantList storiesOf(const QString &poster);
    // One story as the viewer reads it, {} for none: pic is a photo sized for the screen, else the inline
    // thumbnail (until prepare has made the sized one), "" for a text story; video is the file's path, "" until
    // it is here; ready: everything it shows is here.
    Q_INVOKABLE QVariantMap storyOf(const QString &poster, const QString &id);
    // A poster as the tile row has them, for opening their stories from a chat; {} when none of their stories is left.
    Q_INVOKABLE QVariantMap posterOf(const QString &poster);
    // The tile rows the viewer goes on to after poster's, in the grid's order: others' below it, muted as it is, and
    // only unseen ones when it had something unseen. None after ours. Empty too when the list isn't loaded.
    Q_INVOKABLE QVariantList after(const QString &poster) const;
    // Who viewed our story id, newest first: jid (the viewer's key), name, initials, color, photo and time.
    Q_INVOKABLE QVariantList viewersOf(const QString &id);
    Q_INVOKABLE int viewCount(const QString &id);
    Q_INVOKABLE void prepare(const QString &poster, const QString &id);
    Q_INVOKABLE void fetch(const QString &poster, const QString &id);
    Q_INVOKABLE void markSeen(const QString &poster, const QString &id);
    Q_INVOKABLE void reply(const QString &poster, const QString &id, const QString &text);
    Q_INVOKABLE void react(const QString &poster, const QString &id, const QString &emoji);

signals:
    void storyReady(const QString &poster, const QString &id);
    void storyFailed(const QString &poster, const QString &id);
    void replySent(const QString &poster, const QString &id);
    void replyFailed(const QString &poster, const QString &id);
    void reactFailed(const QString &poster, const QString &id);
    void postFailed();
    void deleteFailed();
    void activeChanged();
    void emptyChanged();
    void unseenChanged();
    void viewsChanged();

private slots:
    void reloadSoon();
    void reload();
    void onReplied(const QString &id, const QString &cmd, const QVariant &result);
    void onFailure();
    void onStoryOp(const QString &cmd, const QString &id, bool ok);
    // A job of make() is done, ok when the file is there; called by name from the worker, queued onto the UI thread.
    void pictureMade(const QString &poster, const QString &id, const QString &what, bool ok);

private:
    QVariantMap storyMap(QSqlQuery &q, QSqlDatabase &db);
    void make(const QString &poster, const QString &id, const char *what, const QString &src);
    // The name to show: the chat's, else the one that came with the row, else "+number", else "Unknown".
    QString personName(const QString &chatName, const QString &ownName, const QString &key) const;
    EngineLink *m_engine;
    Outbox *m_outbox;
    void ask(const QString &cmd, const QString &poster, const QString &id, QVariantMap args);
    QHash<QString, QStringList> m_pending;
    QList<QVariantMap> m_rows;
    bool m_active;
    int m_unseen;
    QString m_unseenNames;
    QTimer m_soon;
    bb::system::LocaleHandler m_region;
    QThreadPool m_pool;
    QSet<QString> m_making;
};

#endif
