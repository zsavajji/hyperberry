#ifndef TEXTMENU_H
#define TEXTMENU_H

#include <bb/PpsObject>
#include <bb/cascades/TextArea>
#include <bb/system/SystemToast>
#include <QByteArray>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QVariantMap>

// The system's text selection popup adds Format after the native actions.
// Format opens a submenu for the WhatsApp styles, and Back restores the native popup.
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
    Q_INVOKABLE void rememberTouch(QObject *field, QObject *event);
    Q_INVOKABLE void showLongPress(QObject *field);

    // The popup's request, with our items added when it is the watched field's and something is selected.
    QByteArray request(bb::PpsObject *dialog, const QByteArray &message);
    // Any PPS reply Cascades decodes.
    void reply(const QVariantMap &message);

private slots:
    void openFormat(const QByteArray &id);
    void openLongPress(const QPointF &position);
    void popupReply();
    void closeMenu();

private:
    void apply(int style);
    bool openDialog();
    void cancelPopup(QByteArray &id);
    void longPressReply(const QVariantMap &message);

    QPointer<bb::cascades::TextArea> m_field;
    QPointer<bb::PpsObject> m_mainDialog;
    QByteArray m_mainId;
    QByteArray m_mainRequest;
    int m_formatIndex;
    bb::PpsObject m_dialog;
    QByteArray m_submenuId;
    QPointer<bb::cascades::TextArea> m_touchedField;
    QPointF m_touchPosition;
    QPointer<bb::cascades::TextArea> m_longPressField;
    QByteArray m_longPressId;
    unsigned int m_longPressSequence;
    bb::system::SystemToast m_attachToast;
};

#endif /* TEXTMENU_H */
