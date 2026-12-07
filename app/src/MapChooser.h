#ifndef MAPCHOOSER_H
#define MAPCHOOSER_H

#include <bb/system/InvokeManager>
#include <bb/system/SystemUiResult>
#include <QObject>
#include <QString>
#include <QStringList>

namespace bb {
namespace system {
class InvokeQueryTargetsReply;
}
}

// Opens a location where the user picks, every time, made by QML in the chat page's attachedObjects: the apps the system finds
// for a geo: link, then Google Maps and OpenStreetMap in the browser.
class MapChooser : public QObject
{
    Q_OBJECT
public:
    explicit MapChooser(QObject *parent = 0);

    // name is the place's, "" when it has none. A newer choose() replaces an older one that is still asking.
    Q_INVOKABLE void choose(double lat, double lon, const QString &name);

private slots:
    void onTargets();
    void onChosen(bb::system::SystemUiResult::Type result);
    void onInvoked();

private:
    void offer();
    void open(const QString &target, const QString &uri);

    bb::system::InvokeManager m_invoker;
    bb::system::InvokeQueryTargetsReply *m_reply;
    QString m_lat, m_lon, m_name; // the place, coordinates as text with a dot
    QStringList m_labels, m_targets;
};

#endif
