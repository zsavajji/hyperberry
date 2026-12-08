#ifndef CHATROWS_H
#define CHATROWS_H

#include <bb/cascades/CustomControl>
#include <bb/cascades/ListItemListener>
#include <bb/cascades/ListItemProvider>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace bb {
namespace cascades {
class ActionItem;
class ActionSet;
class Container;
class DeleteActionItem;
class ImageView;
class Label;
class ListView;
class UIConfig;
}
}

// The rows of the chat lists: a row is built once, in createItem, and filled on each recycle, in updateItem. Types:
// "header" and "item".
class ChatRows : public bb::cascades::ListItemProvider
{
    Q_OBJECT
public:
    ChatRows(QObject *parent = 0);

    bb::cascades::VisualNode *createItem(bb::cascades::ListView *list, const QString &type);
    void updateItem(bb::cascades::ListView *list, bb::cascades::VisualNode *listItem,
                    const QString &type, const QVariantList &indexPath, const QVariant &data);

private:
    QPointer<bb::cascades::ListView> m_list;
};

// One row of a chat list: at least 9.4 du, then a 2 px separator. Every part is built at once and shown or hidden by show().
// Every text that can hold emoji takes the list's shared emoji style: a FontFaceRule's font reaches only the styles built on
// it. The name 115 % and the preview 90 %, both growing with the text size. On a list with callRows set the row is a
// CallsModel row: what the call was in the preview's place, red when missed, and a menu of Call and Open chat.
class ChatRow : public bb::cascades::CustomControl, public bb::cascades::ListItemListener
{
    Q_OBJECT
public:
    ChatRow(bb::cascades::ListView *list);

    void show(const QVariantMap &chat);

    // A press tints the row; selection isn't used.
    void select(bool selected);
    void activate(bool activated);
    void reset(bool selected, bool activated);

private slots:
    void onPopulating();
    void onCall();
    void onRead();
    void onPin();
    void onMute();
    void onTranslate();
    void onArchive();
    void onDelete();
    void onOpenChat();

private:
    QString str(const char *key) const { return m_chat.value(key).toString(); }
    bool flag(const char *key) const { return m_chat.value(key).toBool(); }

    void paintBackground();
    void makeActions();
    bb::cascades::ActionItem *action(const char *slot);

    bb::cascades::ListView *m_list;
    bb::cascades::UIConfig *m_ui;
    bool m_calls;
    QVariantMap m_chat;
    bool m_pressed;
    QString m_photoPath;
    bool m_styled;
    float m_scale;
    bool m_compact;

    bb::cascades::Container *m_root; // carries the press colour, the separator included
    bb::cascades::Container *m_row;
    bb::cascades::Container *m_col;
    bb::cascades::Container *m_tile;
    bb::cascades::ImageView *m_photo;
    bb::cascades::Label *m_initials;
    bb::cascades::Label *m_name;
    bb::cascades::ImageView *m_pin;
    bb::cascades::ImageView *m_mute;
    bb::cascades::Label *m_time;
    bb::cascades::ImageView *m_ticks;
    bb::cascades::Label *m_bang;
    bb::cascades::Label *m_preview;
    bb::cascades::Container *m_badge;
    bb::cascades::Label *m_count;
    bb::cascades::Container *m_dot;
    bb::cascades::Container *m_sep;

    bb::cascades::ActionSet *m_menu;
    bb::cascades::ActionItem *m_callItem;
    bb::cascades::ActionItem *m_readItem;
    bb::cascades::ActionItem *m_pinItem;
    bb::cascades::ActionItem *m_muteItem;
    bb::cascades::ActionItem *m_translateItem;
    bb::cascades::ActionItem *m_archiveItem;
    bb::cascades::ActionItem *m_openItem;
    bb::cascades::DeleteActionItem *m_deleteItem;
};

#endif
