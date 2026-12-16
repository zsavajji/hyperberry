#ifndef TEXTMENU_H
#define TEXTMENU_H

#include <bb/cascades/TextArea>
#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QVariantMap>

// Our item in the system's text selection popup (Cut, Copy, Paste). Cascades asks for the popup from inside this process, by a
// PpsObject::write() to /pps/services/dialog/control with a list of items, and reads the tapped one's index through PpsObject::decode().
// Both go through libbbcascades.so's import table, where hook() puts ours in front. An index past Cascades' own list is one
// it skips itself ("wrong selected-index"), so ours only has to be read.
class TextMenu : public QObject
{
    Q_OBJECT

public:
    explicit TextMenu(QObject *parent = 0);

    // Once, before any text control shows its popup.
    void hook();
    // The TextArea (the composer's) whose popup gets the item, while it has the focus.
    Q_INVOKABLE void watch(QObject *field);

    // The popup's request, with our item added when it is the watched field's and something is selected.
    QByteArray request(const QByteArray &message);
    // Any PPS reply Cascades decodes.
    void reply(const QVariantMap &message);

private slots:
    void embolden();

private:
    QPointer<bb::cascades::TextArea> m_field;
    int m_index; // our item's in the popup on screen, -1 for none
};

#endif /* TEXTMENU_H */
