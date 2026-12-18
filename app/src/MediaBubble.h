#ifndef MEDIABUBBLE_H
#define MEDIABUBBLE_H

#include <bb/cascades/Color>
#include <bb/cascades/CustomControl>
#include <QString>
#include <QVariantMap>

namespace bb {
namespace cascades {
class ActivityIndicator;
class Container;
class ImageView;
class Label;
class ListView;
class UIConfig;
}
}

// A photo, video, audio file, document, sticker, location or contact in a card. list is the chat page's list, which holds the
// fetch (mediaLoadingId) and opens the file (openMedia). A spoiler's first tap takes the cover off (the model's unspoil), the
// next opens it. Wide: the picture card, where a photo or video spans the card with no air around it and stamp() is the corner
// at its bottom right where the card puts the time when there's no caption. A fetch shows a spinner until bytes arrive, then a
// ring (ring/ring_NN.png, the list's mediaProgress) whose text (mediaProgressText) takes the place of a video's length and of
// a file's size line.
class MediaBubble : public bb::cascades::CustomControl
{
    Q_OBJECT
public:
    MediaBubble(bb::cascades::ListView *list, bool wide = false);

    bb::cascades::Container *stamp() const { return m_stamp; }

    void show(const QVariantMap &msg);
    void clear();

private slots:
    void refresh();
    void onTap();

private:
    QString str(const char *key) const { return m_msg.value(key).toString(); }
    bool flag(const char *key) const { return m_msg.value(key).toBool(); }
    void restyle();

    bb::cascades::ListView *m_list;
    bb::cascades::UIConfig *m_ui;
    QVariantMap m_msg;
    bool m_picture;
    bool m_sticker;
    float m_wide; // the picture's width in the picture card, 0 elsewhere

    bool m_styled;
    int m_body;
    int m_small;
    bb::cascades::Color m_plain;
    QString m_page;

    bb::cascades::Container *m_root;
    bb::cascades::Container *m_photo;
    bb::cascades::ImageView *m_thumb;
    bb::cascades::Container *m_none;
    bb::cascades::Label *m_noneText;
    bb::cascades::ImageView *m_play;
    bb::cascades::Label *m_length;
    bb::cascades::Container *m_lengthBox;
    bb::cascades::Container *m_cover;
    bb::cascades::Container *m_dim;
    bb::cascades::Container *m_stamp;
    bb::cascades::ActivityIndicator *m_photoSpin;
    bb::cascades::ImageView *m_photoRing;
    bb::cascades::ImageView *m_stickerImage;
    bb::cascades::Label *m_stickerText;
    bb::cascades::Container *m_file;
    bb::cascades::ImageView *m_icon;
    bb::cascades::Label *m_emoji;
    bb::cascades::Label *m_name;
    bb::cascades::Label *m_info;
    QString m_infoText; // what m_info says when nothing is being fetched
    QString m_stickerId; // the animated sticker's row this card shows, "" for any other
    bb::cascades::ActivityIndicator *m_fileSpin;
    bb::cascades::ImageView *m_fileRing;
};

#endif
