#ifndef ALBUMBUBBLE_H
#define ALBUMBUBBLE_H

#include <bb/cascades/CustomControl>
#include <QString>
#include <QVariantMap>

namespace bb {
namespace cascades {
class ListView;
class TouchEvent;
class UIConfig;
}
}

class AlbumTile;

// An album in a card: 4 or more photos and videos sent together as four square tiles. The tiles are fixed and each takes
// its picture from the current msg, so a recycled row never keeps the previous row's. msg is the first member's map plus
// album (the members' maps, oldest first) and albumCount.
// ponytail: the long-press menu, reactions and search tint are the first photo's, so Delete and Reply act on that one only (Forward
// knows the pressed one, pressedId); per-member menus if that is missed.
class AlbumBubble : public bb::cascades::CustomControl
{
    Q_OBJECT
public:
    explicit AlbumBubble(bb::cascades::ListView *list);

    void show(const QVariantMap &msg);
    void clear();
    // The member under the finger, "" when none is (the trackpad's menu, a press beside the tiles).
    QString pressedId() const { return m_pressedId; }
    void release() { m_pressedId.clear(); }

private slots:
    void refresh();
    void onTap();
    void onTouch(bb::cascades::TouchEvent *event);

private:
    QVariantMap memberAt(int i) const;

    bb::cascades::ListView *m_list;
    bb::cascades::UIConfig *m_ui;
    QVariantMap m_msg;
    QString m_pressedId;
    AlbumTile *m_tiles[4];
    float m_size;
};

#endif
