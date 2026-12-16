#ifndef TEXTMENU_H
#define TEXTMENU_H

#include <bb/PpsObject>
#include <bb/cascades/TextArea>
#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QVariantMap>

// WhatsApp's text styles in the system's text selection popup: Bold, Italic and Format after Cut, Copy, Paste, Select all and Share;
// Format opens a second popup with the rest. Eight items fill a 720 px screen: each takes 10 du and the popup doesn't scroll.
// Cascades asks for the popup from inside this process, by a PpsObject::write() to /pps/services/dialog/control with a list of items,
// and reads the tapped one's index through PpsObject::decode(). Both go through libbbcascades.so's import table, where hook() puts ours
// in front. An index past Cascades' own list is one it skips itself ("wrong selected-index"), so ours only has to be read.
class TextMenu : public QObject
{
    Q_OBJECT

public:
    explicit TextMenu(QObject *parent = 0);

    // Once, before any text control shows its popup.
    void hook();
    // The TextArea (the composer's) whose popup gets the items, while it has the focus.
    Q_INVOKABLE void watch(QObject *field);

    // The popup's request, with our items added when it is the watched field's and something is selected.
    QByteArray request(const QByteArray &message);
    // Any PPS reply Cascades decodes.
    void reply(const QVariantMap &message);

private slots:
    void apply(int style);
    void formatReply();
    void closeFormat();

private:
    void openFormat();

    QPointer<bb::cascades::TextArea> m_field;
    int m_first; // the index of our first item in Cascades' popup, -1 without ours
    QByteArray m_request; // Cascades' last request: the Format popup takes its place on the screen
    bb::PpsObject m_dialog; // the Format popup's own
    bool m_formatOpen;
};

#endif /* TEXTMENU_H */
