#ifndef CALLSMODEL_H
#define CALLSMODEL_H

#include <bb/cascades/DataModel>
#include <bb/system/LocaleHandler>
#include <bb/utility/i18n/RelativeDateFormatter>
#include <QList>
#include <QSettings>
#include <QTimer>
#include <QVariantMap>

class EngineLink;

// The call rows (kind 13) of every chat, newest first, 200 at most; reloads only while `active`.
// missedNew and missedLast ("Name · time") count incoming missed calls since the tab was last shown,
// whether it is shown or not.
class CallsModel : public bb::cascades::DataModel
{
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(bool empty READ empty NOTIFY emptyChanged)
    Q_PROPERTY(int missedNew READ missedNew NOTIFY missedChanged)
    Q_PROPERTY(QString missedLast READ missedLast NOTIFY missedChanged)
public:
    explicit CallsModel(EngineLink *engine, QObject *parent = 0);

    int childCount(const QVariantList &indexPath);
    bool hasChildren(const QVariantList &indexPath);
    QString itemType(const QVariantList &indexPath);
    QVariant data(const QVariantList &indexPath);
    bool active() const { return m_active; }
    void setActive(bool on);
    bool empty() const { return m_rows.isEmpty(); }
    int missedNew() const { return m_missedNew; }
    QString missedLast() const { return m_missedLast; }

signals:
    void activeChanged();
    void emptyChanged();
    void missedChanged();

private slots:
    void reloadSoon();
    void reload();
    void countSoon();
    void count();

private:
    void markSeen();

    QList<QVariantMap> m_rows;
    bool m_active;
    QTimer m_soon;
    QTimer m_countSoon;
    QSettings m_file; // settings.ini
    int m_missedNew;
    QString m_missedLast;
    bb::system::LocaleHandler m_region;
};

#endif
