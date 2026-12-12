#ifndef HUBCARD_H
#define HUBCARD_H

#include <bb/system/CardDoneMessage>
#include <bb/system/InvokeRequest>
#include <QObject>
#include <QString>

class EngineLink;

// The chat opened from the Hub, as a card inside it: a second process of the UI, which the system keeps (pooled) when the card closes.
class HubCard : public QObject
{
    Q_OBJECT
public:
    // EngineLink's manager, the app's one.
    HubCard(EngineLink *engine, QObject *parent = 0);

    // Closes the card; the Hub is under it.
    Q_INVOKABLE void done();
    // Opens the full app on the chat, then closes the card.
    Q_INVOKABLE void openApp(const QString &jid);

signals:
    // The card is off screen and kept for the next chat: the pane drops its pages.
    void pooled();

private slots:
    void invoked(const bb::system::InvokeRequest &request);
    void cardPooled(const bb::system::CardDoneMessage &message);
    void appOpened();

private:
    EngineLink *m_engine;
};

#endif
